#pragma once
// The reference's driving options on the player's car: traction control (TCS) from off to
// its 10, active stability management (ASM) with its own strength against
// oversteer and understeer, and tyre wear and fuel use, which the reference game sets for a
// race. The reference's levels and names; the control laws and the wear and fuel models
// are the mod's own (docs/AIDS_RESEARCH.md). All are off until set, so a car
// drives as before.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace motorsport {
inline constexpr int aid_max=10;
// Tyre wear and fuel use: off, or at 1, 3 or 5 times.
inline constexpr int use_levels=3;
struct AidSetup {
    int tcs{},oversteer{},understeer{};
    int wear{},fuel{};
    bool operator==(const AidSetup&) const noexcept=default;
};
inline bool valid_aids(const AidSetup& s) noexcept {
    const auto level=[](int v){return v>=0&&v<=aid_max;};
    const auto use=[](int v){return v>=0&&v<=use_levels;};
    return level(s.tcs)&&level(s.oversteer)&&level(s.understeer)&&use(s.wear)&&use(s.fuel);
}
inline bool any_aid(const AidSetup& s) noexcept {return !(s==AidSetup{});}
inline uint32_t pack_aids(const AidSetup& s) noexcept {
    return uint32_t(s.tcs&15)|(uint32_t(s.oversteer&15)<<4)|(uint32_t(s.understeer&15)<<8)|
        (uint32_t(s.wear&3)<<12)|(uint32_t(s.fuel&3)<<14);
}
inline AidSetup unpack_aids(uint32_t v) noexcept {
    return {int(v&15u),int((v>>4)&15u),int((v>>8)&15u),int((v>>12)&3u),int((v>>14)&3u)};
}
inline float use_rate(int level) noexcept {
    return level==1?1.f:level==2?3.f:level==3?5.f:0.f;
}

// Tyre wear: the metres a tyre slides, sideways and along, on a little for
// every metre rolled, against what its grade stands before it is worn out;
// softer grades less. Worn out it keeps 70% of its grip.
inline constexpr float rolling_share=0.003f,worn_out_loss=0.3f;
// Sliding metres to worn out, by grade number (tyres.hpp); 0 the car's own.
inline constexpr std::array<float,12> tyre_life{6000.f,9000.f,8000.f,7000.f,6000.f,5000.f,4000.f,4000.f,3200.f,2500.f,3000.f,1800.f};
// The slips are the title's: along (rim - ground) / ground, across the tangent
// of the slip angle, both held within 10.
inline float slid_metres(float along,float across,float speed,float seconds) noexcept {
    if(!(seconds>0.f&&seconds<0.1f)||!std::isfinite(along)||!std::isfinite(across)||!std::isfinite(speed))return 0.f;
    const float v=std::max(std::fabs(speed),1.f);
    const float a=std::clamp(along,-10.f,10.f)*v,c=std::clamp(across,-10.f,10.f)*v;
    // A locked or spinning wheel at a standstill is not at 100 m/s.
    const float sliding=std::min(std::sqrt(a*a+c*c),30.f);
    return (sliding+rolling_share*std::fabs(speed))*seconds;
}
inline float worn_after(float worn,float metres,int grade,int level) noexcept {
    if(!(worn>=0.f))worn=0.f;
    if(grade<0||grade>=int(tyre_life.size())||!(metres>0.f))return std::min(worn,1.f);
    return std::min(worn+metres*use_rate(level)/tyre_life[size_t(grade)],1.f);
}
inline float worn_grip(float worn) noexcept {
    return worn>0.f?1.f-worn_out_loss*std::pow(std::min(worn,1.f),1.5f):1.f;
}

// Fuel: what the engine burns idling, and 0.40 litres for every kilowatt-hour
// it delivers (about a petrol engine's 300 g/kWh), times the rate.
inline constexpr float idle_litres_per_second=0.00025f,litres_per_kwh=0.40f,fuel_kg_per_litre=0.74f;
inline float fuel_litres(float power_w,float seconds,int level) noexcept {
    if(!(seconds>0.f&&seconds<0.1f)||!std::isfinite(power_w))return 0.f;
    const float kw=std::clamp(power_w,0.f,2.e6f)/1000.f;
    return (idle_litres_per_second+kw*litres_per_kwh/3600.f)*seconds*use_rate(level);
}

// Traction control. The slip is the title's own: (rim speed - ground speed)
// over the ground speed, positive for a spinning wheel. Level 1 lets a driven
// wheel slip 0.60, level 10 0.15, about where a tyre's grip peaks; getting
// going, under 2 m/s, up to three times that.
inline constexpr float tcs_floor=0.05f;
// Getting going, a slip ratio means little (under a few metres a second it is at
// its ceiling), and the engine needs the driven wheels to run ahead of the car
// to reach its torque. So the wheels may always run this far over the ground,
// metres a second, at level 1 and at level 10.
inline constexpr float tcs_lead_first=6.f,tcs_lead_last=2.5f;
inline float tcs_allowed_slip(int level,float speed) noexcept {
    const float step=float(std::clamp(level,1,aid_max)-1);
    const float base=0.60f-0.05f*step;
    const float lead=tcs_lead_first+(tcs_lead_last-tcs_lead_first)*step/float(aid_max-1);
    return std::isfinite(speed)?std::max(base,lead/std::max(std::fabs(speed),0.1f)):base;
}
// The share of the engine's torque let through, from the last step's: down
// quickly when a driven wheel spins past what the level allows, back slowly.
inline float tcs_step(float factor,int level,float spin,float speed,float seconds) noexcept {
    if(level<=0)return 1.f;
    if(!(factor>=0.f&&factor<=1.f))factor=1.f;
    if(!(seconds>0.f&&seconds<0.1f)||!std::isfinite(spin))return factor;
    const float allowed=tcs_allowed_slip(level,speed);
    const float target=std::clamp(allowed/std::max(spin,allowed),tcs_floor,1.f);
    const float rate=target<factor?30.f:4.f;
    return factor+(target-factor)*std::min(1.f,rate*seconds);
}

// Stability management. The car's turning is compared with what its front
// wheels ask for at its speed; more turning (or the other way) is braked at the
// outer front wheel, less at the inner rear one, as stability systems do.
struct Motion {
    // Radians a second, positive turning left.
    float yaw_rate{};
    // Metres a second forward, the front wheels' mean angle (left positive) and
    // the distance between the axles.
    float speed{},steer{},wheelbase{};
};
struct StabilityBrake {
    bool front{},right{};
    // In the units of the title's brake force; 0 for no braking.
    float force{};
    bool operator==(const StabilityBrake&) const noexcept=default;
};
inline constexpr float asm_min_speed=5.f,asm_grip=9.81f,asm_max_force=0.35f,asm_gain=0.6f;
// The turning error left alone, radians a second: less of it at a higher level.
inline float asm_deadband(int level) noexcept {return 0.20f-0.015f*float(std::clamp(level,1,aid_max)-1);}
inline StabilityBrake stability_brake(const AidSetup& setup,const Motion& m) noexcept {
    StabilityBrake out{};
    if(!(m.speed>=asm_min_speed&&m.speed<150.f)||!(m.wheelbase>0.5f&&m.wheelbase<12.f)||
       !std::isfinite(m.yaw_rate)||!std::isfinite(m.steer)||std::fabs(m.steer)>1.5f)return out;
    // What the steering asks, never more than the tyres could turn the car.
    const float most=asm_grip/m.speed;
    const float asked=std::clamp(m.speed*std::tan(m.steer)/m.wheelbase,-most,most);
    const auto force=[](float error,int level){return std::min(asm_max_force,error*asm_gain*float(level)/float(aid_max));};
    if(setup.oversteer&&std::fabs(m.yaw_rate)>0.1f){
        const float excess=(m.yaw_rate-asked)*(m.yaw_rate>0.f?1.f:-1.f)-asm_deadband(setup.oversteer);
        if(excess>0.f)return {true,m.yaw_rate>0.f,force(excess,setup.oversteer)};
    }
    if(setup.understeer&&std::fabs(asked)>0.1f&&m.yaw_rate*asked>=0.f){
        const float short_of=std::fabs(asked)-std::fabs(m.yaw_rate)-asm_deadband(setup.understeer);
        if(short_of>0.f)return {false,asked<0.f,force(short_of,setup.understeer)};
    }
    return out;
}

// Stage 9: Brake-based traction control (electronic diff-lock / per-wheel brake
// TCS). Applies individual brake force to a spinning driven wheel without cutting
// engine power; 0 = disabled. Same brake-force units as ASM (capped at 0.35).
inline float brake_tcs_force(int level,float wheel_slip,float speed_mps) noexcept {
    if(level<=0||!std::isfinite(wheel_slip)||!std::isfinite(speed_mps)||speed_mps<0.5f)return 0.f;
    const float allowed=tcs_allowed_slip(level,speed_mps);
    const float excess=wheel_slip-allowed;
    if(excess<=0.f)return 0.f;
    const float gain=0.25f+0.35f*float(std::clamp(level,1,aid_max)-1)/float(aid_max-1);
    return std::clamp(excess*gain,0.f,asm_max_force);
}

// Stage 9: Part-throttle / off-throttle compression (engine) braking on driven
// wheels. Scales smoothly with engine RPM above idle and caps at 0.18 so driven
// wheels never lock; 0 = disabled.
inline constexpr float engine_brake_max_force=0.18f;
inline float compression_brake_force(float rad_s,float idle_rad_s,float redline_rad_s,
                                     float speed_mps,float throttle,bool clutch_open,
                                     int strength_pct) noexcept {
    if(strength_pct<=0||clutch_open||!std::isfinite(rad_s+idle_rad_s+redline_rad_s+speed_mps+throttle))return 0.f;
    if(speed_mps<2.5f||throttle>0.08f||!(redline_rad_s>idle_rad_s*1.2f))return 0.f;
    const float low=idle_rad_s*1.15f;
    if(rad_s<=low)return 0.f;
    const float rpm_norm=std::clamp((rad_s-low)/(redline_rad_s-low),0.f,1.f);
    const float off_gas=std::clamp((0.08f-std::max(throttle,0.f))/0.08f,0.f,1.f);
    const float spd_fade=std::clamp((speed_mps-2.5f)/4.f,0.f,1.f);
    const float scale=std::clamp(float(strength_pct)*0.01f,0.f,1.f);
    return engine_brake_max_force*scale*off_gas*spd_fade*(0.25f+0.75f*rpm_norm*rpm_norm);
}
}

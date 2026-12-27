#pragma once
// The dyno: what the title's torque lookup (0x14519cf90) gives the player's
// engine. Called with the engine, its speed in rad/s and its boost, it returns
// the torque at full throttle; the torque step takes friction off that by how
// far the pedal is up. Sweeping it over the rev range therefore gives the
// whole curve without the car moving. Sources: docs/ENGINE_RESEARCH.md.
#include "drivetrain_parts.hpp"
#include "engine_parts.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <excpt.h>
#include <ostream>

namespace motorsport {
using TorqueLookup=float(*)(uintptr_t engine,float speed,float boost);
inline constexpr int curve_points=64;
inline constexpr float engine_rpm_per_rad=9.5492965855f;

// What the engine object and its model data hold beside the curve.
struct EngineFigures {
    // Idle and rev limit, rad/s, and the factor the title takes on the limit
    // for its cut (engine+0xd0).
    float idle{},limit{},cut{};
    // The five modifiers the lookup is given (engine+0xbc..0xcc): a power
    // modifier, an added torque, and three reductions.
    float power_mod{},added{},reduce_a{},reduce_b{},damage{};
    // The model's data (engine+0x10), shared by every car of the model: the
    // gain at boost -1 and 1, friction, the curve's scale and the boost rate.
    bool data{};
    float gain_off{},gain_full{},friction{},scale{},boost_rate{};
};
inline bool read_engine_figures(uintptr_t engine,EngineFigures& out) noexcept {
    if(!engine)return false;
    __try {
        const auto f=[](uintptr_t at){return *reinterpret_cast<const float*>(at);};
        EngineFigures v{};
        v.idle=f(engine+0x74);v.limit=f(engine+0x70);v.cut=f(engine+0xd0);
        v.power_mod=f(engine+0xbc);v.added=f(engine+0xc0);v.reduce_a=f(engine+0xc4);v.reduce_b=f(engine+0xc8);v.damage=f(engine+0xcc);
        if(const auto data=*reinterpret_cast<const uintptr_t*>(engine+0x10)){
            v.data=true;v.gain_full=f(data+0x50);v.gain_off=f(data+0x54);v.friction=f(data+0x1c);v.scale=f(data+0x20);v.boost_rate=f(data+0x4c);
        }
        out=v;return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool plausible_rev_range(float idle,float limit) noexcept {
    return std::isfinite(idle)&&std::isfinite(limit)&&idle>0.f&&limit>idle&&limit<5000.f;
}

// The curve from idle to the rev limit, at full boost and with none.
struct EngineCurve {
    float idle{},limit{};
    // Speed in rad/s, torque in N·m.
    std::array<float,curve_points> speed{},full{},off{};
    bool operator==(const EngineCurve&) const noexcept=default;
};
// Calls the lookup only; nothing of the engine is written. `limit`, when
// given, is where the car's own curve ends, for an engine whose rev limit is
// raised while this runs.
inline bool sweep_curve(TorqueLookup lookup,uintptr_t engine,EngineCurve& out,float limit=0.f) noexcept {
    EngineFigures figures{};
    if(!lookup||!read_engine_figures(engine,figures))return false;
    if(limit>0.f)figures.limit=limit;
    if(!plausible_rev_range(figures.idle,figures.limit))return false;
    EngineCurve curve{};curve.idle=figures.idle;curve.limit=figures.limit;
    for(int i=0;i<curve_points;++i){
        const float speed=i+1==curve_points?figures.limit:figures.idle+(figures.limit-figures.idle)*float(i)/float(curve_points-1);
        curve.speed[size_t(i)]=speed;
        curve.full[size_t(i)]=lookup(engine,speed,1.f);
        curve.off[size_t(i)]=lookup(engine,speed,-1.f);
        if(!std::isfinite(curve.full[size_t(i)])||!std::isfinite(curve.off[size_t(i)]))return false;
    }
    out=curve;return true;
}
inline float power_kw(float torque_nm,float speed) noexcept {return torque_nm*speed/1000.f;}
// Mechanical horsepower.
inline float kw_to_hp(float kw) noexcept {return kw/0.745699872f;}
struct CurvePeaks {float torque_nm{},torque_rpm{},power_kw{},power_rpm{};};
inline CurvePeaks curve_peaks(const EngineCurve& c) noexcept {
    CurvePeaks p{};
    for(int i=0;i<curve_points;++i){
        const float speed=c.speed[size_t(i)],torque=c.full[size_t(i)],power=power_kw(torque,speed);
        if(torque>p.torque_nm){p.torque_nm=torque;p.torque_rpm=speed*engine_rpm_per_rad;}
        if(power>p.power_kw){p.power_kw=power;p.power_rpm=speed*engine_rpm_per_rad;}
    }
    return p;
}
// The swept torque at a speed, straight between the two points around it.
inline float curve_at(const EngineCurve& c,float speed,bool full) noexcept {
    const auto& t=full?c.full:c.off;
    if(!(speed>c.speed.front()))return t.front();
    for(int i=1;i<curve_points;++i){
        const float a=c.speed[size_t(i-1)],b=c.speed[size_t(i)];
        if(speed<=b)return b>a?t[size_t(i-1)]+(t[size_t(i)]-t[size_t(i-1)])*(speed-a)/(b-a):t[size_t(i)];
    }
    return t.back();
}

// The three places that call the lookup.
inline constexpr int engine_sites=3;
inline constexpr std::array<const char*,engine_sites> engine_site_names{"pass","step","throttle"};
struct EngineSample {
    uint64_t tick{},model{};
    uint32_t site{};
    float speed{},boost{},torque{};
    bool manual{};
    // What the caller was given: the fitted build's figure.
    float used{};
};
// The curve with a build's factor on it, sitting `curve_shift` higher and
// reaching `limit_shift` further, both rad/s, for parts that move the revs.
inline EngineCurve scaled_curve(const EngineCurve& c,const EngineBuild& build,float curve_shift=0.f,float limit_shift=0.f) noexcept {
    EngineCurve out=c;
    const bool moved=curve_shift>0.f||limit_shift>0.f;
    if(moved)out.limit=c.limit+limit_shift;
    for(int i=0;i<curve_points;++i){
        if(moved){
            const float speed=i+1==curve_points?out.limit:c.idle+(out.limit-c.idle)*float(i)/float(curve_points-1);
            const float at=curve_speed(speed,curve_shift,c.idle);
            out.speed[size_t(i)]=speed;out.full[size_t(i)]=curve_at(c,at,true);out.off[size_t(i)]=curve_at(c,at,false);
        }
        const float scale=torque_scale(build,out.speed[size_t(i)],c.idle,out.limit);
        out.full[size_t(i)]*=scale;out.off[size_t(i)]*=scale;
    }
    return out;
}
// How far a call of the title's is from the swept curve, as a share of the
// curve; negative when the call cannot be compared (part boost on a car whose
// torque depends on it, or outside the swept range).
inline float curve_error(const EngineCurve& c,const EngineFigures& f,const EngineSample& s) noexcept {
    const bool flat=f.data&&f.gain_off==f.gain_full;
    const bool full=flat||s.boost>=0.999f,off=s.boost<=-0.999f;
    if((!full&&!off)||!(s.speed>=c.idle&&s.speed<=c.limit))return -1.f;
    const float want=curve_at(c,s.speed,full);
    return std::abs(want)>1.f?std::abs(s.torque-want)/std::abs(want):-1.f;
}
inline const char* engine_trace_header() noexcept {return "tick_ms,model,site,manual,rpm,boost,torque_nm,used_nm\n";}
inline void engine_trace_row(std::ostream& out,const EngineSample& s) {
    out<<s.tick<<','<<std::hex<<s.model<<std::dec<<','<<engine_site_names[std::min<size_t>(s.site,engine_sites-1)]<<','<<int(s.manual)<<','
       <<s.speed*engine_rpm_per_rad<<','<<s.boost<<','<<s.torque<<','<<s.used<<'\n';
}
// The car's own curve beside the fitted one, at the fitted one's speeds. Above
// its own rev limit the car has no torque.
inline void write_curve(std::ostream& out,const EngineCurve& c,const EngineCurve& fitted) {
    out<<"rpm,torque_nm,power_hp,torque_no_boost_nm,fitted_nm,fitted_hp\n";
    for(int i=0;i<curve_points;++i){
        const float speed=fitted.speed[size_t(i)],with=fitted.full[size_t(i)];
        const bool same=speed==c.speed[size_t(i)],within=speed<=c.limit;
        const float own=same?c.full[size_t(i)]:within?curve_at(c,speed,true):0.f;
        const float off=same?c.off[size_t(i)]:within?curve_at(c,speed,false):0.f;
        out<<speed*engine_rpm_per_rad<<','<<own<<','<<kw_to_hp(power_kw(own,speed))<<','<<off<<','<<with<<','<<kw_to_hp(power_kw(with,speed))<<'\n';
    }
}
}

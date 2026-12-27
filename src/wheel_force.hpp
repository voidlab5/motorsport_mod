#pragma once
// Force feedback: how the road pulls on the steering wheel, and what keeps that
// within bounds. Torque is -1 to 1 of the wheel's own, positive to the right.
// Our own model of a front axle; the reference game's was not read.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace motorsport::wheel {
struct CarMotion {
    float forward{},right{};  // the car's speed along itself, m/s
    float yaw{};              // rad/s, positive turning left
    float road_angle{};       // of the front wheels, rad, positive left
    bool grounded{true};
};
// From the car, at the script's rate.
struct RoadForce {
    float align{};    // the tyres pulling the wheel towards where the car goes
    float damping{};  // against the wheel's speed
    float friction{}; // the weight of standing tyres
};
// Front axle ahead of the centre; the tyres' slip angle at half their grip and
// where their own trail is used up.
inline constexpr float front_axle_m=1.35f,slip_half=0.08f,slip_lost=0.16f;
inline float front_slip(const CarMotion& m) noexcept {
    const float across=m.right-m.yaw*front_axle_m;
    const float moving=std::atan2(-across,std::max(std::abs(m.forward),0.5f));
    return (m.forward<0.f?-m.road_angle:m.road_angle)-moving;
}
inline RoadForce road_force(const CarMotion& m) noexcept {
    RoadForce f;
    if(!std::isfinite(m.forward+m.right+m.yaw+m.road_angle))return f;
    const float speed=std::hypot(m.forward,m.right);
    const float rolling=std::clamp((speed-0.5f)/8.f,0.f,1.f);
    if(!m.grounded){f.damping=0.02f;return f;}
    f.damping=0.20f-0.12f*rolling;
    f.friction=0.28f*(1.f-rolling);
    const float slip=front_slip(m);
    const float grip=std::tanh(slip/slip_half);
    // Caster's trail stays; the tyre's own falls away as it slides, which is
    // what makes the wheel go light when the front lets go.
    const float trail=0.4f+0.6f*std::max(0.f,1.f-std::abs(slip)/slip_lost);
    const float load=0.75f+0.25f*std::clamp(speed/40.f,0.f,1.f);
    f.align=std::clamp(grip*trail*load*rolling*1.35f,-1.f,1.f);
    return f;
}
// At the wheel's rate, with its own position and speed. Position is -1 to 1 of
// its travel, speed in that per second, `lock` the position of full lock.
inline float wheel_torque(const RoadForce& f,float position,float speed,float lock) noexcept {
    float t=f.align-f.damping*std::clamp(speed,-4.f,4.f)-f.friction*std::clamp(speed*6.f,-1.f,1.f);
    // A wall past full lock.
    const float past=std::abs(position)-lock;
    if(past>0.f&&lock<0.999f)t-=std::copysign(std::min(past*25.f,1.f),position);
    return std::clamp(t,-1.f,1.f);
}
// The last step before the motor: strength, a limit on how fast the force may
// change, silence when the game stops feeding it, and a cut if the wheel runs
// away, which a force the wrong way round does.
class ForceGuard {
public:
    static constexpr float slew_per_s=25.f,runaway_speed=1.6f;
    static constexpr uint64_t stale_ms=150,runaway_ms=120,cut_ms=3000;
    float step(float wanted,float strength,float speed,uint64_t now,uint64_t fed,float seconds) noexcept {
        if(!std::isfinite(wanted)||now<cut_until_||now-fed>stale_ms){out_=0.f;since_=0;return 0.f;}
        const float cap=std::clamp(strength,0.f,1.f);
        const float target=std::clamp(wanted,-1.f,1.f)*cap;
        const float most=slew_per_s*std::clamp(seconds,0.f,0.02f)*cap;
        out_+=std::clamp(target-out_,-most,most);
        // Pushing the same way the wheel is already flying.
        if(std::abs(speed)>runaway_speed&&std::abs(out_)>0.3f*cap&&out_*speed>0.f){
            if(!since_)since_=now;
            else if(now-since_>=runaway_ms){cut_until_=now+cut_ms;++cuts_;out_=0.f;since_=0;}
        }else since_=0;
        return out_;
    }
    void rest() noexcept {out_=0.f;since_=0;}
    [[nodiscard]] uint32_t cuts() const noexcept {return cuts_;}
private:
    float out_{};
    uint64_t since_{},cut_until_{};
    uint32_t cuts_{};
};
}

#pragma once
#include <cmath>

// The reference game with its real clutch pedal in use: the idle floor is gone, the
// engine dies below half its idle speed, and a dead engine gives no drive until
// the clutch is held fully down with more than a quarter throttle, or the
// wheels turn it past idle again. The automatic clutch never stalls.
//
// One difference: the title never lets its engine fall below idle, so the
// stall is judged from the speed the wheels would turn the engine at once the
// clutch is fully in, and more than a quarter throttle holds the engine up.
namespace motorsport {
inline constexpr float stall_fraction=0.5f,restart_throttle=0.25f;
struct StallInput {
    bool pedal_used{};      // the clutch has been pressed since manual came on
    float engagement{1.f};  // 0 open, 1 fully in
    float wheel_rpm{-1.f};  // what the wheels would turn the engine at; negative when unknown
    float idle_rpm{};
    float throttle{};       // 0 to 1
};
// The accelerator, 0 to 1, out of the game's signed pedal: positive drives
// forward; negative brakes, or drives once reverse is selected. Braking must
// neither hold a stalling engine up nor start a stalled one.
inline float gas_pedal(float pedal,bool reversing) noexcept {
    if(!std::isfinite(pedal))return 0.f;
    const float gas=reversing?-pedal:pedal;
    return gas<0.f?0.f:gas>1.f?1.f:gas;
}
enum class StallEvent {none,stalled,restarted,bump_started};
inline const char* stall_event_name(StallEvent e) noexcept {
    switch(e){case StallEvent::none:return "none";case StallEvent::stalled:return "stalled";
        case StallEvent::restarted:return "restarted";case StallEvent::bump_started:return "bump-started";}
    return "unknown";
}
inline StallEvent stall_step(bool& stalled,const StallInput& in) noexcept {
    if(!in.pedal_used)return StallEvent::none;
    const bool known=std::isfinite(in.wheel_rpm)&&std::isfinite(in.idle_rpm)&&in.wheel_rpm>=0.f&&in.idle_rpm>0.f;
    const bool pressed=std::isfinite(in.throttle)&&in.throttle>restart_throttle;
    if(stalled){
        if(in.engagement<=0.f&&pressed){stalled=false;return StallEvent::restarted;}
        if(known&&in.engagement>=1.f&&in.wheel_rpm>in.idle_rpm){stalled=false;return StallEvent::bump_started;}
        return StallEvent::none;
    }
    if(known&&!pressed&&in.engagement>=1.f&&in.wheel_rpm<in.idle_rpm*stall_fraction){stalled=true;return StallEvent::stalled;}
    return StallEvent::none;
}
}

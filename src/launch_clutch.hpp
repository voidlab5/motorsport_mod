#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// The reference game's automatic clutch pulling away from a standstill: while it
// slips it passes the engine's torque a little over (up to an eighth more as the
// speeds differ by over 500 rpm) and a twentieth of the engine's full torque.
// The title lets its clutch up on its own ramp instead. Only the pull-away:
// after a shift reference follows another rule.
namespace motorsport {
inline constexpr float slip_free_rpm=500.f,slip_span_rpm=8000.f,slip_most=1.125f,slip_share=0.05f;
// Torque the slipping clutch passes. The reference game takes the share from full torque; the
// torque at hand stands in for it, which is the same at full throttle.
inline float ref_slip_torque(float torque,float difference_rpm) noexcept {
    const float over=std::max(0.f,std::abs(difference_rpm)-slip_free_rpm);
    return torque*(std::min(1.f+over/slip_span_rpm,slip_most)+slip_share);
}
// Engagement that passes that much, never above the title's own. `full` is the
// title's slip torque at full engagement; anything unusable leaves its value.
inline float launch_engagement(float stock,float torque,float difference_rpm,float full) noexcept {
    if(!std::isfinite(stock)||!std::isfinite(torque)||!std::isfinite(difference_rpm)||!std::isfinite(full)||
       stock<0.f||stock>1.001f||torque<=0.f||full<=0.f)return stock;
    return std::min(stock,ref_slip_torque(torque,difference_rpm)/full);
}
// A pull-away starts in first or reverse with the wheels well below the engine's
// idle, and is over once engine and wheels meet or the gear changes.
inline bool launch_step(bool& launching,bool pulling_gear,float engine_rpm,float wheel_rpm,float idle_rpm) noexcept {
    if(!pulling_gear||!(wheel_rpm>=0.f)||!(idle_rpm>0.f)||!std::isfinite(engine_rpm)){launching=false;return false;}
    if(wheel_rpm<idle_rpm*0.5f)launching=true;
    else if(engine_rpm-wheel_rpm<=100.f)launching=false;
    return launching;
}
// One physics step of a pull-away, for launch-<token>.csv.
struct LaunchRow {
    uint64_t id{},tick{};
    float engine_rpm{},wheel_rpm{},torque{},full{},stock{},written{};
};
inline constexpr size_t launch_capacity=128;
}

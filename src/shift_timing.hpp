#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace motorsport {
// Values observed around the stock gearbox step, not synthetic RPM or gear writes.
struct ShiftSample {
    uintptr_t config{};
    int engaged{-1},wanted{-1},first{1},count{},state{};
    float elapsed{},common{},up{},down{},coupling{},coupling_target{};
    bool rpm_gate{},cut{};
};
inline bool shift_sample_valid(const ShiftSample& s) noexcept {
    auto duration=[](float v){return std::isfinite(v)&&v>=0.f&&v<=5.f;};
    return s.config&&s.count>=2&&s.count<=16&&s.first>=0&&s.first<s.count&&s.engaged>=0&&s.engaged<s.count&&
        s.wanted>=0&&s.wanted<s.count&&s.state>=0&&s.state<=4&&std::isfinite(s.elapsed)&&s.elapsed>=0.f&&s.elapsed<=15.f&&
        duration(s.common)&&duration(s.up)&&duration(s.down)&&std::isfinite(s.coupling)&&std::isfinite(s.coupling_target);
}
inline float native_shift_duration(const ShiftSample& s) noexcept {
    return s.common>0.f?s.common:(s.wanted==s.first||s.wanted<=s.engaged?s.down:s.up);
}
inline bool adjacent_forward(const ShiftSample& s) noexcept {return s.engaged>=s.first&&s.wanted>=s.first&&std::abs(s.wanted-s.engaged)==1;}
// Assembly shows the title compares elapsed before advancing it by dt, and
// commits/reset only via its own state machine. This proves an observed
// native increment: same shift/config, no completion, positive measured dt.
struct TimerDecision {bool matched{},adjust{};float next{},duration{},increment{};};
inline TimerDecision shift_timer_decide(const ShiftSample& before,const ShiftSample& after,float dt,float rate) noexcept {
    TimerDecision d{};
    if(!shift_sample_valid(before)||!shift_sample_valid(after)||!adjacent_forward(before)||
       before.config!=after.config||before.engaged!=after.engaged||before.wanted!=after.wanted||before.first!=after.first||before.count!=after.count||
       before.common!=after.common||before.up!=after.up||before.down!=after.down||before.rpm_gate!=after.rpm_gate||
       !std::isfinite(dt)||dt<=0.f||dt>0.1f||!std::isfinite(rate)||rate<0.5f||rate>1.5f)return d;
    d.duration=native_shift_duration(before);
    d.increment=after.elapsed-before.elapsed;
    if(d.duration<0.015f||d.duration>3.f||before.elapsed>=d.duration||d.increment<=0.f||
       std::abs(d.increment-dt)>std::max(0.00005f,dt*0.01f))return d;
    d.matched=true;d.next=after.elapsed;
    if(rate==1.f)return d;
    // Never force completion; native comparison and RPM/clutch gates remain
    // authoritative. On disable, stock simply consumes its existing progress.
    if(rate>1.f&&after.elapsed>=d.duration)return d;
    const float next=std::min(d.duration,before.elapsed+d.increment*rate);
    if(!std::isfinite(next)||next<before.elapsed||next==after.elapsed)return d;
    if((rate>1.f&&next<after.elapsed)||(rate<1.f&&next>after.elapsed))return d;
    d.next=next;d.adjust=true;return d;
}
// The reference game engages the new gear at once and lets its clutch drag the revs
// down, starting to pull once they are within a fifth of the redline of that
// gear's wheel speed. The title keeps its clutch open while its own timer runs,
// so for an upshift the wait ends at that point. Downshifts stay the title's:
// it already blips the engine with the clutch open, as the reference game does.
inline constexpr float ref_engage_fraction=0.2f;
// The reference game takes no further shift for twelve steps after the clutch has locked.
inline constexpr uint64_t ref_lockout_ms=200;
inline bool ref_engage_ready(float engine_rpm,float wheel_rpm,float from_ratio,float to_ratio,float redline_rpm) noexcept {
    if(!std::isfinite(engine_rpm)||!std::isfinite(wheel_rpm)||!std::isfinite(from_ratio)||!std::isfinite(to_ratio)||
       !std::isfinite(redline_rpm)||engine_rpm<0.f||wheel_rpm<0.f||to_ratio<=0.f||from_ratio<=to_ratio||redline_rpm<=0.f)return false;
    return engine_rpm-wheel_rpm*to_ratio/from_ratio<=redline_rpm*ref_engage_fraction;
}
inline float native_torque_multiplier(const ShiftSample& s) noexcept {
    if(s.state==0)return 1.f;
    if(s.state==1||s.state==2)return s.cut?0.f:1.f;
    if(s.state==4&&std::isfinite(s.coupling)&&s.coupling>=0.f&&s.coupling<=1.f)return s.coupling;
    if(s.state==3)return 0.f;
    return -1.f;
}
}

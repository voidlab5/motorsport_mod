#pragma once
#include "manual_policy.hpp"
#include "shift_timing.hpp"
#include <cmath>
#include <algorithm>
namespace motorsport {
// The gearbox update's seventh argument is the stock effective ratio times
// the driven-wheel angular-speed aggregate. It is not necessarily equal to
// actual engine speed, particularly at idle, during shifts or wheel slip.
struct ClutchObservation {
    float shaft_rad_s{},effective_ratio{},ratio_scale{},ramp{}, slip{}, capacity{};
    float throttle{},dt{},speed{},rpm{},redline{};
    int engaged{},wanted{},first{},state{};
    float gear_ratio{},coupling{},target{},gate{};
    bool cut{};
};
struct ClutchEvidence {
    bool valid{},ratio_matches{},moving{},coupled_candidate{};
    float shaft_rpm{},difference{},lower_gear_rpm{-1.f};
};
inline ClutchEvidence clutch_evidence(const ClutchObservation& s,float lower_ratio) noexcept {
    ClutchEvidence e{};
    auto fraction=[](float v){return std::isfinite(v)&&v>=0.f&&v<=1.001f;};
    if(!std::isfinite(s.shaft_rad_s)||std::abs(s.shaft_rad_s)>6000.f||
       !std::isfinite(s.effective_ratio)||!std::isfinite(s.ratio_scale)||s.ratio_scale<=0.f||
       !std::isfinite(s.gear_ratio)||s.effective_ratio==0.f||s.gear_ratio==0.f||
       !fraction(s.ramp)||!fraction(s.coupling)||!fraction(s.target)||!fraction(s.gate)||
       !std::isfinite(s.slip)||!std::isfinite(s.capacity)||
       !std::isfinite(s.throttle)||std::abs(s.throttle)>1.1f||
       !std::isfinite(s.dt)||s.dt<=0.f||s.dt>0.1f||
       !std::isfinite(s.speed)||s.speed<0.f||s.speed>200.f||
       !std::isfinite(s.rpm)||s.rpm<0.f||s.rpm>50000.f||
       !std::isfinite(s.redline)||s.redline<=0.f||s.redline>50000.f||
       s.state<0||s.state>4||s.engaged<0||s.wanted<0||s.first<0)return e;
    e.valid=true;
    const float expected=s.gear_ratio*s.ratio_scale;
    e.ratio_matches=std::isfinite(expected)&&std::abs(s.effective_ratio-expected)<=std::max(0.0001f,std::abs(expected)*0.01f);
    e.shaft_rpm=std::abs(s.shaft_rad_s)*9.5492965855f;
    e.difference=s.rpm-e.shaft_rpm;
    e.moving=s.speed>=3.f;
    e.coupled_candidate=e.moving&&e.ratio_matches&&s.engaged==s.wanted&&s.engaged>=s.first&&
        s.shaft_rad_s>=0.f&&s.gate>=0.99f&&s.coupling>=0.95f&&!s.cut;
    // Informational only: Never use this candidate to permit a downshift.
    // The relationship must be verified with moving stock data first.
    if(e.ratio_matches&&s.engaged>s.first&&s.engaged==s.wanted&&s.shaft_rad_s>=0.f&&
       s.gear_ratio>0.f&&std::isfinite(lower_ratio)&&lower_ratio>s.gear_ratio){
        const float rpm=e.shaft_rpm*lower_ratio/s.gear_ratio;
        if(std::isfinite(rpm)&&rpm<=100000.f)e.lower_gear_rpm=rpm;
    }
    return e;
}
}

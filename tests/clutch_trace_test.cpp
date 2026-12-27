#include "clutch_trace.hpp"
#include <iostream>
#include <cstdlib>
#include <limits>
using namespace motorsport;
void check(bool v,const char* why){if(!v){std::cerr<<why<<'\n';std::exit(1);}}
int main(){
    ClutchObservation s{};
    s.shaft_rad_s=200.f;s.effective_ratio=10.f;s.ratio_scale=5.f;s.gear_ratio=2.f;
    s.ramp=1.f;s.slip=0.f;s.capacity=1.f;s.throttle=0.5f;s.dt=0.02f;s.speed=15.f;
    s.rpm=1909.8593f;s.redline=6000.f;s.engaged=s.wanted=2;s.first=1;s.state=1;
    s.coupling=s.target=s.gate=1.f;
    auto e=clutch_evidence(s,3.5f);
    check(e.valid&&e.moving&&e.ratio_matches&&e.coupled_candidate,"valid stock moving coupling candidate");
    check(std::abs(e.shaft_rpm-1909.8593f)<0.01f&&std::abs(e.lower_gear_rpm-3342.254f)<0.02f,"shaft RPM and lower-gear candidate");
    s.cut=true;s.gate=0.f;s.rpm=650.f;e=clutch_evidence(s,3.5f);
    check(e.valid&&!e.coupled_candidate&&e.lower_gear_rpm>3000.f,"free engine RPM not used as shaft RPM");
    s.cut=false;s.gate=1.f;s.speed=0.f;check(!clutch_evidence(s,3.5f).coupled_candidate,"parked not calibration");
    s.speed=10.f;s.wanted=1;check(clutch_evidence(s,3.5f).lower_gear_rpm<0.f,"shifting ratio untrusted");
    s.wanted=2;s.effective_ratio=6.f;check(!clutch_evidence(s,3.5f).ratio_matches,"ratio mismatch");
    s.effective_ratio=10.f;s.shaft_rad_s=-200.f;check(!clutch_evidence(s,3.5f).coupled_candidate,"negative shaft forward observation not calibration");
    s.shaft_rad_s=200.f;s.dt=0.2f;check(!clutch_evidence(s,3.5f).valid,"invalid dt");
    s.dt=0.02f;s.coupling=std::numeric_limits<float>::quiet_NaN();check(!clutch_evidence(s,3.5f).valid,"nonfinite coupling");
    s.coupling=1.f;s.gate=-1.f;check(!clutch_evidence(s,3.5f).valid,"unknown gate");
    s.gate=1.f;s.ratio_scale=0.f;check(!clutch_evidence(s,3.5f).valid,"zero ratio scale");
    std::cout<<"Clutch trace tests passed: raw data validity, axis RPM, shift/ratio/sign gates and coupled calibration candidates.\n";
}

#include "shift_timing.hpp"
#include <cstdlib>
#include <iostream>
using namespace motorsport;
void check(bool v,const char* why){if(!v){std::cerr<<why<<'\n';std::exit(1);}}
int main(){
    ShiftSample a{123,1,2,1,4,1,0.02f,0.f,0.20f,0.30f,0.8f,1.f,false,false};
    auto b=a;b.elapsed+=0.016f;
    auto d=shift_timer_decide(a,b,0.016f,1.f);check(d.matched&&!d.adjust&&d.duration==0.20f,"stock clock observed");
    d=shift_timer_decide(a,b,0.016f,0.5f);check(d.matched&&d.adjust&&std::abs(d.next-0.028f)<0.00001f,"slower bounded clock");
    d=shift_timer_decide(a,b,0.016f,1.5f);check(d.matched&&d.adjust&&std::abs(d.next-0.044f)<0.00001f,"faster bounded clock");
    a.engaged=2;a.wanted=1;b=a;b.elapsed+=0.016f;check(shift_timer_decide(a,b,0.016f,1.f).duration==0.30f,"direction threshold");
    a.common=0.25f;b=a;b.elapsed+=0.016f;check(shift_timer_decide(a,b,0.016f,1.f).duration==0.25f,"common threshold priority");
    b.engaged=1;b.elapsed=0;check(!shift_timer_decide(a,b,0.016f,0.5f).matched,"completion never modified");
    b=a;b.elapsed+=0.01f;check(!shift_timer_decide(a,b,0.016f,1.5f).matched,"unproven dt rejected");
    b=a;b.elapsed+=0.016f;b.config=124;check(!shift_timer_decide(a,b,0.016f,1.5f).matched,"identity change rejected");
    b=a;b.elapsed+=0.016f;b.common=0.5f;check(!shift_timer_decide(a,b,0.016f,1.5f).matched,"config mutation rejected");
    a.elapsed=0.26f;b=a;b.elapsed+=0.016f;check(!shift_timer_decide(a,b,0.016f,0.5f).matched,"native RPM gate wait not extended");
    a.elapsed=0.24f;b=a;b.elapsed+=0.016f;check(!shift_timer_decide(a,b,0.016f,1.5f).adjust,"no faster write past threshold");
    d=shift_timer_decide(a,b,0.016f,0.5f);check(d.adjust&&d.next<0.25f,"slower clock before completion");
    a.elapsed=0.01f;a.engaged=0;a.wanted=1;b=a;b.elapsed+=0.016f;check(!shift_timer_decide(a,b,0.016f,0.5f).matched,"reverse never modified");
    a.engaged=1;a.wanted=3;b=a;b.elapsed+=0.016f;check(!shift_timer_decide(a,b,0.016f,0.5f).matched,"skip shift not modified");
    a.wanted=2;b=a;b.elapsed+=0.016f;check(!shift_timer_decide(a,b,0.016f,2.f).matched,"rate outside bounds");
    a.state=1;a.cut=true;check(native_torque_multiplier(a)==0,"native cut");a.cut=false;check(native_torque_multiplier(a)==1,"native full");a.state=3;check(native_torque_multiplier(a)==0,"native disengaged");a.state=4;check(native_torque_multiplier(a)==a.coupling,"native coupling");
    // The reference game: redline 5000, so the clutch pulls within 1000 RPM of the new gear.
    check(!ref_engage_ready(5000.f,5000.f,2.f,1.f,5000.f),"revs still far above the new gear");
    check(!ref_engage_ready(3501.f,5000.f,2.f,1.f,5000.f)&&ref_engage_ready(3500.f,5000.f,2.f,1.f,5000.f),"a fifth of redline above it");
    check(ref_engage_ready(2000.f,5000.f,2.f,1.f,5000.f),"already below the new gear");
    check(ref_engage_ready(900.f,0.f,2.f,1.f,5000.f),"at a standstill there is nothing to wait for");
    check(!ref_engage_ready(1000.f,3000.f,1.f,2.f,5000.f)&&!ref_engage_ready(1000.f,3000.f,1.f,1.f,5000.f),"downshifts stay the title's");
    check(!ref_engage_ready(1000.f,-1.f,2.f,1.f,5000.f)&&!ref_engage_ready(NAN,3000.f,2.f,1.f,5000.f),"unknown values never engage");
    std::cout<<"Shift timing tests passed: native matched delta, thresholds, faster/slower, completion, identity, config, RPM gate, reverse, skip and torque gate.\n";
}

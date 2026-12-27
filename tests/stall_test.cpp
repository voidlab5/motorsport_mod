#include "stall.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace motorsport;
namespace {
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
// Idle 800 rpm, so reference stalls below 400.
StallInput at(float engagement,float wheels,float throttle,bool used=true){return {used,engagement,wheels,800.f,throttle};}
}
int main(){
    bool stalled=false;
    check(stall_step(stalled,at(1.f,0.f,0.f,false))==StallEvent::none&&!stalled,"the automatic clutch never stalls");
    check(stall_step(stalled,at(0.f,0.f,0.f))==StallEvent::none&&!stalled,"clutch held at a standstill");
    check(stall_step(stalled,at(0.5f,0.f,0.f))==StallEvent::none&&!stalled,"not until the clutch is fully in");
    check(stall_step(stalled,at(1.f,400.f,0.f))==StallEvent::none&&!stalled,"half idle still runs");
    check(stall_step(stalled,at(1.f,0.f,0.3f))==StallEvent::none&&!stalled,"throttle pulls away");
    check(stall_step(stalled,at(1.f,-1.f,0.f))==StallEvent::none&&!stalled,"unknown wheel speed never stalls");
    check(stall_step(stalled,at(1.f,std::numeric_limits<float>::quiet_NaN(),0.f))==StallEvent::none&&!stalled,"nonfinite wheel speed");
    check(stall_step(stalled,at(1.f,399.f,0.25f))==StallEvent::stalled&&stalled,"let in below half idle without throttle");

    check(stall_step(stalled,at(1.f,0.f,1.f))==StallEvent::none&&stalled,"throttle alone does not restart it");
    check(stall_step(stalled,at(0.f,0.f,0.f))==StallEvent::none&&stalled,"clutch alone does not restart it");
    check(stall_step(stalled,at(0.f,0.f,0.25f))==StallEvent::none&&stalled,"a quarter throttle is not enough");
    check(stall_step(stalled,at(0.5f,0.f,1.f))==StallEvent::none&&stalled,"the clutch must be fully down");
    check(stall_step(stalled,at(1.f,800.f,0.f))==StallEvent::none&&stalled,"rolling at idle speed does not turn it over");
    check(stall_step(stalled,at(0.f,0.f,0.26f))==StallEvent::restarted&&!stalled,"clutch down and throttle restarts");

    // Braking is not the accelerator; reversing is.
    check(gas_pedal(1.f,false)==1.f&&gas_pedal(-1.f,false)==0.f,"the brake gives no gas going forward");
    check(gas_pedal(-0.5f,true)==0.5f&&gas_pedal(0.5f,true)==0.f,"in reverse the pedals swap");
    check(gas_pedal(std::numeric_limits<float>::quiet_NaN(),false)==0.f&&gas_pedal(3.f,false)==1.f,"nonfinite and over range");
    stalled=true;
    check(stall_step(stalled,at(0.f,0.f,gas_pedal(-1.f,false)))==StallEvent::none&&stalled,"clutch and brake do not restart it");

    stalled=true;
    check(stall_step(stalled,at(1.f,801.f,0.f))==StallEvent::bump_started&&!stalled,"the wheels turn it past idle");
    stalled=true;
    check(stall_step(stalled,at(0.f,3000.f,0.f))==StallEvent::none&&stalled,"no bump start with the clutch down");
    std::cout<<"stall tests passed\n";
}

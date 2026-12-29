#include "manual_policy.hpp"
#include <cstdlib>
#include <iostream>
using namespace motorsport;
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
int main(){
    ManualFrame f{4,0,3,1,1,1,0,1,650,5250,{-2.8f,2.76f,1.56f,1.f},false};
    auto d=manual_decide(f,-1,0);check(d.constrain&&d.target==1&&d.minimum==1&&d.maximum==1,"first holds: the brake cannot take reverse");
    d=manual_decide(f,1,1);check(d.constrain&&d.target==2&&d.minimum==2&&d.maximum==2,"upshift");
    f.engaged=f.wanted=2;f.rpm=2500;d=manual_decide(f,2,-1);check(d.target==1&&d.result==ManualResult::down&&d.predicted_rpm>4400,"safe downshift");
    f.rpm=4000;d=manual_decide(f,2,-1);check(d.target==1&&d.result==ManualResult::down&&d.predicted_rpm>5250,"over-rev downshift accepted, as the reference game does");
    d=manual_decide(f,1,0);check(d.target==1&&d.constrain,"pending downshift kept");
    f.drive_state=3;d=manual_decide(f,2,-1);check(d.target==2&&d.result==ManualResult::shifting,"clutch open refused");
    f.drive_state=1;f.torque_cut=true;d=manual_decide(f,2,-1);check(d.target==1&&d.result==ManualResult::down,"moving with the clutch cut");
    f.torque_cut=false;
    f.drive_state=1;f.wanted=3;d=manual_decide(f,2,-1);check(d.target==2&&d.result==ManualResult::shifting,"in-flight shift refused");
    f.wanted=2;f.minimum=2;d=manual_decide(f,1,0);check(!d.constrain&&d.result==ManualResult::script_range,"script range wins");
    d=manual_decide(f,2,-1);check(d.target==2&&d.result==ManualResult::boundary,"script minimum wins");
    f.minimum=0;f.engaged=f.wanted=0;d=manual_decide(f,-1,0);check(d.constrain&&d.target==0&&d.minimum==0&&d.maximum==0,"switched on in reverse, reverse held");
    d=manual_decide(f,0,1);check(d.target==0&&d.result==ManualResult::reverse,"no first while rolling back");
    f.stationary=true;d=manual_decide(f,0,1);check(d.target==1&&d.minimum==1&&d.maximum==1&&d.result==ManualResult::up,"up out of reverse, stopped");
    d=manual_decide(f,0,-1);check(d.target==0&&d.result==ManualResult::reverse,"nothing below reverse");
    d=manual_decide(f,1,0);check(d.minimum==1&&d.maximum==1,"the chosen gear is asked for, whatever the title has in");
    f.engaged=f.wanted=1;d=manual_decide(f,1,-1);check(d.target==0&&d.minimum==0&&d.maximum==0&&d.result==ManualResult::down,"down from first, stopped, is reverse");
    f.minimum=1;d=manual_decide(f,1,-1);check(d.target==1&&d.result==ManualResult::boundary,"not where a script rules it out");f.minimum=0;
    f.reverse=-1;d=manual_decide(f,1,-1);check(d.target==1&&d.result==ManualResult::boundary,"a gearbox without reverse");f.reverse=0;
    f.stationary=false;
    f.gearless=true;check(!manual_decide(f,1,0).constrain,"gearless refused");f.gearless=false;
    f.ratios[2]=0;check(!manual_decide(f,1,0).constrain,"bad ratio refused");f.ratios[2]=1.56f;
    f.rpm=NAN;check(!manual_decide(f,1,0).constrain,"NaN refused");f.rpm=650;
    f.engaged=f.wanted=3;d=manual_decide(f,3,1);check(d.target==3&&d.result==ManualResult::boundary,"top gear bound");
    // The wheel-side speed only informs the record; it never refuses.
    f.engaged=f.wanted=2;f.drive_state=1;f.rpm=2500;f.shaft_valid=true;f.shaft_rpm=3100;
    d=manual_decide(f,2,-1);check(d.target==1&&d.result==ManualResult::down&&d.predicted_rpm>5480&&d.predicted_rpm<5490,"prediction from the wheels");
    f.shaft_rpm=NAN;d=manual_decide(f,2,-1);check(d.target==1&&d.predicted_rpm>4420&&d.predicted_rpm<4430,"prediction from the engine");
    f.engaged=f.wanted=1;d=manual_decide(f,1,-1);check(d.target==1&&d.minimum==1&&d.result==ManualResult::reverse,"no reverse while rolling");
    f.locked=true;d=manual_decide(f,1,1);check(d.target==1&&d.result==ManualResult::shifting,"no shift during the pause");
    f.locked=false;d=manual_decide(f,1,1);check(d.target==2&&d.result==ManualResult::up,"shift after the pause");
    // The H-pattern lever: reverse at index 0, first to third above it.
    ManualFrame h{4,0,3,1,1,1,0,1,650,5250,{-2.8f,2.76f,1.56f,1.f},false};
    Lever lever;
    check(lever_gear(lever,h,0,false)==-1&&lever.refusals==0,"neutral is not a refusal");
    check(lever_gear(lever,h,1,false)==-1&&lever.refusals==1,"no gear with the clutch in");
    check(lever_gear(lever,h,1,false)==-1&&lever.refusals==1,"one grind for one try");
    check(lever_gear(lever,h,1,true)==1,"goes in once the clutch is down");
    check(lever_gear(lever,h,1,false)==1,"stays in as the clutch comes up");
    check(lever_gear(lever,h,0,false)==-1,"out of gear needs no clutch");
    check(lever_gear(lever,h,3,true)==3,"first to third in one move");
    check(forward_gears(h)==3,"counts the car's gears");
    check(lever_gear(lever,h,4,true)==-1&&lever.in==0&&lever.missing,"a three speed has no fourth");
    check(lever_gear(lever,h,6,true)==-1&&lever.missing,"nor a sixth");
    check(lever_gear(lever,h,-1,true)==-1&&!lever.missing,"no reverse on the move, which it does have");
    // One gear, as an electric car; and eight, where the lever stops at six.
    ManualFrame one{2,0,1,1,1,1,0,1,650,5250,{-2.8f,1.f},false};
    Lever single;check(forward_gears(one)==1&&lever_gear(single,one,1,true)==1&&lever_gear(single,one,2,true)==-1&&single.missing,"one gear only");
    ManualFrame eight{9,0,8,1,1,1,0,1,650,5250,{-2.8f,4.f,3.f,2.4f,1.9f,1.5f,1.2f,1.f,0.8f},false};
    Lever long_box;check(forward_gears(eight)==8&&lever_gear(long_box,eight,6,true)==6,"sixth in an eight speed");
    h.stationary=true;check(lever_gear(lever,h,-1,true)==0,"reverse, stopped");h.stationary=false;
    lever={};h.maximum=2;check(lever_gear(lever,h,3,true)==-1,"not past a script's top gear");h.maximum=3;
    d=manual_select(h,-1,3);check(d.constrain&&d.target==3&&d.minimum==3&&d.maximum==3&&d.result==ManualResult::up,"jumps to the chosen gear");
    d=manual_select(h,3,1);check(d.target==1&&d.result==ManualResult::down,"and down two");
    d=manual_select(h,2,-1);check(d.constrain&&d.target==2&&d.result==ManualResult::held,"neutral keeps the gear it was in");
    h.wanted=2;d=manual_select(h,-1,2);check(!d.constrain&&d.result==ManualResult::shifting,"not taken over mid-shift");h.wanted=1;
    h.rpm=NAN;check(!manual_select(h,1,1).constrain,"NaN refused with the lever");
    // Stock gearbox throttle conditioning (FUN_145199c60 reverse <-> 1st ping-pong fix).
    ManualFrame rv{4,0,3,0,0,1,0,1,800,6000,{-2.124f,2.202f,1.35f,1.f},false};
    auto dr=manual_select(rv,0,0);
    check(manual_stock_throttle(0.f,rv,dr)<=-0.15f,"reverse with 0 throttle stays strictly negative");
    check(manual_stock_throttle(0.5f,rv,dr)<=-0.5f,"reverse with positive throttle flips negative");
    check(manual_stock_throttle(-0.6f,rv,dr)<=-0.6f,"reverse preserves stronger negative throttle");
    check(manual_stock_throttle(NAN,rv,dr)<=-0.15f,"reverse sanitizes NaN");
    auto df=manual_select(rv,0,1);
    check(manual_stock_throttle(0.f,rv,df)>=0.15f,"leaving reverse into first nudges positive");
    rv.engaged=rv.wanted=1;df=manual_select(rv,1,1);
    check(manual_stock_throttle(-0.4f,rv,df)==0.f,"braking in first cannot request reverse");
    check(manual_stock_throttle(0.35f,rv,df)==0.35f,"forward positive throttle passes through");
    // Crisp auto-mode redline upshift assist.
    AutoUpshift au{};
    ManualFrame af{5,0,4,2,2,1,0,1,7900,8000,{-2.8f,3.6f,2.2f,1.6f,1.2f},false};
    check(!auto_upshift_decide(au,af,0.9f,30.f,1000,98).nudge,"starts timer at 98% redline");
    check(!auto_upshift_decide(au,af,0.9f,30.f,1050,98).nudge,"waits 90ms anti-bounce");
    auto ad=auto_upshift_decide(au,af,0.9f,30.f,1100,98);
    check(ad.nudge&&ad.minimum==3&&ad.maximum==4,"nudges minimum up by 1 after 90ms at redline");
    af.wanted=3;
    check(!auto_upshift_decide(au,af,0.9f,30.f,1120,98).nudge,"releases immediately once stock accepts shift");
    af.engaged=af.wanted=3;
    check(!auto_upshift_decide(au,af,0.9f,30.f,1200,98).nudge,"respects 350ms post-shift cooldown");
    af.engaged=af.wanted=4;
    check(!auto_upshift_decide(au,af,0.9f,50.f,2000,98).nudge,"never nudges past top gear");
    af.engaged=af.wanted=2;
    check(!auto_upshift_decide(au,af,0.1f,30.f,2000,98).nudge,"never nudges off-throttle");
    check(!auto_upshift_decide(au,af,0.9f,0.5f,2000,98).nudge,"never nudges stationary burnout");
    check(!auto_upshift_decide(au,af,0.9f,30.f,2000,0).nudge,"threshold 0 disables auto upshift");
    std::cout<<"Manual transmission policy tests passed: forward shift, reverse, reference downshifts, clutch/shift, script bounds, gearless, invalid ratios, NaN, top gear, stock reverse throttle, and auto upshift.\n";
}



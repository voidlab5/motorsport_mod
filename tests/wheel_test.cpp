#include "wheel.hpp"
#include "wheel_force.hpp"
#include "wheel_haptics.hpp"
#include "trueforce.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>
using namespace motorsport::wheel;
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
bool near(float a,float b,float by=0.01f){return std::abs(a-b)<=by;}

void layouts() {
    const auto g923=profile_for(0x046d,0xc266);
    check(g923.steer==Axis::x&&g923.throttle.axis==Axis::y&&g923.brake.axis==Axis::rz&&g923.clutch.axis==Axis::slider0,"G923 axes, as the driver reports them");
    check(g923.trueforce&&g923.pedals_known&&g923.up==4&&g923.down==5&&g923.gears[0]==12&&g923.reverse==18,"G923 buttons");
    check(!profile_for(0x046d,0xc24f).trueforce,"a G29 has no TrueForce");
    const auto other=profile_for(0x044f,0xb66e);
    check(!other.pedals_known&&other.throttle.axis==Axis::none&&other.up==-1,"an unknown wheel only steers");

    auto p=other;
    const char* text="device=044f:b66e\n# T300\nthrottle = rz inverted\nbrake=y inverted\nup=2\ndown=1\ngears=13 14 15 16 17 18\nreverse=19\nturn=270\nffb=55\nnonsense=1\nrange=10\n";
    check(apply_config(text,p)==2,"two lines it cannot use");
    check(p.pedals_known&&p.throttle.axis==Axis::rz&&p.throttle.inverted&&p.brake.axis==Axis::y&&p.up==1&&p.down==0,"wheel.txt over the layout");
    check(p.gears[5]==17&&p.reverse==18&&p.turn==270&&p.ffb==55&&p.range==900,"buttons count from 1 in the file");
    uint16_t vid{},pid{};
    check(config_device(text,vid,pid)&&vid==0x044f&&pid==0xb66e,"the wheel wheel.txt names");
    check(!config_device("turn=270\n",vid,pid),"none named");
}
void pedals() {
    const auto p=profile_for(0x046d,0xc266);
    Decoder d;Raw raw;  // everything half way, as before the first report
    auto r=d.read(raw,p);
    check(near(r.steer,0.f,0.001f)&&r.throttle==0.f&&r.brake==0.f&&r.clutch==0.f,"no pedal before it has been seen released");
    raw.axis[size_t(Axis::y)]=65535;raw.axis[size_t(Axis::rz)]=65535;
    r=d.read(raw,p);check(r.throttle==0.f&&r.brake==0.f,"released is nothing");
    raw.axis[size_t(Axis::y)]=0;raw.axis[size_t(Axis::rz)]=32767;
    r=d.read(raw,p);check(r.throttle==1.f&&near(r.brake,0.5f)&&r.clutch==0.f,"floored and half, the unseen clutch still nothing");
    raw.axis[size_t(Axis::x)]=65535;raw.buttons[4]=true;raw.buttons[14]=true;
    r=d.read(raw,p);check(near(r.steer,1.f)&&r.up&&!r.down&&r.lever==3,"full right, right paddle, third");
    raw.buttons[14]=false;raw.buttons[18]=true;check(d.read(raw,p).lever==-1,"reverse");
}
void driving() {
    const auto p=profile_for(0x046d,0xc266);
    Pilot pilot;Reading r;
    auto c=pilot.step(r,p,false,true,0.f,1000);
    check(!c.driving,"an untouched wheel leaves the car alone");
    r.steer=0.3f;c=pilot.step(r,p,false,true,0.f,1016);
    // 900 of travel, 540 to full lock; the game steers positive to the left.
    check(c.driving&&near(c.steer,-0.5f),"moved: it steers");
    r.steer=0.9f;c=pilot.step(r,p,false,true,0.f,1032);check(near(c.steer,-1.f),"full lock before the stops");
    c=pilot.step(r,p,true,true,0.f,1048);check(!c.driving,"a driving key takes the car back");
    c=pilot.step(r,p,false,true,0.f,1064);check(!c.driving,"and keeps it while the wheel is still");
    r.throttle=0.6f;c=pilot.step(r,p,false,true,0.f,1080);check(c.driving&&near(c.throttle,0.6f),"a pedal takes it again");

    r.up=true;c=pilot.step(r,p,false,true,0.f,1100);check(c.up&&!c.h_pattern,"paddle up");
    c=pilot.step(r,p,false,true,0.f,1116);check(!c.up,"once a press");
    r.up=false;r.lever=1;c=pilot.step(r,p,false,true,0.f,1132);check(c.h_pattern&&c.lever==1,"the lever takes over");
    r.down=true;c=pilot.step(r,p,false,true,0.f,1148);check(c.h_pattern&&!c.down,"paddles wait while it is in gear");
    r.down=false;r.lever=0;pilot.step(r,p,false,true,0.f,1164);
    r.down=true;c=pilot.step(r,p,false,true,0.f,1180);check(!c.h_pattern&&c.down,"a paddle from neutral goes back to them");
}
void backing_up() {
    const auto p=profile_for(0x046d,0xc266);
    Pilot pilot;Reading r;r.brake=0.8f;
    auto c=pilot.step(r,p,false,false,0.f,1000);check(c.brake>0.f&&c.throttle==0.f,"braking first");
    c=pilot.step(r,p,false,false,0.f,1200);check(c.throttle==0.f,"not yet");
    c=pilot.step(r,p,false,false,0.f,1400);check(near(c.throttle,-0.8f)&&c.brake==0.f,"held at a stop: backwards");
    c=pilot.step(r,p,false,false,-3.f,1500);check(c.throttle<0.f,"stays backing");
    r.brake=0.f;r.throttle=1.f;c=pilot.step(r,p,false,false,-3.f,1600);check(c.throttle==0.f&&c.brake==1.f,"the accelerator stops it");
    c=pilot.step(r,p,false,false,0.f,1700);check(c.throttle==1.f&&c.brake==0.f,"then drives on");
    Pilot manual;r={};r.brake=1.f;
    manual.step(r,p,false,true,0.f,1000);c=manual.step(r,p,false,true,0.f,3000);check(c.throttle==0.f&&c.brake==1.f,"with manual the brake is the brake");
}
void forces() {
    CarMotion m;m.forward=20.f;
    check(near(road_force(m).align,0.f),"straight on: nothing to pull");
    m.road_angle=0.05f;check(road_force(m).align>0.2f,"turned left, the wheel pulls back right");
    m.road_angle=-0.05f;check(road_force(m).align<-0.2f,"and the other way");
    const float gripping=road_force(m).align;
    m.road_angle=-0.5f;check(std::abs(road_force(m).align)<std::abs(gripping)*1.2f,"light once the front lets go");
    // Sliding: the car goes off to the right of where it points.
    m.road_angle=0.f;m.right=6.f;check(road_force(m).align>0.3f,"the wheel countersteers into the slide");
    m.right=0.f;m.road_angle=0.1f;m.forward=0.f;
    const auto parked=road_force(m);check(near(parked.align,0.f)&&parked.friction>0.2f,"heavy, not pulling, when standing");
    m.grounded=false;m.forward=30.f;check(road_force(m).align==0.f,"nothing in the air");
    m.grounded=true;m.yaw=NAN;check(road_force(m).align==0.f,"NaN refused");

    RoadForce none;
    check(near(wheel_torque(none,0.5f,0.f,0.6f),0.f),"free inside its lock");
    check(wheel_torque(none,0.66f,0.f,0.6f)<-0.9f&&wheel_torque(none,-0.66f,0.f,0.6f)>0.9f,"a wall past full lock");
    RoadForce damped;damped.damping=0.2f;check(wheel_torque(damped,0.f,1.f,1.f)<0.f,"damping opposes movement");
}
void guarding() {
    ForceGuard g;
    float t=0.f;for(int i=0;i<100;++i)t=g.step(1.f,0.3f,0.f,1000+uint64_t(i)*2,1000+uint64_t(i)*2,0.002f);
    check(near(t,0.3f,0.001f),"never past its strength");
    check(g.step(-1.f,0.3f,0.f,1202,1202,0.002f)>0.25f,"changes at a limited rate");
    check(g.step(1.f,0.3f,0.f,2000,1000,0.002f)==0.f,"silent when the game stops feeding it");
    ForceGuard r;
    uint64_t now=1000;
    for(int i=0;i<200&&!r.cuts();++i,now+=2)r.step(1.f,0.5f,2.f,now,now,0.002f);
    check(r.cuts()==1,"a wheel running away is cut");
    check(r.step(1.f,0.5f,0.f,now+100,now+100,0.002f)==0.f,"and stays cut a while");
    check(r.step(1.f,0.5f,0.f,now+4000,now+4000,0.002f)>0.f,"then comes back");
}
void vibration() {
    Haptics h;Buzz b;std::vector<float> s(4000);
    h.render(b,1.f,s.data(),s.size());
    float top=0.f;for(float v:s)top=std::max(top,std::abs(v));
    check(top==0.f,"silent with the engine off and standing");
    b.engine_on=true;b.rpm=3000.f;b.redline=7000.f;b.throttle=1.f;
    h.render(b,0.5f,s.data(),s.size());
    top=0.f;for(float v:s)top=std::max(top,std::abs(v));
    check(top>0.1f&&top<=0.5f,"the engine, within its strength");
    int crossings=0;for(size_t i=1;i<s.size();++i)crossings+=(s[i-1]<0.f)!=(s[i]<0.f);
    check(crossings>300&&crossings<700,"about a V8's 200 firings a second");
    b.engine_on=false;++b.shifts;std::vector<float> knock(400);
    h.render(b,1.f,knock.data(),knock.size());
    top=0.f;for(float v:knock)top=std::max(top,std::abs(v));
    check(top>0.3f,"a knock as a gear goes in");
}
void stream() {
    using namespace tf;
    check(wire(0.f)==0x8000&&wire(1.f)==0xffff&&wire(-1.f)==0x0001&&wire(NAN)==0x8000&&wire(9.f)==0xffff,"offset binary");
    const auto list=opening(900.f);
    check(list.size()==68,"68 packets open a session");
    for(size_t i=0;i<list.size();++i)check(list[i][0]==1&&list[i][5]==uint8_t(i+1),"numbered in order");
    check(list[0][4]==0x05&&list[0][6]==0x00&&list[1][6]==0x30&&list[2][6]==0x01&&list[30][6]==0x1d&&list[31][6]==0x2b&&list[47][6]==0x3c,"the queries");
    check(list[48][4]==0x01&&list[48][7]==0x80&&list[48][9]==0x80,"rest");
    float range{};std::memcpy(&range,list[49].data()+6,4);check(list[49][4]==0x0e&&range==900.f,"the range");
    check(list[59][4]==0x09&&list[59][10]==0x80&&list[59][11]==0x3f&&list[59][14]==0xaf&&list[59][15]==0x43,"1.0 and 350.0");
    check(list[53][4]==0x06&&list[53][6]==1&&list[53][7]==1&&list[53][8]==0,"first setting");
    check(list[66][4]==0x04&&list[67][4]==0x03,"ends clear, then armed");

    Window w=quiet();const float fresh[4]{1.f,-1.f,0.f,0.5f};
    advance(w,fresh,4);
    check(w[8]==0x8000&&w[9]==0xffff&&w[10]==0x0001&&w[12]==wire(0.5f),"the window moves on, newest last");
    const auto p=tf::stream(7,0x1234,w,4);
    check(p[0]==1&&p[4]==1&&p[5]==7&&p[6]==0x34&&p[7]==0x12&&p[8]==0x34&&p[9]==0x12&&p[10]==4&&p[11]==0x0d,"header and force");
    check(p[60]==p[62]&&p[61]==p[63]&&p[60]==uint8_t(wire(0.5f)&0xff)&&p[61]==uint8_t(wire(0.5f)>>8),"each sample twice");
    const auto idle=tf::stream(8,0x8000,w,0);
    check(idle[10]==0&&idle[11]==0&&idle[12]==0&&idle[63]==0,"nothing fresh: force only");
    check(tf::stop(1)[4]==0x04&&tf::arm(2)[4]==0x03,"the closing pair");
}
int main(){
    layouts();pedals();driving();backing_up();forces();guarding();vibration();stream();
    std::cout<<"Wheel tests passed: layouts, wheel.txt, pedals, taking and giving back the car, H-pattern and paddles, reverse, force model, guard, vibration and TrueForce packets.\n";
}

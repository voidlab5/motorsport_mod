#include "wheel.hpp"
#include "wheel_leds.hpp"
#include "wheel_keys.hpp"
#include "wheel_force.hpp"
#include "wheel_haptics.hpp"
#include "trueforce.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>
using namespace motorsport::wheel;
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
bool near(float a,float b,float by=0.01f){return std::abs(a-b)<=by;}

void layouts() {
    const auto g923=profile_for(0x046d,0xc266);
    check(g923.steer==Axis::x&&g923.throttle.axis==Axis::y&&g923.brake.axis==Axis::rz&&g923.clutch.axis==Axis::slider0,"G923 axes, as the driver reports them");
    check(g923.trueforce&&g923.pedals_known&&g923.up==4&&g923.down==5&&g923.gears[0]==12&&g923.reverse==18,"G923 buttons");
    check(g923.accept==0&&g923.remove==1&&g923.back==2&&g923.extra==3&&g923.page_right==6&&g923.page_left==7&&g923.manual==8&&g923.menu==9&&g923.rs==10&&g923.ls==11&&g923.shop==-1&&g923.dial_enter==23&&g923.handbrake==1,"G923 PS controller buttons");
    check(!profile_for(0x046d,0xc24f).trueforce,"a G29 has no TrueForce");
    const auto other=profile_for(0x044f,0xb66e);
    check(!other.pedals_known&&other.throttle.axis==Axis::none&&other.up==-1,"an unknown wheel only steers");

    auto p=other;
    const char* text="device=044f:b66e\n# T300\nthrottle = rz inverted\nbrake=y inverted\nup=2\ndown=1\nshop=20\ngears=13 14 15 16 17 18\nreverse=19\nturn=270\nbike_turn=210\nsteer_deadzone=0.02\nsteer_linearity=1.25\nthrottle_gamma=2.4\nbrake_gamma=1.5\nclutch_gamma=1.1\nffb=55\nffb_model=classic\ndirect_steer=0\ncabin_anim=0\nwobble_damper=50\nroad_detail=80\nnonsense=1\nrange=10\n";
    check(apply_config(text,p)==2,"two lines it cannot use");
    check(p.pedals_known&&p.throttle.axis==Axis::rz&&p.throttle.inverted&&p.brake.axis==Axis::y&&p.up==1&&p.down==0&&p.shop==19,"wheel.txt over the layout");
    check(p.gears[5]==17&&p.reverse==18&&p.turn==270&&p.bike_turn==210&&p.ffb==55&&p.range==900,"buttons count from 1 in the file");
    check(p.ffb_model==FfbModel::classic&&!p.direct_steer&&!p.cabin_anim&&p.wobble_damper==50&&p.road_detail==80&&near(p.steer_deadzone,0.02f,0.001f)&&near(p.steer_linearity,1.25f,0.001f),"new wheel.txt FFB and steering options");
    check(near(p.throttle_gamma,2.4f,0.001f)&&near(p.brake_gamma,1.5f,0.001f)&&near(p.clutch_gamma,1.1f,0.001f),"pedal gamma options");
    uint16_t vid{},pid{};
    check(config_device(text,vid,pid)&&vid==0x044f&&pid==0xb66e,"the wheel wheel.txt names");
    check(!config_device("turn=270\n",vid,pid),"none named");
}
void pedals() {
    auto p=profile_for(0x046d,0xc266);
    Decoder d;Raw raw;  // everything half way, as before the first report
    auto r=d.read(raw,p);
    check(near(r.steer,0.f,0.001f)&&r.throttle==0.f&&r.throttle_raw==0.f&&r.brake==0.f&&r.clutch==0.f,"no pedal before it has been seen released");
    raw.axis[size_t(Axis::y)]=65535;raw.axis[size_t(Axis::rz)]=65535;
    r=d.read(raw,p);check(r.throttle==0.f&&r.brake==0.f,"released is nothing");
    raw.axis[size_t(Axis::y)]=32767;raw.axis[size_t(Axis::rz)]=32767;
    r=d.read(raw,p);
    // Default progressive curves: 50% foot on gas (~0.218) and brake (~0.379), raw gas stays ~0.5.
    check(near(r.throttle_raw,0.5f,0.02f)&&r.throttle>0.18f&&r.throttle<0.26f&&r.brake>0.34f&&r.brake<0.42f&&r.clutch==0.f,"progressive default pedal curves");
    raw.axis[size_t(Axis::y)]=0;
    r=d.read(raw,p);check(r.throttle==1.f&&r.throttle_raw==1.f,"floored gas still reaches 1.0");
    p.throttle_gamma=1.f;p.brake_gamma=1.f;
    r=d.read(raw,p);check(r.throttle==1.f&&near(r.brake,0.5f)&&r.clutch==0.f,"linear gamma option restores 1:1 half brake");
    raw.axis[size_t(Axis::x)]=65535;raw.buttons[4]=true;raw.buttons[14]=true;
    r=d.read(raw,p);check(near(r.steer,1.f)&&r.up&&!r.down&&r.lever==3,"full right, right paddle, third");
    raw.buttons[14]=false;raw.buttons[18]=true;check(d.read(raw,p).lever==-1,"reverse");
}
void driving() {
    auto p=profile_for(0x046d,0xc266);
    check(p.range==900&&p.turn==900,"default full 900-degree 1:1 rotation");
    Pilot pilot;Reading r;
    auto c=pilot.step(r,p,false,true,0.f,1000);
    check(!c.driving,"an untouched wheel leaves the car alone");
    r.steer=0.5f;c=pilot.step(r,p,false,true,0.f,1016);
    // Default 900 of travel, 900 to full lock (1:1 full rotation); deadzone 0.01.
    check(c.driving&&near(c.steer,-0.495f,0.015f),"full 900-degree rotation steers 1:1");
    p.turn=540;p.steer_deadzone=0.f;
    r.steer=0.3f;c=pilot.step(r,p,false,true,0.f,1024);
    check(c.driving&&near(c.steer,-0.5f),"custom 540 turn scales 900/540");
    r.steer=0.9f;c=pilot.step(r,p,false,true,0.f,1032);check(near(c.steer,-1.f),"full lock before the stops");
    check(shape_steer(0.005f,0.01f,1.f)==0.f&&shape_steer(0.5f,0.f,2.f)<0.3f,"deadzone and linearity shaping");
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
void surfaces_and_tyre_ffb() {
    // 1. Surface taxonomy on observed GTA VI 1.0.2.1 material names.
    check(classify_surface("")==Surface::unknown,"empty material stays unknown");
    check(classify_surface("road_tarmac_new")==Surface::asphalt,"tarmac new");
    check(classify_surface("road_tarmac_old")==Surface::asphalt,"tarmac old");
    check(classify_surface("terrain_concrete_mini_golf")==Surface::asphalt,"concrete terrain is asphalt");
    check(classify_surface("veh_metal_painted")==Surface::asphalt,"non-drivable prefix");
    check(classify_surface("road_rumble_strip")==Surface::kerb,"rumble strip is kerb");
    check(classify_surface("road_gravel")==Surface::gravel,"road gravel keeps gravel group despite tarmac mu");
    check(classify_surface("terrain_mixed_gravel_grass")==Surface::gravel,"mixed gravel grass");
    check(classify_surface("terrain_dirt_compact")==Surface::dirt,"compact dirt");
    check(classify_surface("terrain_grass_short")==Surface::grass,"short grass");
    check(classify_surface("terrain_sand_loose")==Surface::sand,"loose sand");
    check(classify_surface("terrain_snow_compact")==Surface::snow_ice,"snow");
    check(classify_surface("terrain_ice")==Surface::snow_ice,"ice");
    check(combine_surface(Surface::asphalt,Surface::kerb)==Surface::kerb,"kerb wins over asphalt");
    check(combine_surface(Surface::grass,Surface::gravel)==Surface::gravel,"gravel wins over grass");
    check(surface_texture(Surface::asphalt,20.f).amp==0.f,"asphalt has no procedural texture");
    check(surface_texture(Surface::kerb,20.f).amp>surface_texture(Surface::grass,20.f).amp,"kerb stronger than grass");

    // 2. Compression velocity tracker.
    CompressionTracker ct;
    check(near(ct.update(0.16f,0.008f,1000),0.f,0.001f),"first compression sample primes at 0");
    const float v1=ct.update(0.20f,0.010f,1010);
    check(v1>1.f,"upward compression produces positive velocity");
    check(near(ct.update(0.16f,0.010f,1300),0.f,0.001f),"long gap resets tracker");
    check(near(ct.update(std::numeric_limits<float>::quiet_NaN(),0.010f,1310),0.f,0.001f),"NaN resets tracker");

    // 3. Front axle aggregation.
    std::array<TyreWheelInput,4> w{};
    for(int i=0;i<4;++i){
        w[size_t(i)].valid=true;w[size_t(i)].contact=true;
        w[size_t(i)].steered=(i<2);w[size_t(i)].front=(i<2);
        w[size_t(i)].x=(i%2==0)?-0.74f:0.74f;
        w[size_t(i)].peak_lat=0.118f;w[size_t(i)].load=3000.f;
        w[size_t(i)].road_mu=1.78f;w[size_t(i)].active_mu=1.78f;w[size_t(i)].grip_scale=1.f;
        w[size_t(i)].surface=Surface::asphalt;
    }
    w[0].slip_lat=0.10f;w[0].force_lat=3200.f;w[0].comp_vel=0.f;
    w[1].slip_lat=0.12f;w[1].force_lat=3600.f;w[1].comp_vel=1.5f;w[1].surface=Surface::kerb;
    const auto axle=aggregate_front_axle(w.data(),4,2800.f);
    check(axle.valid&&axle.any_contact&&axle.surface==Surface::kerb,"front axle valid and kerb surface picked");
    check(near(axle.force_lat,3400.f,1.f)&&near(axle.slip_lat,0.11f,0.005f)&&near(axle.comp_speed_diff,1.5f,0.01f),"aggregated force, slip, and kerb diff");

    // 4. Native tyre SAT sign, understeer lightening, and countersteering.
    const float peak=0.118f;
    const float at_peak=ikt_slip_curve(peak,peak);
    const float past=ikt_slip_curve(peak*2.1f,peak);
    const float deep=ikt_slip_curve(peak*2.4f,peak);
    check(at_peak>0.95f&&past<at_peak*0.65f&&deep<at_peak*0.25f,"ikt slip curve lightens smoothly past peak");

    TyreFfbEngine eng;
    FfbSettings cfg{};
    cfg.road_detail=0.f;cfg.wobble_damper=0.f;
    FfbFrame frame{};
    frame.motion.forward=25.f;frame.motion.grounded=true;
    frame.speed_mps=25.f;frame.physics_fresh=true;
    frame.axle=axle;frame.axle.comp_speed_diff=0.f;frame.axle.surface=Surface::asphalt;
    frame.axle.slip_lat=peak;frame.axle.force_lat=3500.f; // right steer -> positive slip/force -> LEFT (-) restoring torque
    FfbBreakdown right_turn{};
    for(int i=0;i<600;++i)right_turn=eng.step(frame,cfg,0.35f,0.f,0.002f);
    check(right_turn.used_tyre_model&&right_turn.total<-0.25f,"right steer restores left");

    // Left steer: negative slip/force -> RIGHT (+) restoring torque.
    eng.reset();
    frame.axle.slip_lat=-peak;frame.axle.force_lat=-3500.f;
    FfbBreakdown left_turn{};
    for(int i=0;i<600;++i)left_turn=eng.step(frame,cfg,-0.35f,0.f,0.002f);
    check(left_turn.used_tyre_model&&left_turn.total>0.25f,"left steer restores right");

    // Understeer past peak slip lightens torque.
    eng.reset();
    frame.axle.slip_lat=peak*2.2f;frame.axle.force_lat=3500.f;
    FfbBreakdown sliding{};
    for(int i=0;i<600;++i)sliding=eng.step(frame,cfg,0.35f,0.f,0.002f);
    check(std::abs(sliding.align)<std::abs(right_turn.align)*0.45f,"understeer past peak lightens SAT");

    // Oversteer slide right at neutral steering -> countersteers RIGHT (+).
    eng.reset();
    frame.axle.slip_lat=-peak*0.8f;frame.axle.force_lat=-2800.f;
    FfbBreakdown counter{};
    for(int i=0;i<600;++i)counter=eng.step(frame,cfg,0.f,0.f,0.002f);
    check(counter.used_tyre_model&&counter.total>0.25f,"oversteer slide countersteers right");

    // 5. Classic fallback when physics stale or classic mode selected.
    eng.reset();
    FfbFrame stale=frame;stale.physics_fresh=false;stale.motion.road_angle=-0.08f;
    const auto fb=eng.step(stale,cfg,0.2f,0.f,0.002f);
    check(!fb.used_tyre_model,"stale physics falls back to classic model");
    cfg.model=FfbModel::classic;
    const auto cl=eng.step(frame,cfg,0.2f,0.f,0.002f);
    check(!cl.used_tyre_model,"classic mode selectable");
    cfg.model=FfbModel::tyre;

    // 6. Soft-lock endstop spring + directional extra damper.
    const auto [f_in,d_in]=soft_lock_wall(0.5f,1.f,900.f,540.f);
    check(f_in==0.f&&d_in==0.f,"free inside soft lock");
    const auto [f_out,d_out]=soft_lock_wall(0.8f,1.f,900.f,540.f);
    const auto [f_back,d_back]=soft_lock_wall(0.8f,-1.f,900.f,540.f);
    check(f_out<-0.5f&&d_out>0.2f,"soft lock opposes right over-travel and damps turning deeper");
    check(f_back<-0.5f&&d_back==0.f,"turning back out of soft lock has zero extra damper");

    // 7. Highway wobble damper and engine-off heavy steering.
    eng.reset();cfg.wobble_damper=0.8f;
    FfbFrame slow=frame;slow.speed_mps=5.f;slow.motion.forward=5.f;slow.axle.slip_lat=0.f;slow.axle.force_lat=0.f;
    FfbFrame fast=slow;fast.speed_mps=35.f;fast.motion.forward=35.f;
    const auto d_slow=eng.step(slow,cfg,0.f,1.f,0.002f);
    eng.reset();
    const auto d_fast=eng.step(fast,cfg,0.f,1.f,0.002f);
    check(d_fast.damping<d_slow.damping,"highway wobble damper increases opposition at speed");

    eng.reset();cfg.wobble_damper=0.f;
    FfbFrame eng_on=slow;eng_on.engine_on=true;eng_on.stalled=false;
    FfbFrame eng_off=slow;eng_off.engine_on=false;
    const auto on_d=eng.step(eng_on,cfg,0.f,1.f,0.002f);
    eng.reset();
    const auto off_d=eng.step(eng_off,cfg,0.f,1.f,0.002f);
    check(std::abs(off_d.damping)>std::abs(on_d.damping)*1.8f,"engine-off doubles steering weight");

    // 8. Kerb compression velocity kick & TrueForce surface detail.
    eng.reset();cfg.road_detail=1.f;
    FfbFrame kerb=frame;kerb.axle.slip_lat=0.f;kerb.axle.force_lat=0.f;kerb.axle.comp_speed_diff=1.5f;
    FfbBreakdown kick{};
    for(int i=0;i<50;++i)kick=eng.step(kerb,cfg,0.f,0.f,0.002f);
    check(kick.detail<-0.15f,"right front kerb compression kicks detail left");

    Haptics h_asph,h_kerb;Buzz b{};b.grounded=true;b.speed=20.f;b.surface=Surface::asphalt;
    std::vector<float> s_asph(1000),s_kerb(1000);
    h_asph.render(b,1.f,s_asph.data(),s_asph.size());
    b.surface=Surface::kerb;b.comp_kick=1.5f;
    h_kerb.render(b,1.f,s_kerb.data(),s_kerb.size());
    float peak_a=0.f,peak_k=0.f;
    for(float v:s_asph)peak_a=std::max(peak_a,std::abs(v));
    for(float v:s_kerb)peak_k=std::max(peak_k,std::abs(v));
    check(peak_k>peak_a*1.5f,"TrueForce kerb detail exceeds smooth asphalt");
}
void controller_buttons() {
    const auto p=profile_for(0x046d,0xc266);
    Decoder d;Raw raw;
    raw.pov=0;check(d.read(raw,p).dpad_up&&!d.read(raw,p).dpad_down,"POV 0 is D-pad up");
    raw.pov=9000;check(d.read(raw,p).dpad_right,"POV 9000 is D-pad right");
    raw.pov=18000;check(d.read(raw,p).dpad_down,"POV 18000 is D-pad down");
    raw.pov=27000;check(d.read(raw,p).dpad_left,"POV 27000 is D-pad left");
    raw.pov=-1;check(!d.read(raw,p).dpad_up&&!d.read(raw,p).dpad_right,"POV -1 centered");

    UiController ui;
    Reading r{};
    check(!ui.step(r,true,false).open_menu,"idle does not open menu");
    // Outside F4 shop, Options belongs to regular GTA pause menu, NOT F4 shop.
    r.menu=true;check(!ui.step(r,true,false).open_menu,"Options leaves F4 closed for GTA pause menu");
    r.menu=false;ui.step(r,true,false);
    // Optional wheel.txt shop= button opens F4 shop; Red Dial Enter only selects inside F4.
    r.shop=true;check(ui.step(r,true,false).open_menu,"configured shop button opens F4 shop");
    check(!ui.step(r,true,true).open_menu,"held shop button does not re-trigger");
    r.shop=false;ui.step(r,true,true);
    r.menu=true;check(ui.step(r,true,true).open_menu,"Options closes F4 shop when open");
    r.menu=false;ui.step(r,true,false);
    r.dial_enter=true;check(!ui.step(r,true,false).open_menu,"Red Dial Enter does not randomly open F4 shop");
    r.dial_enter=false;ui.step(r,true,true);
    r.dial_enter=true;check(ui.step(r,true,true).shop_action==6,"Red Dial Enter selects inside F4 shop");
    r.dial_enter=false;ui.step(r,true,false);

    // R3 + Share chord opens shop (controller RS + View).
    r.rs=true;r.manual=true;check(ui.step(r,true,false).open_menu,"R3+Share opens F4 shop");
    r.rs=false;r.manual=false;ui.step(r,true,true);

    // Shop actions while menu open.
    r={};r.dpad_down=true;check(ui.step(r,true,true).shop_action==3,"D-pad down in shop");
    r={};r.accept=true;check(ui.step(r,true,true).shop_action==6,"Cross selects in shop");
    r={};r.back=true;check(ui.step(r,true,true).shop_action==1,"Circle backs out in shop");
    r={};r.up=true;check(ui.step(r,true,true).shop_action==10,"Right paddle switches tab right");
    r={};r.down=true;check(ui.step(r,true,true).shop_action==9,"Left paddle switches tab left");
    r={};r.rs=true;check(ui.step(r,true,true).shop_action==13,"R3 cycles shop camera");

    // Driving layer: R3 + D-pad matches controller (up=manual, right=camera, left=dashboard, down=units).
    r={};ui.step(r,true,false);
    r.rs=true;ui.step(r,true,false);
    r.dpad_up=true;check(ui.step(r,true,false).toggle_manual,"R3+D-pad Up toggles manual");
    r.dpad_up=false;r.dpad_right=true;check(ui.step(r,true,false).camera,"R3+D-pad Right cycles camera");
    r.dpad_right=false;r.dpad_left=true;check(ui.step(r,true,false).dashboard,"R3+D-pad Left cycles dashboard");
    r.dpad_left=false;r.dpad_down=true;check(ui.step(r,true,false).units,"R3+D-pad Down toggles units");

    // Regular game key bridge planner (Larp keyboard-to-pad mapping).
    r={};r.menu=true;r.accept=true;r.back=true;r.remove=true;r.extra=true;r.dpad_up=true;r.manual=true;r.ls=true;
    auto k=plan_game_keys(r,p,true);
    check(k.test(vk_escape)&&k.test(vk_return)&&k.test(vk_back)&&k.test(vk_space)&&k.test('F')&&k.test(vk_up)&&k.test('V')&&k.test(vk_control),"regular game buttons mapped to Larp keys");
    r={};r.up=true;r.down=true;r.rs=true;r.dpad_right=true;r.manual=true;
    k=plan_game_keys(r,p,true);
    check(!k.test('Q')&&!k.test(vk_tab)&&!k.test('C')&&!k.test(vk_right)&&!k.test('V'),"paddles and R3 layer suppressed from game keys while driving");
    k=plan_game_keys(r,p,false);
    check(k.test('Q')&&k.test(vk_tab)&&k.test('C')&&k.test(vk_right),"paddles, R3 and D-pad navigate pause menu / on foot");
    check(vk_control==0xA2,"uses VK_LCONTROL so Larp host::keys() accepts it");

    // Pad mode direct GTA action planner (works even when Larp disables KB+M mapping).
    r={};r.menu=true;r.accept=true;r.back=true;r.dpad_down=true;r.up=true;r.down=true;
    auto pa=plan_pad_actions(r,p,false,true);
    check(pa.contains(motorsport::shopui::action_hash("INPUT_FRONTEND_PAUSE"))&&
          pa.contains(motorsport::shopui::action_hash("INPUT_FRONTEND_ACCEPT"))&&
          pa.contains(motorsport::shopui::action_hash("INPUT_FRONTEND_CANCEL"))&&
          pa.contains(motorsport::shopui::action_hash("INPUT_FRONTEND_DOWN"))&&
          pa.contains(motorsport::shopui::action_hash("INPUT_FRONTEND_LB"))&&
          pa.contains(motorsport::shopui::action_hash("INPUT_FRONTEND_RB")),"pad-mode pause navigation emits frontend actions");
    pa=plan_pad_actions(r,p,true,false);
    check(!pa.contains(motorsport::shopui::action_hash("INPUT_FRONTEND_LB"))&&
          !pa.contains(motorsport::shopui::action_hash("INPUT_FRONTEND_RB")),"pad-mode suppresses paddle tab actions while driving");

    // Logitech G923 PS / G29 / G27 RPM shift-light LEDs & config.
    check(supports_logitech_leds(0x046d,0xc266)&&supports_logitech_leds(0x046d,0xc24f)&&!supports_logitech_leds(0x046d,0xc262),"G923 PS & G29 support classic LEDs");
    check(rpm_led_mask(7000.f,8000.f,false,0)==0,"engine off turns LEDs off");
    check(rpm_led_mask(4000.f,8000.f,true,0)==0x00,"below 62% LEDs off");
    check(rpm_led_mask(5200.f,8000.f,true,0)==0x01,"65% lights pair 1");
    check(rpm_led_mask(6000.f,8000.f,true,0)==0x03,"75% lights pairs 1-2");
    check(rpm_led_mask(6600.f,8000.f,true,0)==0x07,"82.5% lights pairs 1-3");
    check(rpm_led_mask(7100.f,8000.f,true,0)==0x0f,"88.75% lights pairs 1-4");
    check(rpm_led_mask(7500.f,8000.f,true,0)==0x1f,"93.75% lights all 5 pairs");
    check(rpm_led_mask(7800.f,8000.f,true,75)==0x1f&&rpm_led_mask(7800.f,8000.f,true,150)==0x00,"97.5% flashes shift light");
    uint8_t led_pkt[17]{};
    check(build_logitech_led_report(led_pkt,17,0x1f)==17&&led_pkt[0]==0&&led_pkt[1]==0xf8&&led_pkt[2]==0x12&&led_pkt[3]==0x1f,"builds 17-byte G923 LED HID report");
    auto cfg_p=p;
    check(apply_config("auto_upshift_pct=95\nshift_leds=0\n",cfg_p)==0&&cfg_p.auto_upshift_pct==95&&!cfg_p.shift_leds,"auto_upshift_pct & shift_leds parse cleanly");
    check(apply_config("auto_upshift_pct=0\n",cfg_p)==0&&cfg_p.auto_upshift_pct==0,"auto_upshift_pct=0 disables assist");
}
#include "wheel_snapshot_test.hpp"
int main(){
    wheel_samples();
    surfaces_and_tyre_ffb();
    controller_buttons();
    layouts();pedals();driving();backing_up();forces();guarding();vibration();stream();
    std::cout<<"Wheel tests passed: layouts, wheel.txt, pedals, taking and giving back the car, H-pattern and paddles, reverse, force model, tyre FFB, surfaces, soft lock, guard, vibration and TrueForce packets.\n";
}

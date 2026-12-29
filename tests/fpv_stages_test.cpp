#include "wheel_force.hpp"
#include "wheel_lut.hpp"
#include "wheel.hpp"
#include "wheel_telemetry_udp.hpp"
#include "perf_timer.hpp"
#include "drive_camera.hpp"
#include "engine_rev.hpp"
#include "shop_watch.hpp"
#include "aids.hpp"
#include "centre.hpp"
#include "drivetrain_events.hpp"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>

namespace {
void check(bool v,const char* msg){if(!v){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
bool near(float a,float b,float eps=0.02f){return std::abs(a-b)<=eps;}

float read_f32(const std::array<uint8_t,motorsport::telemetry_udp::cm_packet_bytes>& pkt,size_t idx){
    float v{};std::memcpy(&v,pkt.data()+idx*4,4);return v;
}

void test_stage5_corners() {
    using namespace motorsport::wheel;
    std::array<TyreWheelInput,4> raw{};
    // Scrambled native order: RR, FL, RL, FR.
    raw[0].valid=true;raw[0].front=false;raw[0].x=0.8f;raw[0].temp=80.f;raw[0].surface=Surface::asphalt;
    raw[1].valid=true;raw[1].front=true;raw[1].x=-0.8f;raw[1].temp=110.f;raw[1].surface=Surface::kerb;
    raw[2].valid=true;raw[2].front=false;raw[2].x=-0.8f;raw[2].temp=75.f;raw[2].surface=Surface::gravel;
    raw[3].valid=true;raw[3].front=true;raw[3].x=0.8f;raw[3].temp=120.f;raw[3].surface=Surface::asphalt;
    std::array<TyreWheelInput,4> out{};
    check(map_wheel_corners(raw.data(),4,out)==4,"maps 4 wheels");
    check(near(out[0].temp,110.f)&&out[0].surface==Surface::kerb,"FL corner");
    check(near(out[1].temp,120.f),"FR corner");
    check(near(out[2].temp,75.f)&&out[2].surface==Surface::gravel,"RL corner");
    check(near(out[3].temp,80.f),"RR corner");
}

void test_stage6_perf_timer() {
    using namespace motorsport::perf;
    Timer t;
    // Standing start at constant 8 m/s^2 acceleration (reaches 100 km/h = 27.78 m/s in ~3.47s,
    // 402.336 m in ~10.03s).
    bool got_sprint=false,got_quarter=false,got_brake=false;
    float sprint_s=0.f,quarter_s=0.f,brake_d=0.f;
    t.step(0x1234,0.f,0.f,0.f,true,0.05f);
    t.step(0x1234,0.f,0.f,0.f,true,0.05f);
    float v=0.f;
    for(int i=0;i<260;++i){
        v+=8.f*0.05f;
        if(const auto r=t.step(0x1234,v,1.f,0.f,true,0.05f)){
            if(r->kind==EventKind::sprint){got_sprint=true;sprint_s=r->time_s;}
            if(r->kind==EventKind::quarter_mile){got_quarter=true;quarter_s=r->time_s;}
        }
    }
    check(got_sprint&&sprint_s>3.2f&&sprint_s<3.6f,"0-100 km/h time interpolated accurately");
    check(got_quarter&&quarter_s>9.5f&&quarter_s<10.5f,"1/4 mile time interpolated accurately");
    check(t.snapshot().best.sprint_s>3.2f,"best sprint stored per model");

    // Braking from 32 m/s at -10 m/s^2 (from 27.78 m/s to 0.25 m/s -> ~38.6 m, ~2.75 s).
    v=32.f;
    t.step(0x1234,v,0.f,0.f,true,0.05f);
    for(int i=0;i<100;++i){
        v=std::max(0.f,v-10.f*0.05f);
        if(const auto r=t.step(0x1234,v,0.f,1.f,true,0.05f)){
            if(r->kind==EventKind::braking){got_brake=true;brake_d=r->distance_m;}
        }
    }
    check(got_brake&&brake_d>35.f&&brake_d<42.f,"100-0 km/h braking distance measured accurately");
    const auto row=Timer::csv_row(12345,{EventKind::braking,0x1234,true,2.75f,38.5f,27.78f});
    check(row.find("braking,metric")!=std::string::npos,"CSV row formatted");
}

void test_stage7_lut_and_aux() {
    using namespace motorsport::wheel;
    FfbLut lut;
    check(lut.parse("0|0\n0.25|0.5\n0.5|0.75\n1.0|1.0\n"),"valid LUT parses");
    check(lut.active()&&lut.size()==4,"LUT active with 4 points");
    check(near(lut.apply_signed(0.125f),0.25f,0.001f),"positive interpolation");
    check(near(lut.apply_signed(-0.25f),-0.5f,0.001f),"negative preserves sign");
    check(!lut.parse("0|0.2\n1|1\n"),"rejects nonzero start");
    check(!lut.parse("0|0\n1|0.8\n"),"rejects low end");

    Profile p=profile_for(0x046d,0xc266);
    const char* cfg="throttle_deadzone=0.1\nthrottle_max=0.9\nlut=g923.lut\naux_device=1234:5678\naux_handbrake=y inverted\naux_gears=1 2 3 4 5 6\naux_reverse=7\ntelemetry_udp_port=20777\ntwo_step_rpm=4200\n";
    check(apply_config(cfg,p)==0,"Stage 7/9/12 wheel.txt keys parse with 0 bad lines");
    check(near(p.throttle.deadzone,0.1f,0.001f)&&near(p.throttle.saturation,0.9f,0.001f),"pedal deadzone/saturation");
    check(p.lut_file=="g923.lut"&&p.aux_vid==0x1234&&p.aux_pid==0x5678&&p.aux_reverse==6,"LUT and aux device parsed");
    check(p.telemetry_udp_port==20777&&p.two_step_rpm==4200,"UDP port and two-step RPM parsed");

    // Secondary USB shifter + analog handbrake decoding.
    Decoder d;Raw main{},aux{};
    main.axis[size_t(Axis::y)]=65535;aux.axis[size_t(Axis::y)]=65535;
    (void)d.read(main,p,&aux); // arm pedals
    aux.axis[size_t(Axis::y)]=0;aux.buttons[6]=true; // aux handbrake pulled + aux reverse
    const auto r=d.read(main,p,&aux);
    check(r.lever==-1&&near(r.handbrake_axis,1.f,0.01f),"aux device supplies lever and analog handbrake");
}

void test_stage8_seats() {
    using namespace motorsport::drive;
    SeatAdjust a{0.5f,-0.1f,0.05f,0.02f,85.f,1.5f};
    const auto c=clamp_seat(a);
    check(near(c.right,0.35f,0.001f)&&near(c.fov,85.f,0.001f),"seat offsets clamped safely");
    Seat base{0.f,0.f,0.f,0.05f,68.f,false,0.f};
    const auto adj=apply_seat_adjust(base,c,true);
    check(near(adj.right,0.35f,0.001f)&&near(adj.fov,85.f,0.001f)&&near(adj.yaw,3.14159f,0.01f),"seat adjust + look-back pi rad (180 deg)");
    const auto sw=sway_with_steer(Mode::cockpit,{0.f,20.f,0.f},1.f,1.f);
    check(sw.yaw<-0.05f&&sw.yaw>=-0.22f,"steering right glances right smoothly");
    SeatBook book{{0xabc123ULL,c}};
    const auto back=read_seat_book(write_seat_book(book));
    check(back.size()==1&&near(back.at(0xabc123ULL).fov,85.f,0.01f)&&near(back.at(0xabc123ULL).look_ahead,1.5f,0.01f),"seat book round-trips");
}

void test_stage9_two_step() {
    using namespace motorsport;
    const float idle=800.f*rpm_to_rad;
    const float limit=7000.f*rpm_to_rad;
    check(near(effective_rev_cap(idle,limit,4000.f,false),rev_cap(limit),0.001f),"disarmed uses redline");
    check(near(effective_rev_cap(idle,limit,0.f,true),rev_cap(limit),0.001f),"zero target uses redline");
    check(near(effective_rev_cap(idle,limit,4000.f,true),4000.f*rpm_to_rad,0.01f),"armed caps at target launch RPM");
    check(effective_rev_cap(idle,limit,500.f,true)>=idle*1.34f,"never caps below 1.35x idle");
    check(effective_rev_cap(idle,limit,9000.f,true)<=limit*0.93f,"never caps above 0.92x limit");
}

void test_stage12_udp_packet() {
    using namespace motorsport::telemetry_udp;
    Snapshot s{};
    s.time_sec=12.5f;s.speed_mps=30.f;
    s.susp_pos={0.1f,0.2f,0.3f,0.4f}; // FL, FR, RL, RR
    s.brake_temp={100.f,110.f,90.f,95.f};
    s.tyre_temp={150.f,160.f,140.f,145.f};
    s.throttle=0.8f;s.steer=-0.25f;s.brake=0.1f;s.clutch=0.2f;
    s.gear=-1;s.rpm=4500.f;s.max_rpm=7200.f;s.max_gears=6;
    s.abs_active=true;s.fuel_litres=32.5f;s.tank_litres=58.f;
    const auto pkt=encode_codemasters(s);
    check(near(read_f32(pkt,cm_time),12.5f,0.001f),"time");
    check(near(read_f32(pkt,cm_speed),30.f,0.001f),"speed");
    // Codemasters corner order: RL, RR, FL, FR -> 0.3, 0.4, 0.1, 0.2.
    check(near(read_f32(pkt,cm_susp_pos+0),0.3f,0.001f)&&near(read_f32(pkt,cm_susp_pos+1),0.4f,0.001f)&&
          near(read_f32(pkt,cm_susp_pos+2),0.1f,0.001f)&&near(read_f32(pkt,cm_susp_pos+3),0.2f,0.001f),"corner remap RL,RR,FL,FR");
    // Separate brake temp channel (not overwritten by tyre_temp).
    check(near(read_f32(pkt,cm_brake_temp+0),90.f,0.001f)&&near(read_f32(pkt,cm_brake_temp+2),100.f,0.001f),"separate brake temp channel");
    check(near(read_f32(pkt,cm_gear),10.f,0.001f),"reverse encodes as 10.0");
    check(near(read_f32(pkt,cm_fuel),32.5f,0.001f)&&near(read_f32(pkt,cm_fuel_cap),58.f,0.001f),"real tank capacity");
}

void test_stage9_remainder() {
    using namespace motorsport;
    // Brake-based TCS.
    check(brake_tcs_force(0,1.0f,15.f)==0.f,"brake TCS off returns 0");
    check(brake_tcs_force(5,0.1f,15.f)==0.f,"below allowed slip returns 0");
    const float bt=brake_tcs_force(8,0.8f,15.f);
    check(bt>0.05f&&bt<=asm_max_force,"excess wheelspin triggers bounded brake TCS");

    // Compression / engine braking.
    const float idle=800.f*rpm_to_rad,red=7000.f*rpm_to_rad;
    check(compression_brake_force(5000.f*rpm_to_rad,idle,red,20.f,0.f,false,0)==0.f,"engine brake off returns 0");
    check(compression_brake_force(5000.f*rpm_to_rad,idle,red,20.f,0.5f,false,80)==0.f,"on-throttle disables engine braking");
    check(compression_brake_force(5000.f*rpm_to_rad,idle,red,20.f,0.f,true,80)==0.f,"open clutch disables engine braking");
    const float eb_lo=compression_brake_force(2000.f*rpm_to_rad,idle,red,20.f,0.f,false,80);
    const float eb_hi=compression_brake_force(6000.f*rpm_to_rad,idle,red,20.f,0.f,false,80);
    check(eb_lo>0.f&&eb_hi>eb_lo&&eb_hi<=engine_brake_max_force,"engine braking scales with RPM and stays capped");

    // Active AWD centre split.
    check(active_awd_front(30,0.1f,0.4f,0.8f,15.f,0)==30,"active AWD off preserves base split");
    const int front_shifted=active_awd_front(30,0.05f,0.45f,0.8f,15.f,100);
    const int rear_shifted=active_awd_front(30,0.45f,0.05f,0.8f,15.f,100);
    check(front_shifted>35&&front_shifted<=centre_max,"rear wheelspin shifts torque forward");
    check(rear_shifted<30&&rear_shifted>=centre_min,"front wheelspin shifts torque rearward");
}

void test_stage11_exhaust_and_overrev() {
    using namespace motorsport::drivetrain;
    ExhaustPopController ctrl;
    // EV excluded: never pops.
    ExhaustInput ev{1000,false,true,5000.f,7000.f,0.8f,20.f,2,false,3};
    check(!ctrl.step(ev).has_value(),"EV never emits exhaust pops");
    ev.now_ms=1100;ev.throttle=0.f;
    check(!ctrl.step(ev).has_value(),"EV lift never pops");

    // ICE throttle lift triggers overrun burst.
    ctrl.reset();
    ExhaustInput ice{1000,true,true,5500.f,7000.f,0.7f,20.f,3,false,2};
    check(!ctrl.step(ice).has_value(),"on-throttle steady does not pop");
    ice.now_ms=1050;ice.throttle=0.f;
    (void)ctrl.step(ice); // schedules burst at +65ms
    ice.now_ms=1120;
    const auto pop=ctrl.step(ice);
    check(pop.has_value()&&pop->intensity>0.2f,"ICE high-RPM lift emits exhaust pop");

    // Two-step launch bounce pop.
    ctrl.reset();
    ExhaustInput two{2000,true,true,4200.f,7000.f,0.9f,0.f,1,true,2};
    const auto p2=ctrl.step(two);
    check(p2.has_value()&&p2->hash==exhaust_pop_hash,"two-step emits launch pop");

    // Over-rev wear: EV excluded, safe at/below redline, gentle wear above 1.02x redline.
    check(overrev_health_loss(7000.f,7000.f,true,true,0.1f,100)==0.f,"at redline no wear");
    check(overrev_health_loss(8000.f,7000.f,false,true,0.1f,100)==0.f,"EV takes no over-rev wear");
    const float w=overrev_health_loss(7700.f,7000.f,true,true,0.5f,100);
    check(w>5.f&&w<50.f,"sustained 10% over-rev causes bounded repairable wear");

    // Wheel.txt config parsing for Stage 9 & 11 keys.
    auto p=motorsport::wheel::profile_for(0x046d,0xc266);
    check(motorsport::wheel::apply_config("brake_tcs=4\nengine_brake=50\nactive_awd=75\nexhaust_pops=2\noverrev_wear=40\n",p)==0,"Stage 9/11 keys parse cleanly");
    check(p.brake_tcs==4&&p.engine_brake==50&&p.active_awd==75&&p.exhaust_pops==2&&p.overrev_wear==40,"Stage 9/11 values stored");
}

void test_stage13_shop_watch() {
    using namespace motorsport::shop;
    ShopWatch w;
    check(!w.step({500,true,true,true,false,0.f,false}),"stopped outside shop without shop cam never steals pedals");
    check(!w.step({800,true,true,true,false,2.f,false}),"slow driving past shop never pops F4 open");
    check(w.step({1000,true,true,true,true,0.f,false}),"enters shop once GTA shop cam takes over");
    check(w.step({1500,true,true,true,false,0.f,true}),"stays active while our shop is open");
    check(!w.step({2000,true,true,true,true,6.f,false}),"driving away clears shop latch immediately");
    check(!w.step({5000,true,true,true,false,0.1f,false}),"stopping outside after leaving never auto-reopens F4");
    check(!w.step({6000,false,true,true,true,0.f,false}),"on foot clears shop immediately");
    check(w.step({7000,true,true,true,true,0.f,false}),"re-enters cleanly when actually inside shop");
}
}

int main() {
    test_stage5_corners();
    test_stage6_perf_timer();
    test_stage7_lut_and_aux();
    test_stage8_seats();
    test_stage9_two_step();
    test_stage9_remainder();
    test_stage11_exhaust_and_overrev();
    test_stage12_udp_packet();
    test_stage13_shop_watch();
    std::cout<<"FPV stages tests passed (Stages 5, 6, 7, 8, 9, 11, 12, 13).\n";
}

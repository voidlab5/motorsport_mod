// Expected values come from reference 1.00's brake code as written in
// docs/BRAKE_RESEARCH.md (balance 0 to 10 and 5 by default, the slip and pedal
// shares per step, torque 1.2 and 1.5 times the tyres' grip) and from the
// layout of the title's brake step in the same file, not from the code under
// test.
#include "brake_menu.hpp"
#include "brake_step.hpp"
#include "diff_menu.hpp"
#include "host_overlay_client.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <sstream>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool about(float a,float b){return std::abs(a-b)<0.001f;}

void rule_checks(){
    require(brake_balance_default==5&&brake_balance_max==10&&BrakeSetup{}.front==5&&BrakeSetup{}.rear==5&&!BrakeSetup{}.ref,
            "Reference starts every car at 5 and 5; the mod starts at the car's own brakes");
    require(about(ref_slip_share(0,true),0.5f)&&about(ref_slip_share(5,true),1.0f)&&about(ref_slip_share(10,true),1.5f),"front slip");
    require(about(ref_slip_share(0,false),0.1f)&&about(ref_slip_share(5,false),0.6f)&&about(ref_slip_share(10,false),1.1f),"rear slip");
    require(about(ref_pedal_share(0),0.44f)&&about(ref_pedal_share(5),0.79f)&&about(ref_pedal_share(10),1.14f),"pedal without anti-lock");
    // Two wheels an axle: 1.2 x grip x half the weight on each front wheel.
    require(about(ref_brake_force(true,1.3f,0.45f,2),0.78f),"front force");
    // 1.5 x grip x the rear's resting weight, shared by its wheels.
    require(about(ref_brake_force(false,1.3f,0.45f,2),0.43875f),"rear force");
    require(about(ref_brake_force(true,1.0f,0.5f,1),1.2f),"a motorcycle's one front wheel carries it all");
    require(ref_brake_force(true,0.f,0.5f,2)==0.f&&ref_brake_force(false,1.3f,0.f,2)==0.f&&ref_brake_force(true,1.3f,0.5f,0)==0.f,
            "nothing to size from");
    require(about(rear_weight_share(1.5f,1.5f),0.5f)&&about(rear_weight_share(1.2f,1.8f),0.4f),"the nearer axle carries more");
    require(rear_weight_share(0.f,1.f)==0.f&&rear_weight_share(1.f,std::numeric_limits<float>::quiet_NaN())==0.f,"no positions, no share");
}
void setup_checks(){
    const BrakeSetup s{true,10,0};
    require(unpack_brakes(pack_brakes(s))==s&&unpack_brakes(pack_brakes({}))==BrakeSetup{},"the setup survives the trip to the physics step");
    require(!valid_brakes({true,11,5})&&!valid_brakes({true,5,-1}),"only 0 to 10");
    const BrakeBook book{{0x48ae8b3ad2bcf538ULL,{true,6,3}},{5,{true,0,10}}};
    require(read_brakes(write_brakes(book))==book,"book round trip");
    require(read_brakes("motorsport-brakes-v1\r\n")==BrakeBook{},"an empty book");
    for(const char* bad:{"","motorsport-tyres-v1\n","motorsport-brakes-v1\n5 11 1\n","motorsport-brakes-v1\n5 -1 1\n",
                         "motorsport-brakes-v1\n5 1\n","motorsport-brakes-v1\n5 1 1 1\n","motorsport-brakes-v1\n0 1 1\n",
                         "motorsport-brakes-v1\n5 1 1\n5 2 2\n"})
        require(!read_brakes(bad),"a damaged book is refused whole");
    require(write_brakes({{7,{false,5,5}}})=="motorsport-brakes-v1\n","the car's own brakes are not kept");
    // The reference's anti-lock at 0 is kept; on, it is not written, as before.
    require(write_brakes({{7,{true,6,3,true}}})=="motorsport-brakes-v1\n7 6 3 0\n"&&read_brakes("motorsport-brakes-v1\n7 6 3 0\n")==BrakeBook{{7,{true,6,3,true}}},
            "anti-lock off is saved");
    for(const char* bad:{"motorsport-brakes-v1\n5 1 1 2\n","motorsport-brakes-v1\n5 1 1 0 0\n","motorsport-brakes-v1\n5 1 1 00\n"})
        require(!read_brakes(bad),"only 0 after the balances");
    require(unpack_brakes(pack_brakes({true,6,3,true}))==BrakeSetup{true,6,3,true}&&abs_off_target<-10.f,"off reaches the physics step");
}
template<class T> void put(std::vector<uint8_t>& block,size_t at,T value){std::memcpy(block.data()+at,&value,sizeof(value));}
uintptr_t address(const std::vector<uint8_t>& block){return reinterpret_cast<uintptr_t>(block.data());}
struct Wheel {
    std::vector<uint8_t> wheel=std::vector<uint8_t>(0x1400),kind=std::vector<uint8_t>(0x100),handling=std::vector<uint8_t>(0x100);
    Wheel(){put(wheel,0x1160,address(kind));put(wheel,0x1170,address(handling));put(handling,0xd8,1.f);}
    WheelBrakeTraits traits(){WheelBrakeTraits t{};require(wheel_brake_traits(address(wheel),t),"readable");return t;}
};
void traits_checks(){
    Wheel w;
    require(w.traits().pedal&&!w.traits().abs,"an ordinary wheel, no anti-lock option");
    put(w.wheel,0x1198,uint64_t(0x100000));require(w.traits().abs,"the option and a strength");
    put(w.handling,0xd8,0.f);require(!w.traits().abs,"no strength, no anti-lock");
    put(w.handling,0xd8,1.f);
    for(const uint64_t state:{uint64_t(4),uint64_t(8),uint64_t(0x20000000)}){
        put(w.wheel,0x1190,state);require(!w.traits().pedal,"not worked by the pedal the ordinary way");
    }
    put(w.wheel,0x1190,uint64_t(0));put(w.kind,0xfa,uint8_t(8));require(!w.traits().pedal,"the other kind of vehicle");
    WheelBrakeTraits t{};
    require(!wheel_brake_traits(0,t)&&!wheel_brake_traits(16,t),"an unreadable wheel");
    put(w.wheel,0x1170,uintptr_t(0));require(!wheel_brake_traits(address(w.wheel),t),"no handling");
}
void force_checks(){
    float out{};
    require(ref_wheel_brake(1.f,0.78f,5,true,out)&&about(out,0.78f),"with anti-lock the whole torque is asked for");
    require(ref_wheel_brake(1.f,0.78f,0,true,out)&&about(out,0.78f),"and the balance does not change it");
    require(ref_wheel_brake(0.5f,0.78f,5,true,out)&&about(out,0.39f),"half pedal");
    require(ref_wheel_brake(1.f,0.78f,5,false,out)&&about(out,0.79f*0.78f),"without, the balance's share");
    require(ref_wheel_brake(1.f,0.78f,10,false,out)&&about(out,0.78f),"never more than all of it");
    require(ref_wheel_brake(0.5f,0.78f,10,false,out)&&about(out,0.57f*0.78f),"the cap is on the pedal's share");
    out=-1.f;
    require(!ref_wheel_brake(0.f,0.78f,5,true,out)&&!ref_wheel_brake(std::numeric_limits<float>::quiet_NaN(),0.78f,5,true,out)&&
            !ref_wheel_brake(1.f,0.f,5,true,out)&&!ref_wheel_brake(1.f,0.78f,11,true,out)&&out==-1.f,"the title's figure stands");
    require(about(ref_abs_target(-0.2f,5,true),-0.2f)&&about(ref_abs_target(-0.2f,5,false),-0.12f)&&about(ref_abs_target(-0.2f,10,true),-0.3f),
            "the slip to hold, scaled");
    require(ref_abs_target(0.f,5,false)==0.f&&ref_abs_target(0.3f,5,false)==0.3f,"only a braking slip");
}
void slot_checks(){
    std::array<std::atomic<uintptr_t>,max_brake_wheels> slots{};
    slots[0].store(0x1000u|1u);slots[1].store(0x2000u);
    require(brake_axle(slots,0x1000)==0&&brake_axle(slots,0x2000)==1,"front and rear of the player's car");
    require(brake_axle(slots,0x3000)==-1&&brake_axle(slots,0)==-1,"anyone else's");
}
void menu_checks(){
    BrakeView v{};v.available=true;v.parked=true;v.model=5;
    BrakeMenu menu;
    const auto press=[&](MenuKey key,bool shown=true){
        const auto change=menu.update(key,true,shown,v);
        if(change){require(change->model==5,"for the car driven");v.setup=change->setup;}
        return change.has_value();
    };
    require(!press(MenuKey::right),"a closed page takes no keys");
    press(MenuKey::gears);require(menu.panel().visible&&brake_rows(v)==1,"only the mode with the car's own brakes");
    require(!press(MenuKey::left)&&!press(MenuKey::right,false),"already the car's own, and not before it is on screen");
    require(press(MenuKey::right)&&v.setup.ref&&v.setup.front==5&&v.setup.rear==5&&brake_rows(v)==3,"Reference at 5 and 5");
    press(MenuKey::next);require(press(MenuKey::right)&&v.setup.front==6&&v.setup.rear==5,"front alone");
    press(MenuKey::next);require(press(MenuKey::left)&&v.setup.rear==4&&v.setup.front==6,"rear alone");
    for(int i=0;i<20;++i)press(MenuKey::left);
    require(v.setup.rear==0,"not below 0");
    for(int i=0;i<20;++i)press(MenuKey::right);
    require(v.setup.rear==10,"not above 10");
    require(press(MenuKey::reset_row)&&v.setup.rear==5&&v.setup.front==6,"Del: the reference's 5");
    // The reference's anti-lock, on a car that has it.
    v.abs_wheels=4;require(brake_rows(v)==4,"a row for it");
    press(MenuKey::next);require(menu.panel().selected==3&&press(MenuKey::left)&&v.setup.abs_off,"0: off");
    require(!press(MenuKey::left)&&press(MenuKey::right)&&!v.setup.abs_off,"1: on");
    press(MenuKey::left);require(press(MenuKey::reset_row)&&!v.setup.abs_off&&v.setup.front==6,"Del: the reference's on");
    v.abs_wheels=0;press(MenuKey::next);require(brake_rows(v)==3,"no row on a car without");
    v.parked=false;require(!press(MenuKey::right),"not while moving");
    v.parked=true;require(press(MenuKey::reset_all)&&v.setup==BrakeSetup{},"Ins: the car's own");
    press(MenuKey::back);require(!menu.panel().visible,"Backspace closes");
}
std::vector<std::string> lines(const std::string& text){
    std::vector<std::string> out;std::istringstream in(text);for(std::string line;std::getline(in,line);)out.push_back(line);return out;
}
bool has(const std::vector<std::string>& all,const std::string& line){return std::find(all.begin(),all.end(),line)!=all.end();}
void panel_checks(){
    MenuPanel p{};p.brakes.visible=true;p.brakes.selected=1;
    auto& v=p.brakes.view;v.available=true;v.parked=true;v.model=5;v.wheels=4;v.abs_wheels=4;v.setup={true,6,5};
    const auto check_wire=[&]{
        const auto all=lines(encode_host_panel(p));
        require(!all.empty()&&all.size()<=14,"the host takes 14 rows");
        for(const auto& line:all)require(line.size()>1&&line.size()<=61&&std::string_view("HSTDW").find(line[0])!=std::string_view::npos,"wire row");
        return all;
    };
    auto all=check_wire();
    require(all[0]=="HMOTORSPORT / BRAKES","title");
    require(has(all,"TBrakes        the reference game")&&has(all,"S  Front balance   6")&&has(all,"T  Rear balance    5"),"the three rows");
    require(has(all,"DAnti-lock holds front 110%, rear 60% of peak slip")&&has(all,"WReference brakes are not in use yet"),"what anti-lock does");
    v.applied=true;require(has(check_wire(),"TReference brakes are in use"),"applied");
    require(has(check_wire(),"T  Anti-lock       1"),"its anti-lock row");
    v.setup.abs_off=true;require(has(check_wire(),"T  Anti-lock       0 (off)")&&has(check_wire(),"DAnti-lock off: the wheels can lock"),"off");
    v.setup.abs_off=false;
    v.abs_wheels=0;require(has(check_wire(),"DThis car has no anti-lock: the wheels can lock"),"no anti-lock");
    v.abs_wheels=2;require(has(check_wire(),"DAnti-lock on 2 of 4 wheels"),"some");
    v.parked=false;require(has(check_wire(),"WPark to change"),"moving");
    v.parked=true;v.setup={};p.brakes.selected=0;
    all=check_wire();require(has(all,"SBrakes        car's own")&&has(all,"DThe car's own brakes")&&all.size()<8,"nothing set");
    v.available=false;require(has(check_wire(),"DWaiting for the wheels of the car you are driving"),"no car");
}
void trace_checks(){
    std::ostringstream row;brake_trace_row(row,{});
    const auto header=std::string(brake_trace_header()),line=row.str();
    require(std::count(header.begin(),header.end(),',')==std::count(line.begin(),line.end(),','),"a column for every value");
}
}
int main(){
    rule_checks();setup_checks();traits_checks();force_checks();slot_checks();menu_checks();panel_checks();trace_checks();
    std::cout<<"Brake tests passed: reference balance and sizing, saved setups, wheel reads, menu, pages and trace.\n";
}

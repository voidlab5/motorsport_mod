// Expected behaviour comes from docs/AIDS_RESEARCH.md: the reference's traction control
// from off to 10 and stability management against oversteer and understeer,
// braking the outer front wheel of a car turning too far and the inner rear one
// of a car running wide. Not from the code under test.
#include "aids.hpp"
#include "aids_menu.hpp"
#include "garage.hpp"
#include "host_overlay_client.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool about(float a,float b,float within=0.001f){return std::abs(a-b)<within;}
constexpr float step=1.f/60.f;

void traction_checks(){
    require(about(tcs_allowed_slip(1,30.f),0.60f)&&about(tcs_allowed_slip(10,30.f),0.15f),"level 1 lets 0.60, level 10 0.15");
    require(about(tcs_allowed_slip(1,2.f),3.f)&&about(tcs_allowed_slip(10,2.f),1.25f)&&
            about(tcs_allowed_slip(5,-2.f),tcs_allowed_slip(5,2.f)),"getting going, 6 to 2.5 m/s over the ground");
    require(tcs_allowed_slip(10,0.f)>10.f&&about(tcs_allowed_slip(10,std::nanf("")),0.15f),
            "standing, more than the slip can read");
    require(tcs_step(0.3f,0,5.f,30.f,step)==1.f,"off lets all the torque through");
    float share=1.f;
    for(int i=0;i<30;++i)share=tcs_step(share,10,1.5f,30.f,step);
    require(about(share,0.1f,0.01f),"spinning at ten times the allowed slip, a tenth of the torque");
    for(int i=0;i<30;++i)share=tcs_step(share,10,9.f,30.f,step);
    require(about(share,tcs_floor,0.01f),"never below the floor");
    const float low=share;share=tcs_step(share,10,0.f,30.f,step);
    require(share>low&&share<0.2f,"back slowly");
    for(int i=0;i<120;++i)share=tcs_step(share,10,0.f,30.f,step);
    require(about(share,1.f,0.01f),"all of it again with the grip");
    require(tcs_step(0.4f,5,1.f,30.f,0.f)==0.4f&&tcs_step(0.4f,5,std::nanf(""),30.f,step)==0.4f,"no step, no change");
    // Standing, the slip is at its ceiling of 10 as soon as a wheel turns.
    share=1.f;
    for(int i=0;i<30;++i)share=tcs_step(share,10,10.f,0.f,step);
    require(about(share,1.f,0.001f),"and nothing is cut as the car gets away");
}
void stability_checks(){
    // 20 m/s with the front wheels 0.05 rad left on a 3 m wheelbase asks
    // 20 x tan 0.05 / 3 = 0.334 rad/s.
    const Motion car{0.334f,20.f,0.05f,3.f};
    const AidSetup on{0,10,10};
    require(stability_brake(on,car)==StabilityBrake{},"turning as asked, no braking");
    Motion spin=car;spin.yaw_rate=0.8f;
    auto b=stability_brake(on,spin);
    require(b.force>0.f&&b.front&&b.right,"oversteer in a left turn: the right front, outer");
    spin.steer=-0.05f;b=stability_brake(on,spin);
    require(b.front&&b.right&&b.force>stability_brake(on,{0.8f,20.f,0.05f,3.f}).force,"counter-steering, braked the more");
    Motion right=car;right.yaw_rate=-0.8f;right.steer=-0.05f;
    b=stability_brake(on,right);require(b.front&&!b.right,"a right turn: the left front");
    Motion wide=car;wide.yaw_rate=0.1f;
    b=stability_brake(on,wide);
    require(b.force>0.f&&!b.front&&!b.right,"running wide in a left turn: the left rear, inner");
    wide.steer=-0.05f;wide.yaw_rate=-0.1f;b=stability_brake(on,wide);require(!b.front&&b.right,"and the right rear turning right");
    require(stability_brake({0,0,10},spin).force==0.f||!stability_brake({0,0,10},spin).front,"no oversteer braking without its setting");
    require(stability_brake({0,10,0},wide).force==0.f,"no understeer braking without its setting");
    require(stability_brake(on,{0.8f,3.f,0.05f,3.f}).force==0.f,"nothing under 5 m/s");
    require(stability_brake(on,{0.8f,-20.f,0.05f,3.f}).force==0.f,"nothing backwards");
    require(stability_brake(on,{5.f,20.f,0.05f,3.f}).force==asm_max_force,"no harder than the most");
    require(stability_brake({0,1,1},{0.45f,20.f,0.05f,3.f}).force==0.f&&stability_brake({0,10,10},{0.45f,20.f,0.05f,3.f}).force>0.f,
            "a higher level leaves less of an error alone");
    // More asked than the tyres could turn: at 40 m/s no more than 9.81/40.
    require(stability_brake(on,{0.25f,40.f,0.3f,3.f}).force==0.f,"full lock at speed is held to the grip's turning");
}
void wear_and_fuel_checks(){
    require(use_rate(0)==0.f&&use_rate(1)==1.f&&use_rate(2)==3.f&&use_rate(3)==5.f,"off, 1, 3 and 5 times");
    // Rolling at 30 m/s without slip: 0.3 percent of the distance.
    require(about(slid_metres(0.f,0.f,30.f,0.05f),30.f*0.003f*0.05f),"rolling");
    require(about(slid_metres(0.1f,0.f,20.f,0.05f),(2.f+0.06f)*0.05f),"a tenth of slip at 20 m/s slides 2 m/s");
    require(slid_metres(10.f,10.f,100.f,0.05f)<=(30.f+0.3f)*0.05f+0.001f,"never faster than 30 m/s");
    require(slid_metres(1.f,0.f,20.f,0.f)==0.f&&slid_metres(std::nanf(""),0.f,20.f,0.05f)==0.f,"no step, no wear");
    require(about(worn_after(0.f,900.f,9,1),900.f/2500.f)&&about(worn_after(0.f,900.f,1,1),900.f/9000.f),"soft wears faster than hard");
    require(about(worn_after(0.1f,900.f,9,3),std::min(0.1f+900.f*5.f/2500.f,1.f))&&worn_after(0.99f,9000.f,9,3)==1.f,"rates, never past worn out");
    require(worn_after(0.5f,900.f,9,0)==0.5f,"off wears nothing");
    require(worn_grip(0.f)==1.f&&about(worn_grip(1.f),0.7f)&&worn_grip(0.5f)>0.85f,"worn out keeps 70 percent");
    require(about(fuel_litres(0.f,0.05f,1),0.00025f*0.05f),"idling");
    // 100 kW for an hour is 40 litres, and idling 0.9 more.
    float litres=0.f;for(int i=0;i<3600*60;++i)litres+=fuel_litres(100000.f,1.f/60.f,1);
    require(about(litres,40.9f,0.1f),"0.40 litres a kilowatt-hour");
    require(about(fuel_litres(100000.f,0.05f,3),5.f*fuel_litres(100000.f,0.05f,1))&&fuel_litres(100000.f,0.05f,0)==0.f&&
            about(fuel_litres(-5000.f,0.05f,1),0.00025f*0.05f),"rates; engine braking burns as idling");
    GarageBook cars;require(set_aid_setting(cars,5,{0,0,0,2,1}),"wear and fuel are options");
    const auto text=write_garage(cars);
    require(text=="motorsport-garage-v1\ncar 5 A\nA aids 0 0 0 2 1\n"&&read_garage(text)==cars,"saved after the aids");
    require(!read_garage("motorsport-garage-v1\ncar 5 A\nA aids 0 0 0 4 0\n")&&!read_garage("motorsport-garage-v1\ncar 5 A\nA aids 0 0 0 1\n"),
            "no rate past 3, both or neither");
    AidView v{};v.available=true;v.parked=true;v.model=5;v.setup={0,0,0,2,1};v.front_wear=0.12f;v.rear_wear=0.3f;v.fuel_litres=41.2f;v.tank_litres=65.f;
    MenuPanel p{};p.aids.visible=true;p.aids.view=v;p.aids.selected=3;
    std::istringstream in(encode_host_panel(p));std::vector<std::string> lines;for(std::string line;std::getline(in,line);)lines.push_back(line);
    const auto has=[&lines](const std::string& line){return std::find(lines.begin(),lines.end(),line)!=lines.end();};
    require(lines.size()<=14&&has("STyre wear              < x3  >")&&has("TFuel use               < x1  >")&&
            has("DTyres worn: front 12%, rear 30%")&&has("DFuel: 41.2 of 65 litres"),"the rates and what is left");
    AidMenu menu;menu.update(MenuKey::none,true,true,v);menu.open();
    for(int i=0;i<3;++i)menu.update(MenuKey::next,true,true,v);
    auto change=menu.update(MenuKey::right,true,true,v);
    require(change&&change->setup.wear==3,"wear up");
    v.setup=change->setup;require(!menu.update(MenuKey::right,true,true,v),"not past x5");
}
void file_checks(){
    GarageBook cars;
    require(set_aid_setting(cars,5,{4,3,2}),"needs no part");
    require(books_in_use(cars).aids.at(5)==AidSetup{4,3,2},"in use");
    const auto text=write_garage(cars);
    require(text=="motorsport-garage-v1\ncar 5 A\nA aids 4 3 2\n"&&read_garage(text)==cars,"saved by sheet");
    require(!set_aid_setting(cars,5,{11,0,0})&&!read_garage("motorsport-garage-v1\ncar 5 A\nA aids 11 0 0\n")&&
            !read_garage("motorsport-garage-v1\ncar 5 A\nA aids 1 2\n"),"no level past 10, none missing");
    require(set_aid_setting(cars,5,{})&&cars.empty(),"all off is not kept");
}
void menu_checks(){
    AidView v{};v.available=true;v.parked=true;v.model=5;
    AidMenu menu;
    const auto press=[&](MenuKey key){
        const auto change=menu.update(key,true,true,v);
        if(change)v.setup=change->setup;
        return change.has_value();
    };
    press(MenuKey::none);menu.open();
    require(press(MenuKey::right)&&v.setup.tcs==1&&press(MenuKey::reset_all),"traction control up, Ins: all off");
    require(v.setup==AidSetup{},"all off again");
    require(!press(MenuKey::left),"not below off");
    for(int i=0;i<15;++i)press(MenuKey::right);
    require(v.setup.tcs==10,"nor past 10");
    press(MenuKey::next);require(press(MenuKey::right)&&v.setup.oversteer==1,"oversteer");
    press(MenuKey::next);require(press(MenuKey::right)&&v.setup.understeer==1,"understeer");
    require(press(MenuKey::reset_row)&&v.setup.understeer==0&&v.setup.oversteer==1,"Del: that one off");
    v.stability=false;require(!press(MenuKey::right),"nothing where it is not switched on");
    v.stability=true;v.parked=false;require(!press(MenuKey::right),"not while moving");
    MenuPanel p{};p.aids.visible=true;p.aids.view=v;p.aids.view.parked=true;p.aids.selected=0;
    const auto wire=[&]{
        std::istringstream in(encode_host_panel(p));std::vector<std::string> out;for(std::string line;std::getline(in,line);)out.push_back(line);
        require(out.size()<=14,"the host takes 14 rows");
        for(const auto& line:out)require(line.size()>1&&line.size()<=61,"wire row");
        return out;
    };
    const auto has=[](const std::vector<std::string>& all,const std::string& line){return std::find(all.begin(),all.end(),line)!=all.end();};
    auto all=wire();
    require(all[0]=="HMOTORSPORT / DRIVING OPTIONS"&&has(all,"STraction Control (TCS) < 10  >")&&has(all,"TASM, oversteer         < 1   >")&&
            has(all,"TASM, understeer        < Off >"),"the levels");
    p.aids.view.stability=false;require(has(wire(),"DASM, oversteer         not switched on"),"said where it cannot act");
    MenuPanel list{};list.garage.visible=true;list.garage.page=GaragePage::settings;
    auto& g=list.garage.view;g.available=g.parked=true;g.model=5;g.systems=(1u<<system_count)-1;
    GarageBook cars;set_aid_setting(cars,5,{3,2,1});g.car=cars.at(5);
    list.garage.selected=unsigned(settings_systems(g.systems).size());
    std::istringstream in(encode_host_panel(list));std::vector<std::string> lines;for(std::string line;std::getline(in,line);)lines.push_back(line);
    require(lines.size()<=14&&has(lines,"SDriving options TCS 3 ASM 2/1"),"listed in Car Settings, within the rows");
}
}
int main(){
    traction_checks();stability_checks();wear_and_fuel_checks();file_checks();menu_checks();
    std::cout<<"Driving aid tests passed: traction control, stability braking, tyre wear, fuel, saved levels, menu and pages.\n";
}

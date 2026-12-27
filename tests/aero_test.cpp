// Expected behaviour comes from docs/REFERENCE_IMPLEMENTATION_PLAN.md step 9 and the reference game
// 1.00 as read in docs/AERO_PARTS.md (force = half the air's density x frontal
// area x setting/100 x speed squared; drag of 0.001 x 0.4 a step above the
// least; a wing from 5 to 20, 15 until changed; front downforce from 5 to 20,
// 10 until changed), rigid-body mechanics for the torque, and the title's
// layouts as the same file gives them: the step context holds the vehicle at +8
// and the state at +0x10; the state has velocity, forward, up and centre of mass
// at +0x200, +0x230, +0x240 and +0x250; the vehicle its wheel count, mass,
// wheels and strut places at +0x64, +0x78, +0x2e8 and +0x2870; a wheel its
// fore-aft place at +0x11b4 and its tyre at +0xae0, whose load is at +0xdc.
#include "aero.hpp"
#include "aero_menu.hpp"
#include "aero_step.hpp"
#include "garage.hpp"
#include "garage_menu.hpp"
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
bool near(float a,float b,float within=0.01f){return std::abs(a-b)<=within;}
bool near3(const Vec3& a,float x,float y,float z){return near(a.x,x)&&near(a.y,y)&&near(a.z,z);}

void rule_checks(){
    require(downforce_min==5&&downforce_max==20&&AeroSetup{}.front==10&&AeroSetup{}.rear==15,"Reference ranges and standard values");
    require(!changes_aero({})&&changes_aero({10,0})&&changes_aero({0,15}),"an end without a part has none");
    // 0.5 x 1.2 x 1.89 = 1.134; at 50 m/s, 2835 N for a coefficient of 1.
    const auto f=aero_force({10,15},50.f);
    require(near(f.front,283.5f)&&near(f.rear,425.25f),"half rho A Cl v squared");
    // 5 steps at the front and 10 at the rear above the least: 15 x 0.0004.
    require(near(f.drag,17.01f),"and the reference's little drag");
    require(near(aero_force({10,15},100.f).rear,1701.f,0.1f),"with the speed squared");
    require(near(aero_force({5,0},50.f).drag,0.f)&&near(aero_force({5,0},50.f).front,141.75f),"the least costs no drag");
    for(const float v:{0.f,-20.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){
        const auto none=aero_force({10,15},v);require(none.front==0.f&&none.rear==0.f&&none.drag==0.f,"nothing standing or backwards");
    }
    require(aero_force({10,15},400.f).rear==aero_force({10,15},150.f).rear,"an absurd speed is capped");
    require(aero_force({4,21},50.f).front==0.f&&aero_force({4,21},50.f).rear==0.f,"a setting outside the reference's range does nothing");
    require(unpack_aero(pack_aero({12,18}))==AeroBuild{12,18}&&unpack_aero(pack_aero({}))==AeroBuild{},"the trip to the physics step");
}
template<class T> void put(std::vector<uint8_t>& block,size_t at,T value){std::memcpy(block.data()+at,&value,sizeof(value));}
uintptr_t address(const std::vector<uint8_t>& block){return reinterpret_cast<uintptr_t>(block.data());}
struct Car {
    std::vector<uint8_t> context=std::vector<uint8_t>(0x40),state=std::vector<uint8_t>(0x300),vehicle=std::vector<uint8_t>(0x2900);
    std::vector<std::vector<uint8_t>> wheels;
    // x right, y forward, z up, heading north at 50 m/s.
    Car(){
        wheels.assign(4,std::vector<uint8_t>(0x1300));
        put(context,0x08,address(vehicle));put(context,0x10,address(state));
        put(state,0x200,Vec3{0.f,50.f,0.f});put(state,0x230,Vec3{0.f,1.f,0.f});put(state,0x240,Vec3{0.f,0.f,1.f});
        put(state,0x250,Vec3{100.f,200.f,10.f});
        put(vehicle,0x64,int32_t{4});put(vehicle,0x78,1500.f);
        for(int i=0;i<4;++i){
            const float x=i%2?0.8f:-0.8f,y=i<2?1.5f:-1.2f;
            put(vehicle,0x2e8+size_t(i)*8,address(wheels[size_t(i)]));
            put(vehicle,0x2870+size_t(i)*16,Vec3{100.f+x,200.f+y,9.6f});
            put(wheels[size_t(i)],0x11b4,y);
            put(wheels[size_t(i)],0xae0+0xdc,i<2?4000.f:3500.f);
        }
    }
    bool read(AeroCar& out){
        return read_aero_car([](uintptr_t at,void* to,size_t size){
            if(!at)return false;
            std::memcpy(to,reinterpret_cast<const void*>(at),size);return true;},address(context),out);
    }
};
void car_checks(){
    Car c;AeroCar car{};
    require(c.read(car),"a readable car");
    require(near(car.speed,50.f)&&near(car.mass,1500.f),"forward speed and mass");
    require(near3(car.front,100.f,201.5f,9.6f)&&near3(car.rear,100.f,198.8f,9.6f),"each end takes it midway between its wheels");
    require(near(car.front_load,4000.f)&&near(car.rear_load,3500.f),"the tyres' loads");
    // Down on each end, back through the centre; torque = r x F.
    const auto added=aero_added(car,{10,15});
    require(near3(added.force,0.f,-17.01f,-708.75f),"force: down and back");
    // Front: 1.5 ahead x 283.5 down turns the nose down (-x); rear: 1.2 behind
    // x 425.25 down turns it up (+x). -425.25 + 510.3.
    require(near3(added.torque,85.05f,0.f,0.f),"torque: about the car's side axis only");
    const auto front_only=aero_added(car,{10,0});
    require(near(front_only.torque.x,-425.25f,0.1f),"front downforce alone noses it down");
    put(c.state,0x200,Vec3{0.f,-10.f,0.f});require(c.read(car)&&near3(aero_added(car,{10,15}).force,0.f,0.f,0.f),"reversing: none");
    {Car bad;put(bad.vehicle,0x64,int32_t{1});require(!bad.read(car),"one wheel is not a car");}
    {Car bad;put(bad.state,0x240,Vec3{0.f,0.f,3.f});require(!bad.read(car),"an up axis that is not one");}
    {Car bad;put(bad.vehicle,0x78,std::numeric_limits<float>::quiet_NaN());require(!bad.read(car),"no mass");}
    {Car bad;put(bad.vehicle,0x2870,Vec3{500.f,200.f,9.6f});require(!bad.read(car),"a strut nowhere near the body");}
    {Car bad;for(int i=0;i<4;++i)put(bad.wheels[size_t(i)],0x11b4,1.f);require(!bad.read(car),"no rear wheel");}
    {Car bad;put(bad.context,0x10,uintptr_t{0});require(!bad.read(car),"no state");}
}
size_t part(const char* id){const auto found=find_part(id);require(found.has_value(),id);return *found;}
void garage_checks(){
    constexpr uint64_t car=0x3d6dbe82f6e9fc1ull;
    GarageBook cars;
    require(!set_aero_setting(cars,car,{10,15}),"no part, no setting");
    toggle_part(cars,car,part("aero-wing"));
    require(aero_build(cars[car])==AeroBuild{0,15},"a wing is rear downforce at the reference's value");
    toggle_part(cars,car,part("aero-front"));
    require(aero_build(cars[car])==AeroBuild{10,15},"and the front kit front");
    require(set_aero_setting(cars,car,{7,20})&&aero_build(cars[car])==AeroBuild{7,20},"set");
    require(!set_aero_setting(cars,car,{4,15})&&!set_aero_setting(cars,car,{10,21}),"5 to 20");
    const auto books=books_in_use(cars);
    require(books.aeros.size()==1&&books.aeros.at(car)==AeroBuild{7,20},"the book the mod drives with");
    const auto text=write_garage(cars);
    require(text.find("A aero 7 20\n")!=std::string::npos,"saved");
    const auto back=read_garage(text);
    require(back&&*back==cars,"and read back");
    for(const char* bad:{"A aero 7","A aero 7 20 1","A aero 4 15","A aero 10 21","A aero  10 15","A aero x 15"})
        require(!read_garage(std::string("motorsport-garage-v1\ncar 5 A\n")+bad+"\n"),bad);
    require(!read_garage("motorsport-garage-v1\ncar 5 A\nA aero 7 20\nA aero 7 20\n"),"a line once");
    toggle_part(cars,car,part("aero-front"));toggle_part(cars,car,part("aero-wing"));
    require(books_in_use(cars).aeros.empty(),"parts off: nothing added");
    require(shop_categories(1u<<unsigned(System::aero))==std::vector<std::string_view>{"Aero"},"a shop category of its own");
    require(settings_systems(1u<<unsigned(System::aero))==std::vector<System>{System::aero},"and a settings page");
}
void menu_checks(){
    AeroMenu menu;AeroView v{};v.available=v.parked=true;v.model=5;v.front_part=v.rear_part=true;
    const auto press=[&](MenuKey key,bool shown=true){
        const auto change=menu.update(key,true,shown,v);
        if(change){require(change->model==5,"for the car driven");v.setup=change->setup;}
        return change.has_value();
    };
    require(!press(MenuKey::right),"a closed page takes no keys");
    menu.open();
    require(press(MenuKey::right)&&v.setup.front==11&&v.setup.rear==15,"front first");
    press(MenuKey::next);require(press(MenuKey::left)&&v.setup.rear==14,"then rear");
    for(int i=0;i<30;++i)press(MenuKey::left);
    require(v.setup.rear==5,"not under 5");
    for(int i=0;i<30;++i)press(MenuKey::right);
    require(v.setup.rear==20,"not over 20");
    require(press(MenuKey::reset_row)&&v.setup.rear==15&&v.setup.front==11,"Del: the reference's value");
    require(press(MenuKey::reset_all)&&v.setup==AeroSetup{},"Ins: both");
    require(!press(MenuKey::right,false),"the page must be on screen");
    v.parked=false;require(!press(MenuKey::right),"and the car parked");
    v.parked=true;v.rear_part=false;require(!press(MenuKey::right),"no wing, the row is locked");
    press(MenuKey::back);require(!menu.panel().visible,"Backspace closes");
}
std::vector<std::string> lines(const std::string& text){
    std::vector<std::string> out;std::istringstream in(text);for(std::string line;std::getline(in,line);)out.push_back(line);return out;
}
bool has(const std::vector<std::string>& all,const std::string& line){return std::find(all.begin(),all.end(),line)!=all.end();}
void panel_checks(){
    MenuPanel p{};p.aero.visible=true;
    auto& v=p.aero.view;v.available=v.parked=true;v.model=5;v.front_part=v.rear_part=true;v.applied=true;
    const auto wire=[&]{
        const auto all=lines(encode_host_panel(p));
        require(!all.empty()&&all.size()<=14,"the host takes 14 rows");
        for(const auto& line:all)require(line.size()>1&&line.size()<=61&&std::string_view("HSTDW").find(line[0])!=std::string_view::npos,"wire row");
        return all;
    };
    auto all=wire();
    require(all[0]=="HMOTORSPORT / AERO"&&has(all,"TYour downforce is in use"),"title and state");
    require(has(all,"SDownforce, front   < 10 >")&&has(all,"TDownforce, rear    < 15 >"),"the two rows");
    // At 100 mph (44.704 m/s): 226.6 N front, 339.9 N rear.
    require(has(all,"DAt 100 mph: +23 kg front, +35 kg rear"),"what it adds");
    v.rear_part=false;
    require(has(wire(),"DDownforce, rear    locked: Rear Wing"),"a locked end says what it needs");
    v.front_part=false;
    require(has(wire(),"WLocked: fit an aero part in the shop"),"and a car with neither");
    v.available=false;require(has(wire(),"DWaiting for the car you are driving"),"no car");
}
}
int main(){
    rule_checks();car_checks();garage_checks();menu_checks();panel_checks();
    std::cout<<"Aero tests passed: reference forces, the car's reads and torque, the garage, menu and page.\n";
}

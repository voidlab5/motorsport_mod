// Plan step 10. Expected values come from reference 1.00 as read in
// docs/DRIVETRAIN_REMAINDER.md: the close-ratio figures below were worked out
// apart from the mod, by transcribing the reference's own loop (0x5594dc) with its
// figures for 5, 6 and 7 gears; the centre differential gives the front 10 to
// 50 percent, 35 until changed; and the title's layouts (a wheel's drive object
// holds its configured share at +4). The shares are not fractions of one: read
// in the game on 2026-12-26, a 40 / 60 car held 0.8 a front wheel and 1.2 a
// rear one, and a rear drive car 0 and 1.
#include "centre.hpp"
#include "centre_menu.hpp"
#include "close_ratio.hpp"
#include "garage.hpp"
#include "garage_menu.hpp"
#include "host_overlay_client.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool near(float a,float b,float within=0.0015f){return std::abs(a-b)<=within;}
constexpr float redline=733.0383f,radius=0.32f;

// A gearbox with reverse and `gears` forward gears, top `top`, final 3.9.
GearStock box(int gears,float top){
    GearStock s{};s.first=1;s.count=gears+1;s.final_drive=3.9f;s.ratios[0]=-3.f;
    for(int i=0;i<gears;++i)s.ratios[size_t(1+i)]=top+float(gears-1-i)*0.6f;
    return s;
}
void ratio_checks(){
    const auto close=[](int gears,float top,std::initializer_list<float> want,const char* why){
        GearSetup u{};
        require(close_setup(box(gears,top),redline,radius,u),why);
        require(u.gears==gears&&near(u.final_drive,3.9f)&&valid_setup(u),why);
        int i=0;for(const float ratio:want){require(near(u.ratio[i],ratio),why);++i;}
    };
    close(6,0.8f,{2.923f,2.017f,1.494f,1.159f,0.941f,0.8f},"six gears, 271 km/h");
    close(4,1.0f,{2.235f,1.605f,1.233f,1.0f},"four gears take the reference's five-speed figures");
    close(8,0.65f,{4.217f,2.788f,1.989f,1.474f,1.134f,0.907f,0.753f,0.65f},"eight gears take its seven-speed figures");
    close(2,1.2f,{1.475f,1.2f},"two gears");
    require(close_shape(3).step_slow==165&&close_shape(5).step_slow==165&&close_shape(6).step_slow==175&&
            close_shape(9).step_slow==180,"the figures by count");
    GearSetup u{};
    require(!close_setup(box(6,0.8f),0.f,radius,u)&&!close_setup(box(6,0.8f),redline,0.f,u)&&!close_setup(box(1,1.f),redline,radius,u)&&
            !close_setup(GearStock{},redline,radius,u),"nothing without the car's figures");
    // Top speed stays: the top gear is the car's own.
    require(close_setup(box(5,0.9f),redline,radius,u)&&near(u.ratio[4],0.9f),"the top gear is kept");
}
template<class T> uintptr_t address(T& value){return reinterpret_cast<uintptr_t>(&value);}
struct Memory {
    int writes=0;bool can_write=true;
    bool read(uintptr_t at,void* out,size_t size){if(!at)return false;std::memcpy(out,reinterpret_cast<void*>(at),size);return true;}
    bool write(uintptr_t at,const void* from,size_t size){if(!at||!can_write)return false;std::memcpy(reinterpret_cast<void*>(at),from,size);++writes;return true;}
};
// Four drive objects, the share at +4; the 40 / 60 car read in the game.
struct Car {
    std::array<std::array<float,4>,4> drive{};
    CentreWheels wheels{};
    Car(float front=0.8f,float rear=1.2f){
        wheels.count=4;
        for(int i=0;i<4;++i){drive[size_t(i)][1]=i<2?front:rear;wheels.wheel[size_t(i)]={address(drive[size_t(i)][0]),i<2};}
    }
    float share(int i) const {return drive[size_t(i)][1];}
    bool is(float front,float rear) const {return near(share(0),front,1e-5f)&&near(share(1),front,1e-5f)&&near(share(2),rear,1e-5f)&&near(share(3),rear,1e-5f);}
};
void keeper_checks(){
    {
        Memory m;Car car;CentreKeeper keeper;
        require(keeper.apply(m,car.wheels,10)==CentreState::applied&&car.is(0.2f,1.8f),"10 / 90");
        require(near(keeper.own().front,0.4f)&&near(keeper.own().rear,0.6f),"the car's own split is known");
        const int after=m.writes;
        require(keeper.apply(m,car.wheels,10)==CentreState::applied&&m.writes==after,"once is enough");
        require(keeper.apply(m,car.wheels,50)==CentreState::applied&&car.is(1.f,1.f),"50 / 50, from the car's own");
        car.drive[0][1]=0.8f;
        require(keeper.apply(m,car.wheels,50)==CentreState::applied&&car.is(1.f,1.f)&&near(keeper.own().front,0.4f),
                "written again after the title puts its own back");
        require(keeper.restore(m)&&car.is(0.8f,1.2f)&&!keeper.holding(),"exactly its own again");
    }
    {
        Memory m;Car first,second(0.66f,1.34f);CentreKeeper keeper;
        keeper.apply(m,first.wheels,30);
        require(keeper.apply(m,second.wheels,30)==CentreState::applied&&first.is(0.8f,1.2f)&&second.is(0.6f,1.4f),
                "another car: the first gets its shares back");
        require(keeper.apply(m,second.wheels,0)==CentreState::off&&second.is(0.66f,1.34f),"nothing wanted: its own");
    }
    {
        Memory m;Car rear(0.f,1.f);CentreKeeper keeper;
        require(keeper.apply(m,rear.wheels,35)==CentreState::not_four_wheel&&m.writes==0&&rear.is(0.f,1.f),"rear drive is left alone");
    }
    {
        Memory m;Car car;CentreKeeper keeper;
        // No wheel's share can be more than all four wheels' together.
        for(const float bad:{5.f,-0.1f,std::nanf("")}){
            car.drive[2][1]=bad;
            require(keeper.apply(m,car.wheels,35)==CentreState::unreadable&&m.writes==0,"a share that is not one");
        }
        CentreWheels none{};none.count=4;
        require(keeper.apply(m,none,35)==CentreState::unreadable,"no drive objects");
    }
    {   // The car is gone and its memory holds something else: nothing is put back.
        Memory m;Car car;CentreKeeper keeper;
        keeper.apply(m,car.wheels,10);
        for(auto& d:car.drive)d[1]=0.7f;
        const int before=m.writes;
        require(keeper.restore(m)&&m.writes==before&&near(car.share(0),0.7f),"a reused place is left alone");
    }
}
size_t part(const char* id){const auto found=find_part(id);require(found.has_value(),id);return *found;}
void garage_checks(){
    constexpr uint64_t car=0x3d6dbe82f6e9fc1ull;
    GarageBook cars;
    require(!set_centre_setting(cars,car,{20}),"no part, no setting");
    toggle_part(cars,car,part("centre-diff"));
    require(books_in_use(cars).centres.at(car)==35,"Reference 35 when it goes on");
    require(set_centre_setting(cars,car,{20})&&books_in_use(cars).centres.at(car)==20,"set");
    require(!set_centre_setting(cars,car,{9})&&!set_centre_setting(cars,car,{51}),"10 to 50");
    auto text=write_garage(cars);
    require(text.find("A centre 20\n")!=std::string::npos,"saved");
    auto back=read_garage(text);
    require(back&&*back==cars,"and read back");
    for(const char* bad:{"A centre 9","A centre 51","A centre 20 1","A centre x"})
        require(!read_garage(std::string("motorsport-garage-v1\ncar 5 A\n")+bad+"\n"),bad);
    toggle_part(cars,car,part("centre-diff"));
    require(books_in_use(cars).centres.empty(),"off: the car's own");

    // The two gearbox parts take each other's place; a close box's gears are
    // not the player's to set.
    GearSetup own{};own.gears=3;own.final_drive=3.f;own.ratio={3.f,2.f,1.f};
    toggle_part(cars,car,part("gearbox-full"));
    require(set_gear_setting(cars,car,own)&&books_in_use(cars).gears.at(car)==own&&books_in_use(cars).close.empty(),"your ratios");
    toggle_part(cars,car,part("gearbox-close"));
    require(!part_on(cars[car],part("gearbox-full"))&&books_in_use(cars).gears.empty()&&books_in_use(cars).close.count(car)==1,
            "the close box takes their place");
    require(!set_gear_setting(cars,car,own),"its gears are not set");
    back=read_garage(write_garage(cars));
    require(back&&*back==cars,"saved by name");
    toggle_part(cars,car,part("gearbox-full"));
    require(books_in_use(cars).gears.at(car)==own,"and the ratios come back with the other");
}
void shop_checks(){
    GarageBook cars;GarageMenu menu;GarageView view{};
    view.available=view.parked=true;view.model=5;
    view.systems=1u<<unsigned(System::centre);
    const auto press=[&](MenuKey key){
        view.car=cars.count(5)?cars.at(5):CarRecord{};
        const auto change=menu.update(key,true,true,view);
        if(change)toggle_part(cars,change->model,size_t(change->value));
        view.car=cars.count(5)?cars.at(5):CarRecord{};
        menu.update(MenuKey::none,true,true,view);
        return change.has_value();
    };
    press(MenuKey::gears);press(MenuKey::accept);press(MenuKey::accept);
    require(menu.panel().page==GaragePage::parts,"the drivetrain shelf");
    require(!press(MenuKey::accept)&&cars.empty(),"not on a car without four wheel drive");
    MenuPanel p{};p.garage=menu.panel();
    require(encode_host_panel(p).find("4WD only")!=std::string::npos,"and the shelf says so");
    view.four_wheel=true;
    require(press(MenuKey::accept)&&part_on(cars[5],part("centre-diff")),"on one with it");
    view.four_wheel=false;
    require(press(MenuKey::accept)&&!part_on(cars[5],part("centre-diff")),"it can always come off");
}
std::vector<std::string> lines(const std::string& text){
    std::vector<std::string> out;std::istringstream in(text);for(std::string line;std::getline(in,line);)out.push_back(line);return out;
}
bool has(const std::vector<std::string>& all,const std::string& line){return std::find(all.begin(),all.end(),line)!=all.end();}
std::vector<std::string> wire(const MenuPanel& p){
    const auto all=lines(encode_host_panel(p));
    require(!all.empty()&&all.size()<=14,"the host takes 14 rows");
    for(const auto& line:all)require(line.size()>1&&line.size()<=61&&std::string_view("HSTDW").find(line[0])!=std::string_view::npos,"wire row");
    return all;
}
void centre_page_checks(){
    CentreMenu menu;CentreView v{};v.available=v.parked=true;v.model=5;
    const auto press=[&](MenuKey key,bool shown=true){
        const auto change=menu.update(key,true,shown,v);
        if(change){require(change->model==5,"for the car driven");v.setup=change->setup;}
        return change.has_value();
    };
    require(!press(MenuKey::right),"a closed page takes no keys");
    menu.open();
    require(press(MenuKey::right)&&v.setup.front==36,"a percent at a time");
    for(int i=0;i<60;++i)press(MenuKey::left);
    require(v.setup.front==10,"not under 10");
    for(int i=0;i<60;++i)press(MenuKey::right);
    require(v.setup.front==50,"not over 50");
    require(press(MenuKey::reset_row)&&v.setup.front==35,"Del: the reference's 35");
    require(!press(MenuKey::right,false),"the page must be on screen");
    v.locked=true;require(!press(MenuKey::right),"not without the part");

    MenuPanel p{};p.centre.visible=true;auto& shown=p.centre.view;
    shown.available=shown.parked=true;shown.model=5;shown.own_front=40;shown.state=CentreState::applied;
    auto all=wire(p);
    require(all[0]=="HMOTORSPORT / 4WD SPLIT"&&has(all,"TYour split is in use")&&has(all,"SFront torque     < 35% >")&&
            has(all,"DFront 35, rear 65")&&has(all,"DCar's own: front 40, rear 60"),"the page says the split");
    shown.state=CentreState::not_four_wheel;require(has(wire(p),"WThis car is not four wheel drive"),"a two wheel drive car");
    shown.locked=true;require(has(wire(p),"WLocked: fit the Centre Differential in the shop"),"locked");
}
void gear_page_checks(){
    GearView v{};v.available=v.parked=v.applied=true;v.model=5;v.close=true;
    v.stock=box(4,1.0f);v.redline_rad=redline;v.wheel_radius=radius;
    GearSetup u{};require(close_setup(v.stock,redline,radius,u),"a box");v.setup=u;
    GearMenu menu;menu.open();
    for(const MenuKey key:{MenuKey::left,MenuKey::right,MenuKey::reset_row,MenuKey::reset_all})
        require(!menu.update(key,true,true,v),"a close box's gears are not changed");
    require(!menu.update(MenuKey::next,true,true,v)&&menu.panel().selected==1,"they can be looked through");
    MenuPanel p{};p.gears=menu.panel();
    const auto all=wire(p);
    require(has(all,"TReference close ratios are in use")&&has(all,"DA close-ratio box: its gears are not adjusted"),"it says so");
    // 733.0383 rad/s x 0.32 m / (1.0 x 3.9) = 60.15 m/s = 135 mph in top.
    require(std::any_of(all.begin(),all.end(),[](const std::string& l){return l.find("Final   3.900   max 135 mph")!=std::string::npos;}),
            "the car's most, beside the final gear");
    require(std::any_of(all.begin(),all.end(),[](const std::string& l){return l.find("2.235   60 mph")!=std::string::npos;}),
            "and each gear's speed");
}
}
int main(){
    ratio_checks();keeper_checks();garage_checks();shop_checks();centre_page_checks();gear_page_checks();
    std::cout<<"Drivetrain remainder tests passed: the reference's close ratios, the torque split's writer, the garage, shop and pages.\n";
}

// Expected values come from reference 1.00's suspension table and level rule as
// written in docs/SUSPENSION_RESEARCH.md (the level figures, the default-free
// whole number steps), its kits' figures over the reference's standard suspension, and the
// layout of the title's suspension step and wheel steering in the same file, not
// from the code under test.
#include "alignment.hpp"
#include "brake_menu.hpp"
#include "diff_menu.hpp"
#include "host_overlay_client.hpp"
#include "suspension_menu.hpp"
#include "suspension_step.hpp"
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
bool about(float a,float b,float within=0.001f){return std::abs(a-b)<within;}

void level_checks(){
    // Front, low speed, on compression: 34 to 44 over ten levels in whole steps.
    require(ref_level({34,44},1,10)==34&&ref_level({34,44},5,10)==38&&ref_level({34,44},10,10)==44,"damper levels");
    require(ref_level({80,250},4,7)==165&&ref_level({80,250},7,7)==250,"anti-roll levels");
    require(damper_factor(true,true,5)==1.f&&damper_factor(false,false,5)==1.f&&roll_factor(true,4)==1.f&&roll_factor(false,4)==1.f&&
            roll_factor(true,0)==1.f,"the neutral levels leave the car's own");
    // The mean of the two speeds: 34..44 and 66..96 against 38 and 79.
    require(about(damper_factor(true,true,10),(44.f/38.f+96.f/79.f)/2.f)&&about(damper_factor(true,true,1),(34.f/38.f+66.f/79.f)/2.f),"front compression");
    require(about(damper_factor(true,false,10),(72.f/62.f+150.f/124.f)/2.f),"front extension");
    // Rear: 30..42 and 56..89 against 35 and 70; 50..63 and 100..137 against 55 and 116.
    require(about(damper_factor(false,true,10),(42.f/35.f+89.f/70.f)/2.f)&&about(damper_factor(false,false,1),(50.f/55.f+100.f/116.f)/2.f),"rear");
    require(about(roll_factor(true,7),250.f/165.f)&&about(roll_factor(true,1),80.f/165.f)&&about(roll_factor(false,7),200.f/130.f),"anti-roll");
    require(damper_factor(true,true,0)==1.f&&damper_factor(true,true,11)==1.f&&roll_factor(true,8)==1.f,"not a level");
    // Level 2 is the bar the reference's table gives its stock muscle cars, 108 and 83.
    require(ref_level({80,250},2,7)==108&&ref_level({60,200},2,7)==83,"a stock muscle car's bar");
    // A figure is 98 N per metre. On a car without a bar the title moves
    // stiffness x spring rate x difference of compression, which is the reference's bar.
    require(about(tuned_roll(0.f,24700.f,true,2)*24700.f,108.f*98.f,0.5f)&&about(tuned_roll(0.f,26300.f,false,2)*26300.f,83.f*98.f,0.5f)&&
            about(tuned_roll(0.f,24700.f,true,7)*24700.f,250.f*98.f,0.5f),"the bar given to a car without one");
    require(tuned_roll(0.f,24700.f,true,0)==0.f&&tuned_roll(0.8f,24700.f,true,0)==0.8f&&tuned_roll(0.8f,24700.f,true,4)==0.8f,
            "the car's own, bar or none");
    require(about(tuned_roll(0.8f,24700.f,true,7),0.8f*250.f/165.f),"a car's own bar is scaled");
    require(tuned_roll(0.f,0.f,true,2)==0.f,"nothing without a spring rate to set it against");
}
void setup_checks(){
    AxleSuspension a{-50,200,1,10,7,0,0,93,174};
    require(unpack_strut_axle(pack_strut_axle(a))==a&&unpack_strut_axle(pack_strut_axle({}))==AxleSuspension{},"an axle survives the trip to the physics step");
    require(AxleSuspension{}.height==0&&AxleSuspension{}.spring==100&&AxleSuspension{}.compression==5&&AxleSuspension{}.roll==0,"the car's own");
    require(!valid_axle({55,100,5,5,4})&&!valid_axle({0,45,5,5,4})&&!valid_axle({0,100,11,5,4})&&!valid_axle({0,100,5,0,4})&&!valid_axle({0,100,5,5,8})&&!valid_axle({0,100,5,5,-1})&&valid_axle({0,100,5,5,0}),"limits");
    SuspensionSetup s{true,{-10,120,6,7,3},{15,80,4,3,6}};
    const SuspensionBook book{{0x48ae8b3ad2bcf538ULL,s},{5,{true,{},{}}}};
    require(read_suspension(write_suspension(book))==book,"book round trip");
    require(read_suspension("motorsport-suspension-v1\r\n")==SuspensionBook{},"an empty book");
    for(const char* bad:{"","motorsport-brakes-v1\n","motorsport-suspension-v1\n5 0 100 5 5 4 0 100 5 5\n",
                         "motorsport-suspension-v1\n5 0 100 5 5 4 0 100 5 5 4 4\n","motorsport-suspension-v1\n5 0 300 5 5 4 0 100 5 5 4\n",
                         "motorsport-suspension-v1\n0 0 100 5 5 4 0 100 5 5 4\n"})
        require(!read_suspension(bad),"a damaged book is refused whole");
    require(write_suspension({{7,{false,{},{}}}})=="motorsport-suspension-v1\n","the car's own is not kept");
    SuspensionSetup leaning{true,{},{}};leaning.front.camber=-4;leaning.rear.camber=10;
    require(about(float(-camber_max)*camber_step_angle,0.3f),"tops in is the parts' positive angle");
    require(write_suspension({{7,leaning}})=="motorsport-suspension-v1\n7 0 100 5 5 0 0 100 5 5 0 c -4 10\n","camber goes after the rest");
    require(read_suspension(write_suspension({{7,leaning}}))==SuspensionBook{{7,leaning}},"and comes back");
    for(const char* bad:{"motorsport-suspension-v1\n5 0 100 5 5 4 0 100 5 5 4 c 11 0\n","motorsport-suspension-v1\n5 0 100 5 5 4 0 100 5 5 4 c 1\n"})
        require(!read_suspension(bad),"a damaged camber is refused");
}
void force_checks(){
    // At the standing load the force is unchanged and the rate is the share of the title's.
    require(about(tuned_spring(4000.f,4000.f,1.5f),4000.f,0.01f)&&about(tuned_spring(4000.f,4000.f,0.5f),4000.f,0.01f),"the car keeps its height");
    const float stiffer=(tuned_spring(4040.f,4000.f,1.5f)-4000.f)/40.f,softer=(tuned_spring(4040.f,4000.f,0.5f)-4000.f)/40.f;
    require(about(stiffer,1.5f,0.01f)&&about(softer,0.5f,0.01f),"the rate there");
    require(tuned_spring(0.f,4000.f,2.f)==0.f&&tuned_spring(-5.f,4000.f,2.f)==0.f&&tuned_spring(3000.f,4000.f,1.f)==3000.f,"no new force");
    require(tuned_spring(6000.f,4000.f,2.f)>6000.f&&tuned_spring(2000.f,4000.f,2.f)<2000.f,"stiffer both ways");
    require(about(tuned_compression(0.1f,50),0.15f)&&about(tuned_compression(0.1f,-30),0.07f),"raising asks for the wheel further in");
    AxleSuspension a{};a.compression=10;a.extension=1;
    require(about(tuned_damper(100.f,0.3f,4000.f,true,a),100.f*(44.f/38.f+96.f/79.f)/2.f,0.01f),"a positive speed is compression");
    require(about(tuned_damper(-100.f,-0.3f,4000.f,true,a),-100.f*(54.f/62.f+104.f/124.f)/2.f,0.01f),"a negative one extension");
    a.extension=10;require(tuned_damper(-3900.f,-2.f,4000.f,true,a)==-4000.f,"the damper never pulls harder than the spring pushes");
    AxleSuspension kit{};kit.damp_compression=107;kit.damp_extension=106;
    require(about(tuned_damper(100.f,0.3f,4000.f,true,kit),107.f,0.01f)&&about(tuned_damper(-100.f,-0.3f,4000.f,true,kit),-106.f,0.01f),
            "a kit's damping on top");
    require(about(spring_rate_kgf_mm(9.80665f*300.f,0.1f),3.f),"300 kg on 100 mm is 3 kgf/mm");
}
template<class T> void put(std::vector<uint8_t>& block,size_t at,T value){std::memcpy(block.data()+at,&value,sizeof(value));}
uintptr_t address(const std::vector<uint8_t>& block){return reinterpret_cast<uintptr_t>(block.data());}
// A step's context with four wheels, each on its own strut.
struct Car {
    std::vector<uint8_t> context=std::vector<uint8_t>(0x20),vehicle=std::vector<uint8_t>(0x500),state=std::vector<uint8_t>(0x600);
    std::array<std::vector<uint8_t>,4> wheel,strut;
    Car(){
        put(context,0x8,address(vehicle));put(context,0x10,address(state));
        put(vehicle,0x60,4);put(vehicle,0x64,4);
        for(int i=0;i<4;++i){
            wheel[size_t(i)]=std::vector<uint8_t>(0x1400);strut[size_t(i)]=std::vector<uint8_t>(0x100);
            put(vehicle,0x2e8+size_t(i)*8,address(wheel[size_t(i)]));put(vehicle,0x398+size_t(i)*4,uint32_t(i));
            put(wheel[size_t(i)],0x11b4,i<2?1.4f:-1.4f);
            put(state,0x350+size_t(i)*0x28+0x8,address(strut[size_t(i)]));
            put(strut[size_t(i)],0x40,0.2f);put(strut[size_t(i)],0x44,0.05f);put(strut[size_t(i)],0x3c,0.1f);
        }
    }
};
void gather_checks(){
    Car car;StrutSet set;
    std::array<std::atomic<uintptr_t>,max_struts> wheels{};
    require(!gather_struts(address(car.context),wheels,set)&&!set.count,"nobody's wheels listed");
    for(int i=0;i<4;++i)wheels[size_t(i)].store(address(car.wheel[size_t(i)]));
    require(gather_struts(address(car.context),wheels,set)&&set.count==4,"the player's car");
    require(set.axle_of(address(car.strut[0]))==0&&set.axle_of(address(car.strut[3]))==1&&set.axle_of(16)==-1,"front and rear struts");
    require(set.axle_of_force(address(car.state)+0x350+0x20)==0&&set.axle_of_force(address(car.state)+0x350+2*0x28+0x20)==1&&
            set.axle_of_force(address(car.state))==-1,"by the force the anti-roll bar is given");
    Car other;require(!gather_struts(address(other.context),wheels,set)&&!set.count,"another car");
    put(car.vehicle,0x60,40);require(!gather_struts(address(car.context),wheels,set)&&!set.count,"not a strut count");
    put(car.vehicle,0x60,4);put(car.state,0x350+0x28+0x8,uintptr_t(0));require(!gather_struts(address(car.context),wheels,set),"a strut missing");
    require(!gather_struts(0,wheels,set)&&!gather_struts(16,wheels,set),"an unreadable context");
    // Toe-in of 0.5 degrees each: the left wheel points a touch right, the right
    // one a touch left.
    Car toed;toed.vehicle.resize(0x2000);put(toed.context,0x8,address(toed.vehicle));
    put(toed.vehicle,0x60,4);put(toed.vehicle,0x64,4);
    const float half=0.5f*3.14159265f/180.f;
    for(int i=0;i<4;++i){
        put(toed.vehicle,0x2e8+size_t(i)*8,address(toed.wheel[size_t(i)]));
        put(toed.wheel[size_t(i)],0x1200,i%2?0.8f:-0.8f);
        const float angle=i<2?(i%2?half:-half):0.f;
        put(toed.vehicle,0x1d70+size_t(i)*0x10,-std::sin(angle));put(toed.vehicle,0x1d70+size_t(i)*0x10+4,std::cos(angle));
    }
    std::array<float,2> degrees{};
    require(stepped_toe(address(toed.context),degrees)&&about(degrees[0],0.5f,0.001f)&&about(degrees[1],0.f,0.001f),"the toe the step holds");
    float load{},travel{};
    require(strut_load(address(car.strut[0]),1000.f,10.f,load,travel)&&about(load,2500.f,0.01f)&&travel==0.1f,"standing load: both weights, mass and gravity");
    require(!strut_load(0,1000.f,10.f,load,travel)&&!strut_load(address(car.strut[0]),0.f,10.f,load,travel),"nothing to stand on");
}
void menu_checks(){
    SuspensionView v{};v.available=true;v.parked=true;v.model=5;
    SuspensionMenu menu;
    const auto press=[&](MenuKey key,bool shown=true){
        const auto change=menu.update(key,true,shown,v);
        if(change){require(change->model==5,"for the car driven");v.setup=change->setup;}
        return change.has_value();
    };
    require(!press(MenuKey::right),"a closed page takes no keys");
    press(MenuKey::gears);require(menu.panel().visible&&suspension_cells==16,"the mode, two cells for each setting and the steering");
    require(!press(MenuKey::left)&&!press(MenuKey::right,false),"already the car's own, and not before it is on screen");
    // On the car's own the settings are there already: the cell four before the
    // first is the rear camber, and moving it makes the suspension custom.
    for(int i=0;i<4;++i)press(MenuKey::previous);
    require(!press(MenuKey::reset_row)&&!v.setup.custom,"nothing to reset on the car's own");
    require(press(MenuKey::left)&&v.setup.custom&&v.setup.rear.camber==-1&&v.setup.front.camber==0,"camber from the car's own");
    require(press(MenuKey::reset_all)&&v.setup==SuspensionSetup{},"back to the car's own");
    for(int i=0;i<4;++i)press(MenuKey::next);
    require(press(MenuKey::right)&&v.setup.custom,"custom by the mode row");
    press(MenuKey::next);require(press(MenuKey::right)&&v.setup.front.height==5&&v.setup.rear.height==0,"front ride height");
    press(MenuKey::next);require(press(MenuKey::left)&&v.setup.rear.height==-5,"rear ride height");
    press(MenuKey::next);require(press(MenuKey::right)&&v.setup.front.spring==105,"front spring in 5 percent steps");
    press(MenuKey::next);press(MenuKey::next);require(press(MenuKey::right)&&v.setup.front.compression==6,"front compression");
    for(int i=0;i<20;++i)press(MenuKey::right);
    require(v.setup.front.compression==10,"not above 10");
    require(press(MenuKey::reset_row)&&v.setup.front.compression==5&&v.setup.front.spring==105,"Del: the car's value for that cell");
    for(int i=0;i<4;++i)press(MenuKey::next);
    require(press(MenuKey::right)&&v.setup.front.roll==1,"front anti-roll is the ninth cell");
    require(press(MenuKey::left)&&v.setup.front.roll==0&&!press(MenuKey::left),"down to the car's own and no further");
    require(press(MenuKey::right),"and up again");
    // Toe, then the steering angle, are the last three cells.
    for(int i=0;i<4;++i)press(MenuKey::next);
    require(press(MenuKey::right)&&v.setup.front.toe==toe_step,"front toe-in in steps of 0.05 degrees");
    press(MenuKey::next);require(press(MenuKey::left)&&v.setup.rear.toe==-toe_step,"rear toe-out");
    press(MenuKey::next);require(press(MenuKey::left)&&v.setup.lock==-1,"a degree less steering");
    for(int i=0;i<20;++i)press(MenuKey::left);
    require(v.setup.lock==-lock_max,"not past the range");
    require(press(MenuKey::reset_row)&&v.setup.lock==0,"Del: the car's steering");
    v.alignment=false;require(!press(MenuKey::right),"nothing where toe and steering are not switched on");
    v.alignment=true;
    v.parked=false;require(!press(MenuKey::right),"not while moving");
    v.parked=true;require(press(MenuKey::reset_all)&&v.setup==SuspensionSetup{},"Ins: the car's own");
    press(MenuKey::back);require(!menu.panel().visible,"Backspace closes");
}
std::vector<std::string> lines(const std::string& text){
    std::vector<std::string> out;std::istringstream in(text);for(std::string line;std::getline(in,line);)out.push_back(line);return out;
}
bool has(const std::vector<std::string>& all,const std::string& line){return std::find(all.begin(),all.end(),line)!=all.end();}
void panel_checks(){
    MenuPanel p{};p.suspension.visible=true;p.suspension.selected=2;
    auto& v=p.suspension.view;v.available=true;v.parked=true;v.model=5;v.setup={true,{10,100,5,5,4},{-5,120,6,7,2}};
    v.own_front_rate=3.2f;v.own_rear_rate=2.9f;
    const auto check_wire=[&]{
        const auto all=lines(encode_host_panel(p));
        require(!all.empty()&&all.size()<=14,"the host takes 14 rows");
        for(const auto& line:all)require(line.size()>1&&line.size()<=61&&std::string_view("HSTDW").find(line[0])!=std::string_view::npos,"wire row");
        return all;
    };
    auto all=check_wire();
    require(all[0]=="HMOTORSPORT / SUSPENSION","title");
    require(has(all,"SRide height, mm         +10     [-5]"),"the picked cell is bracketed and its row lit");
    require(has(all,"TSpring rate, %          100     120 "),"the others are not");
    require(has(all,"Dmm above the car's own height"),"what the picked row means");
    p.suspension.selected=3;require(has(check_wire(),"DCar's own springs: front 3.2, rear 2.9 kgf/mm"),"Reference unit for the car's own");
    p.suspension.selected=2;
    require(has(all,"WYour settings are not in use yet"),"saved but not applied");
    v.applied=true;require(has(check_wire(),"TYour settings are in use"),"applied");
    p.suspension.selected=9;
    require(!has(check_wire(),"DCar has no anti-roll bar; the reference's muscle cars run 2"),"said only of a car without one");
    v.no_bar=true;require(has(check_wire(),"DCar has no anti-roll bar; the reference's muscle cars run 2"),"a car without a bar");
    v.setup.front.roll=0;require(has(check_wire(),"SAnti-roll bar         [none]      2 "),"its own bar is none");
    v.no_bar=false;require(has(check_wire(),"SAnti-roll bar          [own]      2 "),"a car with a bar keeps its own");
    v.setup.front.toe=10;v.setup.rear.toe=-25;v.setup.lock=3;v.own_lock_degrees=43.f;
    p.suspension.selected=lock_cell;
    all=check_wire();
    require(has(all,"TToe, degrees          +0.10   -0.25 ")&&has(all,"SMax steering angle      [+3]")&&
            has(all,"DCar's own 43 degrees; with yours 46"),"toe in degrees, the steering beside the car's own");
    p.suspension.selected=2;
    v.parked=false;require(has(check_wire(),"WPark to change"),"moving");
    v.parked=true;v.setup={};p.suspension.selected=0;
    all=check_wire();
    require(has(all,"DThe car's own suspension")&&has(all,"TCamber, steps           own     own "),"nothing set, and camber still listed");
    // The smaller kits: what they do not open reads as a dash.
    v.kit={};v.kit.kind=SuspensionKind::sports;v.applied=true;
    all=check_wire();
    require(has(all,"TReference sports suspension is in use")&&has(all,"SSuspension           sports kit")&&
            has(all,"TRide height, mm           -       - "),"the sports kit has nothing to set");
    v.kit.kind=SuspensionKind::height;v.kit.height_low=-10;v.kit.height_high=35;v.kit.spring_low=85;v.kit.spring_high=115;v.kit.camber=5;
    v.setup.custom=true;v.setup.front.compression=4;v.applied=false;
    all=check_wire();
    require(has(all,"TDamper, compression       1       2 ")&&has(all,"TAnti-roll bar             -       - ")&&
            has(all,"TToe, degrees              -       - "),"three damper levels; bars and toe fixed");
    v.available=false;require(has(check_wire(),"DWaiting for the wheels of the car you are driving"),"no car");
}
// The reference's two kits as ref_parts.py writes them from the reference's table.
constexpr const char* kit_file="motorsport-ref-suspension-v1\n# kit height spring damping ranges\n"
    "sports -25 151 151 107 110 109 106 0 0 100 100 100 100 0\n"
    "height -25 151 151 107 110 109 106 -10 35 85 115 93 108 5\n";
void kit_checks(){
    const auto kits=read_suspension_kits(kit_file);
    require(kits&&kits->size()==2,"both kits read");
    const auto& sports=kits->at("sports");const auto& height=kits->at("height");
    require(sports.kind==SuspensionKind::sports&&height.kind==SuspensionKind::height&&height.camber==5&&height.height_high==35,"figures");
    for(const char* bad:{"","motorsport-ref-weight-v1\n","motorsport-ref-suspension-v1\nrace -25 151 151 107 110 109 106 0 0 100 100 100 100 0\n",
                         "motorsport-ref-suspension-v1\nsports -25 151\n","motorsport-ref-suspension-v1\nsports -25 900 151 107 110 109 106 0 0 100 100 100 100 0\n",
                         "motorsport-ref-suspension-v1\nheight -25 151 151 107 110 109 106 -10 35 85 115 93 108 50\n"})
        require(!read_suspension_kits(bad),"a damaged file is refused");
    for(int i=0;i<suspension_fields;++i){
        require(!kit_opens(SuspensionKind::sports,i)&&!kit_opens(SuspensionKind::none,i)&&kit_opens(SuspensionKind::full,i),"sports nothing, full all");
        require(kit_opens(SuspensionKind::height,i)==(i!=roll_field&&i!=toe_field),"height-adjustable: not bars or toe");
    }
    SuspensionSetup sheet{true,{-45,200,4,7,3,-10,20},{30,60,10,1,0,8,0},4};
    // The sports kit: the reference's own figures, whatever the sheet says.
    auto s=effective_suspension(sports,sheet);
    require(s.custom&&s.front.height==-25&&s.rear.height==-25&&s.front.spring==151&&s.rear.spring==151,"lower and stiffer");
    require(s.front.damp_compression==107&&s.rear.damp_compression==110&&s.front.damp_extension==109&&s.rear.damp_extension==106,"Reference damping");
    require(s.front.roll==0&&s.front.camber==0&&s.front.toe==0&&s.lock==0&&s.front.compression==5,"nothing else");
    require(effective_suspension(sports,{}).custom,"fitting it is enough");
    // The height-adjustable kit: within its ranges, on the reference's baseline.
    s=effective_suspension(height,sheet);
    require(s.front.height==-35&&s.rear.height==5,"-45 is past -10 from the kit's, 30 within");
    require(s.front.spring==174&&s.rear.spring==128,"115 and 85 percent of 151");
    require(s.front.damp_compression==100&&s.front.damp_extension==118&&s.rear.damp_compression==119&&s.rear.damp_extension==99,
            "level 1 is 93 percent of the kit's, level 3 108; past them the nearest");
    require(s.front.camber==-5&&s.rear.camber==5&&s.front.roll==0&&s.front.toe==0&&s.lock==0,"camber to five steps, nothing it lacks");
    // The full kit: the car's own, as before the kits.
    require(effective_suspension(full_kit(),sheet)==sheet&&!effective_suspension(full_kit(),{}).custom,"the full kit is the sheet");
    require(effective_suspension({},sheet)==SuspensionSetup{},"no kit, the car's own");
    // A change on the smaller kit leaves the sheet's other values for a larger one.
    auto changed=on_kit(height,sheet);changed.front.height=-5;
    const auto merged=merge_suspension(height,sheet,changed);
    require(merged.front.height==-5&&merged.front.spring==200&&merged.rear.spring==60&&merged.front.toe==20&&merged.lock==4&&
            merged.front.roll==3&&merged.front.camber==-10,"only what was changed is written");
    require(merge_suspension(height,sheet,{})==SuspensionSetup{},"Ins clears the sheet");
}
void toe_book_checks(){
    SuspensionSetup s{true,{},{}};s.front.toe=-10;s.rear.toe=15;s.lock=-4;s.front.camber=2;
    const SuspensionBook book{{7,s}};
    require(write_suspension(book)=="motorsport-suspension-v1\n7 0 100 5 5 0 0 100 5 5 0 c 2 0 t -10 15 l -4\n","toe and steering after camber");
    require(read_suspension(write_suspension(book))==book,"and come back");
    for(const char* bad:{"motorsport-suspension-v1\n5 0 100 5 5 4 0 100 5 5 4 t 101 0\n","motorsport-suspension-v1\n5 0 100 5 5 4 0 100 5 5 4 l 11\n",
                         "motorsport-suspension-v1\n5 0 100 5 5 4 0 100 5 5 4 l 1 t 1 1\n"})
        require(!read_suspension(bad),"a damaged toe or steering is refused");
}
// Four wheels in a wheel list, as the title keeps them.
struct Wheels {
    std::vector<uint8_t> component=std::vector<uint8_t>(0x100),list=std::vector<uint8_t>(0x40);
    std::array<std::vector<uint8_t>,4> wheel;
    Wheels(){
        put(component,0x94,uint32_t(4));put(component,0x98,address(list));
        put(handling,0x8,0.76f);
        for(int i=0;i<4;++i){
            wheel[size_t(i)]=std::vector<uint8_t>(0x1400);put(list,size_t(i)*8,address(wheel[size_t(i)]));
            // Front left, front right, rear left, rear right: x is to the right.
            put(wheel[size_t(i)],0x1200,i%2?0.8f:-0.8f);put(wheel[size_t(i)],0x11b4,i<2?1.f:-1.f);
            put(wheel[size_t(i)],0x1198,uint64_t(i<2?8:0));put(wheel[size_t(i)],0x1300,1.f);
            put(wheel[size_t(i)],0x1170,address(handling));
        }
    }
    std::vector<uint8_t> handling=std::vector<uint8_t>(0x100);
    float at(int i,size_t offset) const {float v{};std::memcpy(&v,wheel[size_t(i)].data()+offset,4);return v;}
};
struct Plain {
    bool read(uintptr_t at,void* out,size_t size) const {if(at<0x10000)return false;std::memcpy(out,reinterpret_cast<const void*>(at),size);return true;}
    bool write(uintptr_t at,const void* from,size_t size) const {std::memcpy(reinterpret_cast<void*>(at),from,size);return true;}
};
void alignment_checks(){
    const float degree=3.14159265f/180.f;
    // A full input turns a wheel lock x (0.75 m + 0.25): three degrees more of a
    // 0.76 rad lock is m 1 + 3 degrees / (0.75 x 0.76).
    const float three=1.f+3.f*degree/(0.75f*0.76f);
    require(about(wanted_ratio(1.f,0.76f,3),three,0.0001f)&&about(full_angle(0.76f,three),0.76f+3.f*degree,0.0001f),"three degrees more at full input");
    require(about(wanted_ratio(-1.f,0.76f,-2),-(1.f-2.f*degree/(0.75f*0.76f)),0.0001f),"two less, the sign kept");
    require(wanted_ratio(1.f,0.76f,0)==1.f&&wanted_ratio(0.f,0.76f,5)==0.f&&wanted_ratio(1.f,0.f,5)==1.f,"nothing asked, or nothing to scale");
    require(about(wanted_toe(0.f,0.8f,100),degree,0.00001f)&&about(wanted_toe(0.f,-0.8f,100),-degree,0.00001f),"toe-in turns each wheel inward");
    require(wanted_toe(0.1f,0.f,50)==0.1f,"a wheel on the centre line has no toe");
    Wheels car;Plain memory;AlignmentKeeper keeper;
    const uintptr_t component=address(car.component);
    require(keeper.apply(memory,component,{20,-10,3},false)&&!keeper.holding()&&car.at(0,0x1304)==0.f,"looking writes nothing");
    require(about(keeper.own_front_degrees(),0.76f/degree,0.01f),"the car's own full angle is its lock");
    require(keeper.apply(memory,component,{20,-10,3},true)&&keeper.holding(),"written");
    require(about(car.at(0,0x1304),-0.2f*degree,0.00001f)&&about(car.at(1,0x1304),0.2f*degree,0.00001f),"front toe-in");
    require(about(car.at(2,0x1304),0.1f*degree,0.00001f)&&about(car.at(3,0x1304),-0.1f*degree,0.00001f),"rear toe-out");
    require(about(car.at(0,0x1300),three,0.0001f)&&about(car.at(1,0x1300),car.at(0,0x1300),0.000001f)&&car.at(2,0x1300)==1.f,
            "the front steering only");
    const float written=car.at(0,0x1300);const auto writes=keeper.writes();
    require(keeper.apply(memory,component,{20,-10,3},true)&&car.at(0,0x1300)==written&&keeper.writes()==writes,"once, not added again");
    // The title gives a wheel its figure afresh: that is its own from then.
    put(car.wheel[0],0x1300,0.9f);
    require(keeper.apply(memory,component,{20,-10,3},true)&&about(car.at(0,0x1300),0.9f+3.f*degree/(0.75f*0.76f),0.0001f),"taken as its own");
    keeper.restore(memory);
    require(car.at(0,0x1300)==0.9f&&car.at(1,0x1300)==1.f&&car.at(0,0x1304)==0.f&&car.at(3,0x1304)==0.f&&!keeper.holding(),"all back");
    // A wheel the list no longer names is not written again.
    require(keeper.apply(memory,component,{20,0,0},true),"set again");
    const float left=car.at(0,0x1304);put(car.component,0x94,uint32_t(1));put(car.list,0,address(car.wheel[3]));
    keeper.restore(memory);
    require(car.at(0,0x1304)==left&&!keeper.holding(),"a wheel gone from the car is left alone");
    require(!keeper.apply(memory,0,{20,0,0},true)&&!keeper.apply(memory,16,{20,0,0},true),"an unreadable list");
}
void trace_checks(){
    std::ostringstream row;suspension_trace_row(row,{});
    const auto header=std::string(suspension_trace_header()),line=row.str();
    require(std::count(header.begin(),header.end(),',')==std::count(line.begin(),line.end(),','),"a column for every value");
}
}
int main(){
    level_checks();setup_checks();force_checks();gather_checks();menu_checks();panel_checks();kit_checks();toe_book_checks();
    alignment_checks();trace_checks();
    std::cout<<"Suspension tests passed: reference levels and kits, saved setups, spring and damper figures, strut reads, toe and steering, menu, pages and trace.\n";
}

// Expected values come from the reference's tyre compound table as written in
// docs/TYRE_RESEARCH.md (grip 100 to 180 in steps of 10, longitudinal curves at
// 95% and the lateral one at 100%) and from how the title's grip routine builds
// its figures, written in the same file, not from the code under test.
#include "host_overlay_client.hpp"
#include "tyre_menu.hpp"
#include "tyre_step.hpp"
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <sstream>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool about(float a,float b){return std::abs(a-b)<0.001f;}

void grade_checks(){
    const char* names[]={"Comfort Hard","Comfort Medium","Comfort Soft","Sports Hard","Sports Medium","Sports Soft",
                         "Racing Hard","Racing Medium","Racing Soft"};
    require(tyre_grades==11&&tyre_grade_table[0].level==0,"eleven grades and the car's own");
    // The reference's Super Softs: 155 and 185, the whole of it braking and driving too.
    require(tyre_grade_table[sports_super_soft].level==155&&tyre_grade_table[racing_super_soft].level==185&&
            grade_longitudinal_share(racing_super_soft)==1.f&&grade_longitudinal_share(sports_super_soft)==1.f&&
            grade_longitudinal_share(9)==ref_longitudinal,"the Super Softs");
    for(int i=0;i<9;++i)
        require(std::string_view(tyre_grade_table[size_t(i+1)].name)==names[i]&&tyre_grade_table[size_t(i+1)].level==100+10*i,
                "Reference order and grip levels");
    const TyreSetup s{9,1};
    require(unpack_tyres(pack_tyres(s))==s&&unpack_tyres(pack_tyres({}))==TyreSetup{},"the setup survives the trip to the physics step");
    require(!valid_tyres({12,0})&&!valid_tyres({0,-1}),"only known grades");
    // The pages step by grip: Sports Soft, Sports Super Soft, Racing Hard.
    require(next_grade(0xffe,6,1)==sports_super_soft&&next_grade(0xffe,sports_super_soft,1)==7&&
            next_grade(0xffe,racing_super_soft,1)==racing_super_soft&&next_grade(0xffe,7,-1)==sports_super_soft&&
            next_grade((1u<<9),0,1)==9,"in order, and only owned grades");
}
void book_checks(){
    TyreBook book{{0x48ae8b3ad2bcf538ULL,{4,6}},{5,{0,9}}};
    require(read_tyres(write_tyres(book))==book,"book round trip");
    require(read_tyres("motorsport-tyres-v1\r\n")==TyreBook{},"an empty book");
    for(const char* bad:{"","motorsport-diff-v1\n","motorsport-tyres-v1\n5 12 1\n","motorsport-tyres-v1\n5 -1 1\n",
                         "motorsport-tyres-v1\n5 1\n","motorsport-tyres-v1\n5 1 1 1\n","motorsport-tyres-v1\n0 1 1\n",
                         "motorsport-tyres-v1\n5 1 1\n5 2 2\n"})
        require(!read_tyres(bad),"a damaged book is refused whole");
}
template<class T> void put(std::vector<uint8_t>& block,size_t at,T value){std::memcpy(block.data()+at,&value,sizeof(value));}
uintptr_t address(const std::vector<uint8_t>& block){return reinterpret_cast<uintptr_t>(block.data());}
// A tyre and its wheel data at the offsets the title's grip routine reads, and
// what that routine writes for them: peak and sliding friction, cornering then
// longitudinal, each the car's figure times the surface's factor for that
// direction and whatever else applies.
struct Wheel {
    std::vector<uint8_t> tyre=std::vector<uint8_t>(0x120),data=std::vector<uint8_t>(0x30),other=std::vector<uint8_t>(8);
    float peak[2]{},slide[2]{};
    Wheel(){
        put(tyre,0x8,address(data));
        put(tyre,0x20,1.1f);put(tyre,0x24,1.0f);put(tyre,0x28,0.9f);put(tyre,0x2c,1.2f);put(tyre,0x100,1.f);
        put(data,0x10,2.0f);put(data,0x14,1.5f);put(data,0x18,1.0f);put(data,0x1c,0.8f);
        write();
    }
    // Surface 1 cornering and 0.8 longitudinally; load and pedals 0.9.
    void write(float mu=2.0f){
        constexpr float rest=0.9f;
        peak[0]=mu*1.1f*(1.2f*0.8f)*1.0f*rest;peak[1]=mu*1.1f*(0.9f*1.0f)*0.8f*rest;
        slide[0]=1.5f*1.0f*(1.2f*0.8f)*1.0f*rest;slide[1]=1.5f*1.0f*(0.9f*1.0f)*0.8f*rest;
    }
};
void apply_checks(){
    Wheel w;TyreApplied done{};
    TyreCar car{};
    require(tyre_car(address(w.tyre),car)&&about(car.cornering,2.112f)&&about(car.longitudinal,1.98f),"the car's own figures");
    const float own_peak=w.peak[0],own_slide=w.slide[1];
    require(tyre_apply(address(w.tyre),0,w.peak,w.slide,done)&&!done.replaced&&w.peak[0]==own_peak&&w.slide[1]==own_slide,
            "the car's own tyres: read, not written");
    // Sports Hard is 1.30 cornering and 95% of it, 1.235, longitudinally.
    const float peak_share=w.slide[0]/w.peak[0],long_share=w.slide[1]/w.peak[1];
    done={};
    require(tyre_apply(address(w.tyre),4,w.peak,w.slide,done)&&done.replaced,"a grade is applied");
    require(about(w.peak[0],1.30f*1.0f*0.9f),"cornering: the reference's figure times the title's factors");
    require(about(w.peak[1],1.235f*0.8f*0.9f),"braking and drive, on a surface that gives less that way");
    require(about(w.slide[0]/w.peak[0],peak_share)&&about(w.slide[1]/w.peak[1],long_share),"sliding stays the same share of peak");
    w.write();require(tyre_apply(address(w.tyre),1,w.peak,w.slide,done)&&about(w.peak[0],1.00f*0.9f)&&about(w.peak[1],0.95f*0.8f*0.9f),"Comfort Hard is 1.00");
    w.write();require(tyre_apply(address(w.tyre),9,w.peak,w.slide,done)&&about(w.peak[0],1.80f*0.9f),"Racing Soft is 1.80");
    // A figure the title sets on the tyre itself stands in for the wheel data's.
    put(w.tyre,0x10,address(w.other));put(w.other,0,3.0f);w.write(3.0f);
    require(tyre_apply(address(w.tyre),4,w.peak,w.slide,done)&&about(w.peak[0],1.30f*0.9f),"the tyre's own figure is the one replaced");
    put(w.other,0,0.f);w.write();
    require(tyre_apply(address(w.tyre),4,w.peak,w.slide,done)&&about(w.peak[0],1.30f*0.9f),"nothing set on the tyre: the wheel data's");
    put(w.tyre,0x10,uintptr_t(0));

    w.write();
    const auto untouched=[&w,own_peak,own_slide]{return w.peak[0]==own_peak&&w.slide[1]==own_slide;};
    put(w.data,0x10,0.f);require(!tyre_apply(address(w.tyre),4,w.peak,w.slide,done)&&untouched(),"no grip to scale from");
    put(w.data,0x10,std::numeric_limits<float>::quiet_NaN());require(!tyre_apply(address(w.tyre),4,w.peak,w.slide,done)&&untouched(),"not a number");
    put(w.data,0x10,100.f);require(!tyre_apply(address(w.tyre),4,w.peak,w.slide,done)&&untouched(),"not a friction figure");
    put(w.data,0x10,2.0f);
    require(!tyre_apply(address(w.tyre),12,w.peak,w.slide,done)&&untouched(),"an unknown grade");
    require(!tyre_apply(16,4,w.peak,w.slide,done)&&untouched(),"an unreadable tyre is left alone");
    put(w.tyre,0x8,uintptr_t(0));require(!tyre_apply(address(w.tyre),4,w.peak,w.slide,done)&&untouched(),"no tyre data");
}
void slot_checks(){
    std::array<std::atomic<uintptr_t>,max_tyres> slots{};
    slots[0].store(0x1000u|1u);slots[1].store(0x2000u);
    require(tyre_axle(slots,0x1000)==0&&tyre_axle(slots,0x2000)==1,"front and rear of the player's car");
    require(tyre_axle(slots,0x3000)==-1&&tyre_axle(slots,0)==-1,"anyone else's");
}
void menu_checks(){
    TyreView v{};v.available=true;v.parked=true;v.model=5;
    TyreMenu menu;
    const auto press=[&](MenuKey key,bool shown=true){
        const auto change=menu.update(key,true,shown,v);
        if(change){require(change->model==5,"the change names the car");v.setup=change->setup;}
        return change.has_value();
    };
    require(!press(MenuKey::right)&&!menu.panel().visible,"closed");
    press(MenuKey::gears);require(menu.panel().visible,"open");
    require(press(MenuKey::right)&&v.setup==TyreSetup{1,1},"the first row moves both, from the car's own to Comfort Hard");
    require(press(MenuKey::right)&&v.setup==TyreSetup{2,2},"and on to Comfort Medium");
    press(MenuKey::next);require(press(MenuKey::right)&&v.setup==TyreSetup{3,2},"front alone");
    press(MenuKey::next);require(press(MenuKey::left)&&v.setup==TyreSetup{3,1},"rear alone");
    press(MenuKey::next);require(press(MenuKey::right)&&v.setup==TyreSetup{4,4},"both again, from the front's");
    v.setup={racing_super_soft,racing_super_soft};require(!press(MenuKey::right),"nothing past Racing Super Soft");
    v.setup={0,0};require(!press(MenuKey::left),"nothing before the car's own");
    v.setup={5,7};press(MenuKey::next);require(press(MenuKey::reset_row)&&v.setup==TyreSetup{0,7},"Del gives the front back");
    v.setup={5,7};require(press(MenuKey::reset_all)&&v.setup==TyreSetup{},"Ins gives both back");
    v.parked=false;require(!press(MenuKey::right),"park to change");
    v.parked=true;require(!press(MenuKey::right,false),"not before the page is on screen");
    const auto revision=menu.panel().revision;
    require((revision&tyre_revisions)&&!(revision&(gear_revisions|diff_revisions)),"revisions of its own");
    press(MenuKey::back);require(!menu.panel().visible,"Backspace closes");
    press(MenuKey::gears);menu.update(MenuKey::none,false,true,v);require(!menu.panel().visible,"losing focus closes");
}
std::vector<std::string> lines(const std::string& text){
    std::vector<std::string> out;std::istringstream in(text);for(std::string line;std::getline(in,line);)out.push_back(line);return out;
}
bool has(const std::vector<std::string>& all,const std::string& line){return std::find(all.begin(),all.end(),line)!=all.end();}
void panel_checks(){
    MenuPanel p{};p.tyres.visible=true;p.tyres.selected=1;
    auto& v=p.tyres.view;v.available=true;v.parked=true;v.model=5;v.own_front=2.75f;v.own_rear=2.6f;v.long_front=1.77f;v.long_rear=1.7f;v.setup={4,6};
    const auto check_wire=[&]{
        const auto all=lines(encode_host_panel(p));
        require(!all.empty()&&all.size()<=14,"the host takes 14 rows");
        for(const auto& line:all)require(line.size()>1&&line.size()<=61&&std::string_view("HSTDW").find(line[0])!=std::string_view::npos,"wire row");
        return all;
    };
    auto all=check_wire();
    require(all[0]=="HMOTORSPORT / TYRES","title");
    require(has(all,"TBoth   front and rear differ")&&has(all,"SFront  Sports Hard       grip 1.30")&&has(all,"TRear   Sports Soft       grip 1.50"),"the three rows");
    require(has(all,"DCar's own, front: corners 2.75, brakes 1.77")&&has(all,"DCar's own, rear:  corners 2.60, brakes 1.70"),"what the car has without a grade");
    require(has(all,"WYour tyres are not in use yet"),"saved but not applied");
    v.applied=true;require(has(check_wire(),"TYour tyres are in use"),"applied");
    v.parked=false;require(has(check_wire(),"WPark to change"),"moving");
    v.parked=true;v.setup={0,0};p.tyres.selected=0;
    all=check_wire();require(has(all,"SBoth   car's own")&&has(all,"TFront  car's own         grip 2.75")&&has(all,"DThe car's own tyres"),"nothing set");
    v.available=false;require(has(check_wire(),"DWaiting for the wheels of the car you are driving"),"no car");
}
void trace_checks(){
    std::ostringstream row;tyre_trace_row(row,{});
    const auto header=std::string(tyre_trace_header()),line=row.str();
    require(std::count(header.begin(),header.end(),',')==std::count(line.begin(),line.end(),','),"a column for every value");
}
}
int main(){
    grade_checks();book_checks();apply_checks();slot_checks();menu_checks();panel_checks();trace_checks();
    std::cout<<"Tyre tests passed: reference grades, saved setups, grip set on the player's tyres only, menu, pages and trace.\n";
}

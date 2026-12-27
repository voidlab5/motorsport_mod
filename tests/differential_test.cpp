// Expected values come from the reference's rule as written in docs/REFERENCE_BEHAVIOUR.md
// (the larger of initial torque x 9.8 and sensitivity x |input torque|) and the
// layout in docs/DIFFERENTIAL_RESEARCH.md, not from the code under test.
#include "call_patch.hpp"
#include "diff_menu.hpp"
#include "differential_step.hpp"
#include "host_overlay_client.hpp"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <thread>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool about(float a,float b){return std::abs(a-b)<0.01f;}

void rule_checks(){
    const AxleSetup a{true,10,40,20};
    require(about(ref_lock_limit(a,0.f),98.f),"no input leaves the initial torque, 10 kgf.m");
    require(about(ref_lock_limit(a,1000.f),400.f),"driving uses the acceleration sensitivity");
    require(about(ref_lock_limit(a,-1000.f),200.f),"engine braking uses the braking sensitivity");
    require(about(ref_lock_limit(a,100.f),98.f),"the larger term, not the sum");
    require(about(ref_lock_limit({true,0,0,0},5000.f),0.f),"all zero is an open differential");
    const DiffSetup s{{true,60,0,33},{false,0,60,60}};
    require(unpack_setup(pack_setup(s))==s,"the setup survives the trip to the physics step");
    require(unpack_setup(pack_setup({}))==DiffSetup{},"and the default does");
}
void book_checks(){
    DiffBook book{{0x81c17fd1616d25f4ULL,{{true,10,40,20},{false,10,40,20}}},{5,{{false,10,40,20},{true,0,60,5}}}};
    const auto text=write_diffs(book);
    require(read_diffs(text)==book,"book round trip");
    require(read_diffs("motorsport-diff-v1\r\n")==DiffBook{},"an empty book");
    for(const char* bad:{"","motorsport-gears-v1\n",
                         "motorsport-diff-v1\n5 1 61 40 20 0 10 40 20\n","motorsport-diff-v1\n5 1 -1 40 20 0 10 40 20\n",
                         "motorsport-diff-v1\n5 2 10 40 20 0 10 40 20\n","motorsport-diff-v1\n5 1 10 40 20 0 10 40\n",
                         "motorsport-diff-v1\n5 1 10 40 20 0 10 40 20 7\n","motorsport-diff-v1\n0 1 10 40 20 0 10 40 20\n",
                         "motorsport-diff-v1\n5 1 10 40 20 0 10 40 20\n5 1 10 40 20 0 10 40 20\n"})
        require(!read_diffs(bad),"a damaged book is refused whole");
}
template<class T> void put(std::vector<uint8_t>& block,size_t at,T value){std::memcpy(block.data()+at,&value,sizeof(value));}
uintptr_t address(const std::vector<uint8_t>& block){return reinterpret_cast<uintptr_t>(block.data());}
// A step context, its state and the player's gearbox, at the documented offsets.
struct Car {
    std::vector<uint8_t> ctx=std::vector<uint8_t>(0x20),state=std::vector<uint8_t>(0x1200),gearbox=std::vector<uint8_t>(0x100);
    Car(){put(ctx,0x10,address(state));put(state,0x2a8,address(gearbox));put(gearbox,0xd4,int(3));ratio(8.f);}
    void ratio(float v){put(gearbox,0x84,v);}
    void record(int i,uint32_t group,uint32_t side,float speed,float predicted,float drive){
        const size_t at=0x6d0+size_t(i)*0x70;
        put(state,at+0x14,speed);put(state,at+0x18,predicted);put(state,at+0x24,group);put(state,at+0x28,side);put(state,at+0x2c,drive);
    }
};
void apply_checks(){
    Car car;
    const DiffSetup setup{{false,10,40,20},{true,10,40,20}};
    const auto run=[&](float wheel_torque,uint32_t axle,uintptr_t gearbox,float& out){
        DiffApplied done{};
        return diff_apply(address(car.ctx),gearbox,setup,wheel_torque,axle,&out,done);
    };
    float out=7.f;
    require(run(1000.f,1,address(car.gearbox),out)&&about(out,400.f),"the player's custom axle gets the reference's limit");
    out=7.f;require(run(-1000.f,1,address(car.gearbox),out)&&about(out,200.f),"engine braking");
    out=7.f;require(run(1000.f,0,address(car.gearbox),out)&&out==7.f,"an axle left as the car's own keeps the title's limit");
    out=7.f;require(!run(1000.f,2,address(car.gearbox),out)&&out==7.f,"the centre is never touched");
    out=7.f;require(!run(1000.f,1,address(car.gearbox)+8,out)&&out==7.f,"another car is never touched");
    out=7.f;require(!run(1000.f,1,0,out)&&out==7.f,"no car chosen");
    // Reverse: the ratio is negative and driving backwards gives the wheels a
    // negative torque, which reference still counts as driving.
    car.ratio(-8.f);
    out=7.f;require(run(-1000.f,1,address(car.gearbox),out)&&about(out,400.f),"reverse, driving");
    out=7.f;require(run(1000.f,1,address(car.gearbox),out)&&about(out,200.f),"reverse, engine braking");
    put(car.gearbox,0xd4,int(0));
    out=7.f;require(run(1000.f,1,address(car.gearbox),out)&&about(out,400.f),"the ratio is ignored while the title ignores it");
    DiffApplied done{};
    require(!diff_apply(16,address(car.gearbox),setup,1.f,1,&out,done),"an unreadable step is left alone");
}
// The title's check of a locked axle lets go when the torque exceeds the limit,
// so a limit of nothing lets go under any torque.
void release_checks(){
    Car car;
    std::vector<uint8_t> vehicle(0x80),handling(0x100);
    put(car.ctx,0x8,address(vehicle));put(vehicle,0x38,address(handling));
    const DiffSetup setup{{false,10,40,20},{true,10,40,20}};
    const auto run=[&](uint32_t axle,uintptr_t gearbox,float& out){out=900.f;return diff_release(address(car.ctx),gearbox,setup,axle,&out);};
    float out{};
    require(run(1,address(car.gearbox),out)&&out==0.f,"the player's custom axle lets go");
    require(!run(0,address(car.gearbox),out)&&out==900.f,"an axle left as the car's own holds as before");
    require(!run(2,address(car.gearbox),out)&&out==900.f,"the centre is never touched");
    require(!run(1,address(car.gearbox)+8,out)&&out==900.f,"another car is never touched");
    put(handling,0x80+0x18,uint8_t(1));
    require(!run(1,address(car.gearbox),out)&&out==900.f,"an axle the car's data locks stays locked");
    put(handling,0x80+0x18,uint8_t(0));put(handling,0x80,uint8_t(1));
    require(run(1,address(car.gearbox),out)&&out==0.f,"the front's lock says nothing about the rear");
    put(car.state,0x1070+0x34+0x33,uint8_t(1));
    require(!run(1,address(car.gearbox),out)&&out==900.f,"the title's other unlimited mode is left alone");
    put(car.state,0x1070+0x34+0x33,uint8_t(0));put(car.ctx,0x8,uintptr_t(16));
    require(!run(1,address(car.gearbox),out)&&out==900.f,"an unreadable car is left alone");
}
void read_checks(){
    Car car;put(car.state,0x6c4,uint32_t(4));
    car.record(0,0xffffffffu,0xffffffffu,1,1,0);car.record(1,0xffffffffu,0xffffffffu,1,1,0);
    car.record(2,1,0,10.f,11.f,300.f);car.record(3,1,1,12.f,13.f,300.f);
    put(car.state,0x1070+0x34+0x18,25.f);put(car.state,0x1070+0x34+0x1c,-25.f);
    DiffSample s{};
    require(diff_axle_read(address(car.state),1,s),"a driven axle");
    require(s.speed[0]==10.f&&s.speed[1]==12.f&&s.predicted[1]==13.f&&s.drive[0]==300.f&&s.moved[0]==25.f&&s.moved[1]==-25.f,"its figures, left then right");
    require(!diff_axle_read(address(car.state),0,s),"no records on the front");
    car.record(3,1,0,12.f,13.f,300.f);require(!diff_axle_read(address(car.state),1,s),"two records on one side");
    put(car.state,0x6c4,uint32_t(3));require(!diff_axle_read(address(car.state),1,s),"a locked axle has one record");
    std::ostringstream row;diff_trace_row(row,s);
    const auto header=std::string(diff_trace_header()),line=row.str();
    require(std::count(header.begin(),header.end(),',')==std::count(line.begin(),line.end(),','),"a column for every value");
}
void menu_checks(){
    DiffView v{};v.available=true;v.parked=true;v.rear_driven=true;v.model=5;
    DiffMenu menu;
    const auto press=[&](MenuKey key,bool shown=true){
        const auto change=menu.update(key,true,shown,v);
        if(change){require(change->model==5,"the change names the car");v.setup=change->setup;}
        return change.has_value();
    };
    require(!press(MenuKey::right)&&!menu.panel().visible,"closed");
    press(MenuKey::gears);require(menu.panel().visible,"open");
    std::array<DiffRow,8> rows{};
    require(diff_rows(v,rows)==1&&rows[0].axle==1,"rear drive: one row until custom");
    require(press(MenuKey::right)&&v.setup.rear.custom&&v.setup.rear.initial==10&&v.setup.rear.accel==40&&v.setup.rear.brake==20&&!v.setup.front.custom,
            "custom starts at 10 / 40 / 20");
    require(diff_rows(v,rows)==4,"three settings under it");
    press(MenuKey::next);require(press(MenuKey::right)&&v.setup.rear.initial==11,"initial torque up one");
    press(MenuKey::next);require(press(MenuKey::left)&&v.setup.rear.accel==39,"acceleration down one");
    v.setup.rear.accel=0;require(!press(MenuKey::left),"not below 0");
    v.setup.rear.accel=60;require(!press(MenuKey::right),"not above 60");
    v.parked=false;require(!press(MenuKey::left),"park to change");
    v.parked=true;require(!press(MenuKey::left,false),"not before the page is on screen");
    require(press(MenuKey::reset_row)&&v.setup==DiffSetup{},"Del gives the axle back to the car");
    v.front_driven=true;v.setup={{true,1,2,3},{true,4,5,6}};
    require(diff_rows(v,rows)==8,"both axles");
    require(press(MenuKey::reset_all)&&v.setup==DiffSetup{},"Ins gives both back");
    const auto revision=menu.panel().revision;
    require((revision&diff_revisions)&&!(revision&gear_revisions),"revisions of its own");
    press(MenuKey::back);require(!menu.panel().visible,"Backspace closes");
    press(MenuKey::gears);menu.update(MenuKey::none,false,true,v);require(!menu.panel().visible,"losing focus closes");

}
std::vector<std::string> lines(const std::string& text){
    std::vector<std::string> out;std::istringstream in(text);for(std::string line;std::getline(in,line);)out.push_back(line);return out;
}
bool has(const std::vector<std::string>& all,const std::string& line){return std::find(all.begin(),all.end(),line)!=all.end();}
void panel_checks(){
    MenuPanel p{};p.diff.visible=true;p.diff.selected=1;
    auto& v=p.diff.view;v.available=true;v.parked=true;v.front_driven=true;v.rear_driven=true;v.model=5;
    v.setup={{true,10,40,20},{true,5,60,0}};
    const auto check_wire=[&]{
        const auto all=lines(encode_host_panel(p));
        require(!all.empty()&&all.size()<=14,"the host takes 14 rows");
        for(const auto& line:all)require(line.size()>1&&line.size()<=61&&std::string_view("HSTDW").find(line[0])!=std::string_view::npos,"wire row");
        return all;
    };
    auto all=check_wire();
    require(all[0]=="HMOTORSPORT / DIFFERENTIAL","title");
    require(has(all,"TFront  custom")&&has(all,"S  Initial torque   10")&&has(all,"T  Braking          20"),"front rows, second one picked");
    require(has(all,"TRear   custom")&&has(all,"T  Acceleration     60"),"rear rows");
    require(has(all,"WYour settings are not in use yet"),"saved but not applied");
    v.applied=true;require(has(check_wire(),"TYour settings are in use"),"applied");
    v.parked=false;require(has(check_wire(),"WPark to change"),"moving");
    v.parked=true;v.front_driven=false;v.setup={};p.diff.selected=0;
    all=check_wire();require(has(all,"DFront  not driven")&&has(all,"SRear   car's own")&&has(all,"DThe car's own differential"),"rear drive, nothing set");
    v.available=false;require(has(check_wire(),"DWaiting for the gearbox of the car you are driving"),"no car");
}
// A call to one of two tiny functions, patched back and forth while another
// thread keeps running it. `at` is where the call sits within its page.
void retarget_at(uint8_t* page,size_t at){
    uint8_t* caller=page+at-4;
    const uint8_t shell[]={0x48,0x83,0xec,0x28, 0xe8,0,0,0,0, 0x48,0x83,0xc4,0x28, 0xc3};
    std::memcpy(caller,shell,sizeof(shell));
    const uint8_t one[]={0xb8,1,0,0,0,0xc3},two[]={0xb8,2,0,0,0,0xc3};
    uint8_t *first=page+0x400,*second=page+0x440;
    std::memcpy(first,one,sizeof(one));std::memcpy(second,two,sizeof(two));
    const auto site=reinterpret_cast<uintptr_t>(page+at);
    const auto a=reinterpret_cast<uintptr_t>(first),b=reinterpret_cast<uintptr_t>(second);
    const int32_t offset=int32_t(int64_t(a)-int64_t(site+5));std::memcpy(page+at+1,&offset,4);
    FlushInstructionCache(GetCurrentProcess(),page,4096);
    const auto run=reinterpret_cast<int(*)()>(caller);
    uint8_t before[32];std::memcpy(before,caller,sizeof(before));
    bool unclean=false;
    require(!retarget_call(site,b,a,unclean)&&std::memcmp(before,caller,sizeof(before))==0,"refuses a call that does not go where expected");
    std::atomic<bool> stop{},wrong{};std::atomic<uint64_t> calls{};
    std::thread other([&]{while(!stop.load()){const int v=run();if(v!=1&&v!=2)wrong=true;++calls;}});
    while(!calls.load())Sleep(0);
    bool patched=true;
    for(int i=0;i<2000&&patched;++i)patched=retarget_call(site,a,b,unclean)&&retarget_call(site,b,a,unclean);
    require(patched&&!unclean,"patched back and forth");
    require(retarget_call(site,a,b,unclean)&&run()==2,"now goes to the second");
    require(retarget_call(site,b,a,unclean)&&run()==1,"and back");
    stop=true;other.join();
    require(!wrong.load(),"the other thread only ever saw one target or the other");
    require(std::memcmp(before,caller,sizeof(before))==0,"the bytes are as they were");
}
void patch_checks(){
    auto* page=static_cast<uint8_t*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
    require(page!=nullptr,"page");
    // 0x106: the offset straddles two words, as at the title's call. 0x200: it does not.
    retarget_at(page,0x106);
    retarget_at(page,0x200);
    VirtualFree(page,0,MEM_RELEASE);
}
}
int main(){
    rule_checks();book_checks();apply_checks();release_checks();read_checks();menu_checks();panel_checks();patch_checks();
    std::cout<<"Differential tests passed: reference lock limit, saved setups, player-only replacement in forward and reverse, lock release, wheel figures, menu and pages, and call patching under a running thread.\n";
}

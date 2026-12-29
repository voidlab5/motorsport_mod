// The dashboard without the game: its choices and figures, and that what it
// paints is sound. With --stills <atlas file> <folder> it writes each version as
// a list of quads for tools/render_screens.py.
#include "hud_paint.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace motorsport;
using namespace motorsport::hud;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool near_to(float a,float b,float by=0.05f){return std::abs(a-b)<=by;}

Sample driving() {
    Sample s{};s.model=0x1234;s.speed=42.5f;s.ahead=42.5f;s.rpm=6050.f;s.redline=6800.f;
    s.gears=true;s.engaged=4;s.first=1;s.reverse=0;s.throttle=0.9f;s.fuel=31.f;s.tank=60.f;
    return s;
}
void choosing() {
    Dash dash;
    require(dash.mode==Mode::full&&!dash.metric,"full and in mph to begin with");
    require(dash.key(true,false)&&dash.mode==Mode::minimal,"a press steps to minimal");
    require(!dash.key(true,false),"held, it does not step again");
    (void)dash.key(false,false);(void)dash.key(true,false);
    require(dash.mode==Mode::telemetry,"then telemetry page");
    (void)dash.key(false,false);(void)dash.key(true,false);
    require(dash.mode==Mode::off,"then off");
    (void)dash.key(false,false);(void)dash.key(true,false);
    require(dash.mode==Mode::full,"and round to full");
    (void)dash.key(false,false);(void)dash.key(true,true);
    require(dash.metric&&dash.mode==Mode::full,"with shift it changes the units only");
    dash.deaf();require(!dash.key(true,false),"a key held from elsewhere is not a press");
    auto s=driving();s.first_person=true;
    require(dash.step(s,0.03f).layout==Mode::minimal,"the driver's seat gets the small one");
    dash.mode=Mode::off;require(dash.step(s,0.03f).layout==Mode::off,"off stays off in there");
    s.first_person=false;dash.mode=Mode::full;require(dash.step(s,0.03f).layout==Mode::full,"outside, full again");
}
void figures() {
    Dash dash;
    auto s=driving();
    View v=dash.step(s,0.1f);
    require(v.speed==95,"42.5 m/s is 95 mph");
    require(v.gear=='4',"fourth");
    require(v.dial==8000.f&&v.redline==6800.f,"the dial ends a thousand past the limit");
    s.engaged=0;require(Dash::gear_of(s)=='r',"reverse");
    s.reverse=-1;require(Dash::gear_of(s)=='n',"below first without a reverse there is none");
    s=driving();s.gears=false;require(Dash::gear_of(s)==0,"unknown");
    dash.metric=true;require(dash.step(driving(),0.1f).speed==153,"153 km/h");
    require(near_to(dial_end(9000.f),10000.f)&&dial_end(0.f)==8000.f&&dial_end(3000.f)==4000.f,"dial ends");
    s=driving();s.rpm=6700.f;
    v=dash.step(s,0.1f);require(v.shift_now&&v.shift==1.f,"shift at 97 percent");
    s.rpm=3000.f;require(!dash.step(s,0.1f).shift_now&&dash.step(s,0.1f).shift==0.f,"not down here");
}
void distance_and_launch() {
    Dash dash;
    Sample s=driving();s.speed=0.f;s.ahead=0.f;
    (void)dash.step(s,0.1f);
    s.speed=10.f;
    for(int i=0;i<100;++i)(void)dash.step(s,0.1f);
    require(near_to(float(dash.travelled[0x1234]),100.f,0.5f)&&dash.travelled_changed,"ten seconds at 10 m/s is 100 m");
    s.speed=0.f;(void)dash.step(s,0.1f);
    View v;
    for(int i=1;i<=30;++i){s.speed=float(i);v=dash.step(s,0.1f);if(!v.launching&&v.launch>=0.f)break;}
    require(near_to(v.launch,2.6f,0.11f)&&near_to(v.best,v.launch),"from a standstill to 60 mph, timed");
    s.speed=0.f;(void)dash.step(s,0.1f);s.speed=10.f;(void)dash.step(s,0.1f);s.speed=0.f;v=dash.step(s,0.1f);
    require(!v.launching&&v.best>0.f,"a run given up keeps the best");
    s.model=0x99;v=dash.step(s,0.1f);require(v.trip_km==0.f&&v.best<0.f&&v.top==0.f,"another car starts over");
    const auto text=write_travelled(dash.travelled);
    require(read_travelled(text)==dash.travelled,"the odometers come back from their file");
    require(read_travelled("zz 5\n1 -3\n2 7\n").size()==1,"bad lines are left out");
}
void words_shown() {
    Dash dash;
    Sample s=driving();
    require(dash.step(s,0.1f).notice.empty(),"nothing said at first");
    require(dash.step(s,0.1f).warning.empty(),"a sound engine, on the title's scale of 0 to 1, is not damaged");
    s.engine_health=0.1f;require(dash.step(s,0.1f).warning.find("ENGINE")==0,"a wrecked one is");
    s.engine_health=1.f;
    s.manual=true;View v=dash.step(s,0.1f);
    require(v.notice.find("MANUAL")==0&&v.notice.find("F2")!=std::string::npos,"manual on names its keys");
    s.stalled=true;v=dash.step(s,0.1f);require(v.warning.find("STALLED")==0,"a stall is said as long as it lasts");
    s.stalled=false;s.manual=false;v=dash.step(s,0.1f);require(v.notice=="AUTOMATIC"&&v.warning.empty(),"and manual off");
    for(int i=0;i<40;++i)v=dash.step(s,0.1f);
    require(v.notice.empty(),"a notice goes");
    s.arming=true;require(dash.step(s,0.1f).notice=="CHECKING THE GEARBOX","while arming");
    s.arming=false;s.manual=true;s.engaged=0;
    require(dash.step(s,0.1f).notice.find("REVERSE")==0,"picking reverse says how it is driven");
    s.reason=ManualResult::reverse;require(dash.step(s,0.1f).notice.find("; FOR 1ST")!=std::string::npos,"and how it is left");
}
std::optional<ui::Atlas> read_atlas(const char* path) {
    std::ifstream in(path);if(!in)return {};
    ui::Atlas out{};out.key=1;out.texture=1;
    for(std::string line;std::getline(in,line);){
        std::istringstream s(line);std::string kind;s>>kind;
        if(kind=="atlas")s>>out.width>>out.height;
        else if(kind=="font"){ui::Font f{};int face{};s>>face>>f.size>>f.cap_top>>f.cap;f.face=ui::Face(face);out.fonts.push_back(f);}
        else if(kind=="g"&&!out.fonts.empty()){ui::Glyph g{};s>>g.code>>g.x>>g.y>>g.w>>g.h>>g.offset>>g.advance;out.fonts.back().glyphs.push_back(g);}
    }
    if(!out.ready())return {};
    return out;
}
ui::Atlas plain_atlas() {
    ui::Atlas a{};a.key=1;a.width=a.height=64.f;
    ui::Font f{};f.size=20.f;f.cap=14.f;f.cap_top=3.f;
    for(uint32_t code=32;code<127;++code)f.glyphs.push_back({code,0.f,0.f,8.f,16.f,0.f,9.f});
    a.fonts.push_back(f);return a;
}
Sample loaded() {
    Sample s=driving();
    s.manual=true;s.tcs=3;s.oversteer=2;s.nitrous=18.f;s.nitrous_size=30.f;s.boost=0.8f;s.boost_full=1.2f;
    s.tyres={{{9,0.15f,false},{9,0.2f,false},{8,0.55f,false},{8,0.8f,false}}};
    return s;
}
void painting() {
    const auto atlas=plain_atlas();
    for(const float width:{1728.f,1920.f,2560.f,3840.f})for(const Mode mode:{Mode::full,Mode::minimal,Mode::telemetry,Mode::off})for(int busy=0;busy<2;++busy){
        Dash dash;dash.mode=mode;
        Sample s=busy?loaded():driving();
        if(busy){s.handbrake=true;s.stalled=true;s.engine_health=0.1f;s.fuel=2.f;s.tyres[1].burst=true;}
        View v=dash.step(s,0.1f);
        ui::Canvas canvas(atlas,width);paint(v,canvas);
        // The title has room for 2000 of ours; leave the pages' share alone.
        require(canvas.quads().size()<600,"a light drawing");
        for(const auto& q:canvas.quads()){
            require(q.w>0.f&&q.h>0.f&&std::isfinite(q.x+q.y+q.turn),"every quad is sound");
            require(q.u0>=0.f&&q.u1<=1.f&&q.v0>=0.f&&q.v1<=1.f,"and inside its picture");
        }
        if(mode==Mode::off&&!busy)require(canvas.quads().empty(),"off draws nothing when nothing is wrong");
        if(mode==Mode::off&&busy)require(!canvas.quads().empty(),"off still says what is wrong");
        if(mode==Mode::full){
            // Nothing over the title's map, bottom left.
            for(const auto& q:canvas.quads())require(q.x>width*0.4f,"it keeps to the right");
        }
    }
}
int stills(const char* atlas_path,const std::filesystem::path& folder) {
    const auto atlas=read_atlas(atlas_path);
    if(!atlas)return 2;
    std::filesystem::create_directories(folder);
    const auto save=[&](const char* name,const View& v){
        ui::Canvas canvas(*atlas,1920.f);paint(v,canvas);
        std::ofstream out(folder/(std::string(name)+".quads"));out.imbue(std::locale::classic());
        out<<1920<<' '<<canvas.quads().size()<<'\n';
        for(const auto& q:canvas.quads())
            out<<int(q.sheet)<<' '<<q.x<<' '<<q.y<<' '<<q.w<<' '<<q.h<<' '<<q.turn<<' '<<int(q.colour.r)<<' '<<int(q.colour.g)<<' '<<int(q.colour.b)<<' '<<int(q.colour.a)
               <<' '<<q.u0<<' '<<q.v0<<' '<<q.u1<<' '<<q.v1<<'\n';
    };
    const auto shot=[&](const char* name,Sample s,Mode mode){
        Dash dash;dash.mode=mode;dash.travelled[s.model]=198700.0;
        View v;for(int i=0;i<30;++i)v=dash.step(s,0.05f);
        v.across=0.5f;v.along=0.35f;v.launch=-1.f;v.best=5.42f;v.top=131.f;v.trip_km=3.7f;
        v.time=0.01f;v.notice.clear();
        save(name,v);
    };
    shot("hud-full",loaded(),Mode::full);
    auto plain=driving();plain.rpm=2400.f;plain.engaged=2;plain.speed=13.f;shot("hud-plain",plain,Mode::full);
    auto hot=loaded();hot.rpm=6750.f;hot.handbrake=true;hot.traction_acting=true;hot.nitrous_firing=true;hot.tyres[1].burst=true;shot("hud-hot",hot,Mode::full);
    auto seat=loaded();seat.first_person=true;shot("hud-cockpit",seat,Mode::full);
    shot("hud-minimal",loaded(),Mode::minimal);
    auto stalled=driving();stalled.manual=true;stalled.stalled=true;stalled.first_person=true;stalled.rpm=0.f;shot("hud-cockpit-stalled",stalled,Mode::full);
    return 0;
}
}
int main(int argc,char** argv) {
    if(argc==4&&std::string(argv[1])=="--stills")return stills(argv[2],argv[3]);
    choosing();figures();distance_and_launch();words_shown();painting();
    std::cout<<"dashboard tests passed\n";
}

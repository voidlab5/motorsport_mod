// Expected values come from the title's lookup as read in
// docs/ENGINE_RESEARCH.md (engine fields at +0x70 to +0xd0, gains from
// data+0x54 to data+0x50 as boost goes from -1 to 1) and from the definition of
// power, not from the code under test.
#include "engine_probe.hpp"
#include "engine_menu.hpp"
#include "garage_menu.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool about(float a,float b,float tolerance=0.01f){return std::abs(a-b)<=tolerance;}
constexpr float per_rad=9.5492965855f;

template<class T> void put(std::vector<uint8_t>& block,size_t at,T value){std::memcpy(block.data()+at,&value,sizeof(value));}
uintptr_t address(const std::vector<uint8_t>& block){return reinterpret_cast<uintptr_t>(block.data());}

// A made-up engine: idle 800 rpm, limit 6000, a curve that peaks at 400 N·m at
// 3500 rpm and falls 0.00002 N·m for each rpm squared away from it, and a
// boost gain from 0 to 0.5.
struct Engine {
    std::vector<uint8_t> object=std::vector<uint8_t>(0x100),data=std::vector<uint8_t>(0x60);
    Engine(){
        put(object,0x10,address(data));
        put(object,0x70,6000.f/per_rad);put(object,0x74,800.f/per_rad);put(object,0xd0,1.f);
        put(object,0xbc,0.1f);put(object,0xc4,0.05f);
        put(data,0x1c,30.f);put(data,0x20,1.f);put(data,0x4c,2.f);put(data,0x50,0.5f);put(data,0x54,0.f);
    }
};
float base(float rpm){return 400.f-0.00002f*(rpm-3500.f)*(rpm-3500.f);}
int calls;
float lookup(uintptr_t,float speed,float boost){
    ++calls;
    const float t=std::min(std::max(boost*0.5f+0.5f,0.f),1.f);
    return base(speed*per_rad)*(1.f+0.5f*t);
}
void figure_checks(){
    Engine e;EngineFigures f{};
    require(read_engine_figures(address(e.object),f),"read");
    require(about(f.limit*per_rad,6000.f)&&about(f.idle*per_rad,800.f)&&about(f.power_mod,0.1f)&&about(f.reduce_a,0.05f),"the engine's own");
    require(f.data&&f.gain_off==0.f&&f.gain_full==0.5f&&f.friction==30.f&&f.scale==1.f&&f.boost_rate==2.f,"the model's data");
    put(e.object,0x10,uintptr_t(0));require(read_engine_figures(address(e.object),f)&&!f.data,"no model data: the rest is read");
    require(!read_engine_figures(0,f)&&!read_engine_figures(16,f),"an unreadable engine");
}
void sweep_checks(){
    Engine e;EngineCurve c{};calls=0;
    require(sweep_curve(&lookup,address(e.object),c)&&calls==2*curve_points,"two lookups a point, full boost and none");
    require(about(c.speed.front()*per_rad,800.f)&&about(c.speed.back()*per_rad,6000.f),"from idle to the limit");
    require(about(c.full[0],base(800.f)*1.5f,0.1f)&&about(c.off[0],base(800.f),0.1f),"the lookup's own figures");
    const auto peaks=curve_peaks(c);
    // Torque peaks at 3500 rpm, 600 N·m at full boost.
    require(about(peaks.torque_nm,600.f,0.1f)&&about(peaks.torque_rpm,3500.f,50.f),"peak torque");
    // Power is torque x speed: its peak is where d(T*w)/dw = 0, at
    // (14000+sqrt(14000^2+12*(400/0.00002-3500^2)))/6 = 5213 rpm.
    require(about(peaks.power_rpm,5213.f,90.f),"peak power later than peak torque");
    require(about(peaks.power_kw,base(5213.f)*1.5f*5213.f/per_rad/1000.f,1.f),"kilowatts: newton metres times radians a second");
    require(about(kw_to_hp(100.f),134.1f,0.05f),"horsepower");
    // Between two points the curve is straight.
    const float mid=(c.speed[10]+c.speed[11])*0.5f;
    require(about(curve_at(c,mid,true),(c.full[10]+c.full[11])*0.5f)&&curve_at(c,0.f,false)==c.off.front()&&curve_at(c,9000.f,false)==c.off.back(),"interpolation");
    EngineCurve untouched=c;
    put(e.object,0x74,7000.f/per_rad);require(!sweep_curve(&lookup,address(e.object),c)&&c==untouched,"idle above the limit: no curve");
    put(e.object,0x74,std::numeric_limits<float>::quiet_NaN());require(!sweep_curve(&lookup,address(e.object),c),"not a number");
    require(!sweep_curve(&lookup,16,c)&&!sweep_curve(nullptr,address(e.object),c),"no engine or no lookup");
    Engine bad;
    require(!sweep_curve([](uintptr_t,float,float){return std::numeric_limits<float>::infinity();},address(bad.object),c),"a torque that is not a number");
}
void compare_checks(){
    Engine e;EngineCurve c{};EngineFigures f{};
    sweep_curve(&lookup,address(e.object),c);read_engine_figures(address(e.object),f);
    EngineSample s{};s.speed=3000.f/per_rad;s.boost=1.f;s.torque=lookup(0,s.speed,1.f);
    require(curve_error(c,f,s)>=0.f&&curve_error(c,f,s)<0.001f,"a call at full boost lies on the curve");
    s.torque*=1.1f;require(about(curve_error(c,f,s),0.1f,0.002f),"and one that does not is told");
    s.boost=0.f;require(curve_error(c,f,s)<0.f,"part boost on a turbo car cannot be compared");
    put(e.data,0x50,0.f);read_engine_figures(address(e.object),f);
    require(curve_error(c,f,s)>=0.f,"with no boost gain any boost can");
    s.speed=100.f/per_rad;require(curve_error(c,f,s)<0.f,"below idle");
}
void record_checks(){
    EngineSample s{};s.tick=5;s.model=0xab;s.site=1;s.speed=1000.f/per_rad;s.boost=0.5f;s.torque=250.f;s.manual=true;s.used=275.f;
    std::ostringstream row;engine_trace_row(row,s);
    require(row.str()=="5,ab,step,1,1000,0.5,250,275\n","a trace row");
    const std::string header=engine_trace_header(),line=row.str();
    require(std::count(header.begin(),header.end(),',')==std::count(line.begin(),line.end(),','),"a column for every value");
    Engine e;EngineCurve c{};sweep_curve(&lookup,address(e.object),c);
    std::ostringstream csv;write_curve(csv,c,scaled_curve(c,{}));
    size_t lines=0;for(const char ch:csv.str())lines+=ch=='\n';
    require(csv.str().rfind("rpm,torque_nm,power_hp,torque_no_boost_nm,fitted_nm,fitted_hp\n800,",0)==0&&lines==size_t(curve_points)+1,"the curve file");
}
// The reference's part arithmetic as read from its program (docs/ENGINE_RESEARCH.md).
void part_checks(){
    const auto table=read_part_figures("motorsport-ref-parts-v1\r\n# remark\nair-sports 103 103 103 0 0 0\nna-stage-3 112 112 112 300 300 300\ncat-sports 102 100 0 100 100 100\n");
    require(table&&table->size()==3&&table->at("air-sports").high==103&&table->at("na-stage-3").shift==300,"the figures file");
    for(const char* bad:{"","motorsport-gears-v1\n","motorsport-ref-parts-v1\nx 103 103 103 0 0\n","motorsport-ref-parts-v1\nx 103 103 103 0 0 0 1\n",
                         "motorsport-ref-parts-v1\nx 0 103 103 0 0 0\n","motorsport-ref-parts-v1\nx 103 103 900 0 0 0\n",
                         "motorsport-ref-parts-v1\nx 103 103 103 0 0 0\nx 104 104 104 0 0 0\n"})
        require(!read_part_figures(bad),"a damaged figures file is refused whole");
    TorqueFigures t;fit_figures(t,table->at("air-sports"));fit_figures(t,table->at("na-stage-3"));
    require(about(t.low,1.03f*1.12f,0.0001f)&&about(t.high,1.03f*1.12f,0.0001f)&&about(t.mid,1.03f*1.12f,0.0001f),"parts multiply");
    TorqueFigures u;fit_figures(u,table->at("cat-sports"));
    require(u.mid==0.f&&about(u.high,1.02f,0.0001f)&&u.low==1.f,"a part without a middle figure leaves it unset");
    fit_figures(u,table->at("air-sports"));require(about(u.mid,1.03f,0.0001f),"the middle is multiplied by those that have one");
}
void scale_checks(){
    EngineBuild b;b.torque={1.1f,0.f,1.3f};
    // From 1000 to 5000: a straight line from the low figure to the high one.
    require(about(torque_scale(b,1000.f,1000.f,5000.f),1.1f,0.0001f)&&about(torque_scale(b,3000.f,1000.f,5000.f),1.2f,0.0001f)&&
            about(torque_scale(b,5000.f,1000.f,5000.f),1.3f,0.0001f),"low to high");
    require(about(torque_scale(b,500.f,1000.f,5000.f),1.1f,0.0001f)&&about(torque_scale(b,9000.f,1000.f,5000.f),1.3f,0.0001f),"held at the ends");
    b.torque.mid=1.5f;
    require(about(torque_scale(b,3000.f,1000.f,5000.f),1.5f,0.0001f)&&about(torque_scale(b,2000.f,1000.f,5000.f),1.3f,0.0001f)&&
            about(torque_scale(b,4000.f,1000.f,5000.f),1.4f,0.0001f),"bent through the middle figure");
    b.limiter=80;require(about(torque_scale(b,3000.f,1000.f,5000.f),1.2f,0.0001f),"the limiter multiplies it all");
    require(about(torque_scale(b,3000.f,5000.f,1000.f),0.8f,0.0001f),"no rev range: the limiter alone");
    require(torque_scale({},3000.f,1000.f,5000.f)==1.f&&!changes_engine({})&&changes_engine(b),"nothing fitted changes nothing");
    Engine e;EngineCurve c{};sweep_curve(&lookup,address(e.object),c);
    const auto with=scaled_curve(c,b);
    require(about(with.full.front(),c.full.front()*1.1f*0.8f,0.1f)&&about(with.full.back(),c.full.back()*1.3f*0.8f,0.1f),"the fitted curve");
}
// Plan step 7: parts that move the revs put the car's curve that much higher and
// let it run that much further, as the reference game adds rpm to its curve points and limit.
void moved_checks(){
    Engine e;EngineCurve c{};
    require(sweep_curve(&lookup,address(e.object),c),"the car's own");
    put(e.object,0x70,7000.f/per_rad);EngineCurve own{};
    require(sweep_curve(&lookup,address(e.object),own,6000.f/per_rad)&&own==c,"swept to where its own curve ends");
    const float shift=500.f/per_rad;
    const auto moved=scaled_curve(c,{},shift,shift);
    require(about(moved.limit*per_rad,6500.f,0.1f)&&about(moved.speed.back()*per_rad,6500.f,0.1f)&&moved.idle==c.idle,"a higher limit");
    for(int i=0;i<curve_points;++i){
        const float rpm=moved.speed[size_t(i)]*per_rad;
        const float want=base(std::max(rpm-500.f,800.f))*1.5f;
        require(about(moved.full[size_t(i)],want,0.6f),"the torque of 500 rpm lower");
    }
    require(about(curve_peaks(moved).torque_rpm,4000.f,50.f),"the peak moves up with it");
    std::ostringstream csv;write_curve(csv,c,moved);
    size_t lines=0;for(const char ch:csv.str())lines+=ch=='\n';
    require(lines==size_t(curve_points)+1&&csv.str().find("\n6500,0,0,0,")!=std::string::npos,"past its own limit the car had no torque");
}
// The reference's forced induction as read from its program (docs/ENGINE_RESEARCH.md): a
// boost that rises as a parabola to each turbine's full-in speed and falls by a
// quarter of the square past it, capped at the kit's figure.
void forced_checks(){
    const auto table=read_part_figures("motorsport-ref-parts-v1\nturbo-low 102 132 120 0 0 0 7 7 39 115 0 0 0\n"
                                       "supercharger 110 135 129 0 0 0 0 0 0 0 0 0 0\ntwin 101 90 0 0 0 0 33 12 18 100 21 35 75\n");
    require(table&&table->at("turbo-low").turbine[0].rpm==39&&table->at("supercharger").boost==0,"thirteen figures");
    for(const char* bad:{"motorsport-ref-parts-v1\nx 103 103 103 0 0 0 7 0 0 0 0 0 0\n",       // boost with no turbine
                         "motorsport-ref-parts-v1\nx 103 103 103 0 0 0 7 7 0 115 0 0 0\n",      // turbine with no speed
                         "motorsport-ref-parts-v1\nx 103 103 103 0 0 0 7 7 39 115 0 0\n"})
        require(!read_part_figures(bad),"a damaged kit is refused");
    const auto low=forced_induction(table->at("turbo-low"));
    require(low.fitted&&!low.charger&&about(low.boost,0.7f,0.0001f)&&about(low.turbine_rpm[0],3900.f,0.1f)&&low.response==115.f,"a turbo");
    require(boost_at(low,0.f)==0.f&&about(boost_at(low,1950.f),0.7f*0.75f,0.001f)&&about(boost_at(low,3900.f),0.7f,0.001f),"rising to full");
    require(about(boost_at(low,7800.f),0.7f*0.75f,0.001f)&&boost_at(low,12000.f)==0.f,"then falling");
    const auto twin=forced_induction(table->at("twin"));
    require(about(boost_at(twin,1800.f),1.2f+2.1f*(1.f-(1.f-1800.f/3500.f)*(1.f-1800.f/3500.f)),0.01f),"two turbines add up");
    require(boost_at(twin,3500.f)<=3.3f+0.001f,"up to the kit's figure");
    // The lag: 40 / response seconds to close 63% of the gap.
    float s=0.f;for(int i=0;i<1000;++i)s=spool_step(low,s,1.f,40.f/115.f/1000.f);
    require(about(s,1.f-std::exp(-1.f),0.002f),"a time constant after flooring it");
    for(int i=0;i<10;++i)s=spool_step(low,s,0.f,0.1f);require(s<0.05f,"and back off the pedal");
    require(spool_step(low,0.5f,1.f,0.f)==0.f&&spool_step(low,0.5f,1.f,5.f)==0.f,"no sensible step: no boost");

    EngineBuild b;b.forced=low;
    // From 1000 to 7000 rpm, in rad/s.
    const float idle=1000.f/per_rad,limit=7000.f/per_rad,at=3900.f/per_rad;
    const float kit=figure_at(low.torque,(3900.f-1000.f)/6000.f);
    require(about(torque_scale(b,at,idle,limit,1.f),kit,0.001f),"full boost at its speed: the reference's figure");
    require(about(torque_scale(b,at,idle,limit,0.f),1.f,0.001f),"no boost yet: the car's own");
    require(about(torque_scale(b,at,idle,limit,0.5f),1.f+(kit-1.f)*0.5f,0.001f),"half spooled, half the gain");
    require(torque_scale(b,idle,idle,limit,1.f)<figure_at(low.torque,0.f),"little boost at idle revs");
    // A big turbo is weaker low down, with or without boost.
    PartFigures big{164,85,0,0,0,0,25,{{{25,45,70},{}}}};
    EngineBuild weak;weak.forced=forced_induction(big);
    require(about(torque_scale(weak,idle,idle,limit,0.f),0.85f,0.001f),"the loss is there at once");
    EngineBuild charged;charged.forced=forced_induction(table->at("supercharger"));
    require(charged.forced.charger&&about(torque_scale(charged,idle,idle,limit,0.f),1.35f,0.001f)&&
            about(torque_scale(charged,limit,idle,limit,0.f),1.10f,0.001f),"a supercharger at once");
    require(spool_step(charged.forced,0.f,1.f,0.1f)==0.f,"and has no spool");
    // Parts and a kit multiply.
    b.torque={1.1f,0.f,1.1f};require(about(torque_scale(b,at,idle,limit,1.f),kit*1.1f,0.001f),"with the parts");
}
void menu_checks(){
    EngineView v{};v.available=true;v.parked=true;v.model=5;
    EngineMenu m;m.open();
    const auto press=[&](MenuKey key,bool shown=true){
        const auto change=m.update(key,true,shown,v);
        if(change){require(change->model==5,"the change names the car");v.setup=change->setup;}
        return change.has_value();
    };
    require(!press(MenuKey::right)&&v.setup.limiter==100,"100% is the most");
    require(press(MenuKey::left)&&v.setup.limiter==99,"one percent down");
    for(int i=0;i<80;++i)press(MenuKey::left);
    require(v.setup.limiter==50&&!press(MenuKey::left),"50% the least");
    require(press(MenuKey::reset_row)&&v.setup.limiter==100,"Del: back to 100%");
    v.parked=false;require(!press(MenuKey::left),"park to change");
    v.parked=true;require(!press(MenuKey::left,false),"not before the page is on screen");
    require(m.panel().revision>=engine_revisions&&m.panel().revision<garage_revisions,"revisions of its own");
    press(MenuKey::back);require(!m.panel().visible,"Backspace closes");
}
}
int main(){
    figure_checks();sweep_checks();compare_checks();record_checks();part_checks();scale_checks();moved_checks();forced_checks();menu_checks();
    std::cout<<"Engine tests passed: figures, curve sweep and peaks, comparison with the title's calls, records, reference parts, limiter and page.\n";
}

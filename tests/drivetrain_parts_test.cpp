// Expected behaviour comes from docs/REFERENCE_IMPLEMENTATION_PLAN.md step 7 (free-rev
// and pull-away times differ by part), the file format in
// src/drivetrain_parts.hpp, the reference's rules (parts' percentages multiply; an engine
// revs by torque over inertia), and the title's own behaviour as
// docs/DRIVETRAIN_PARTS.md gives it: the revs move by torque x dt / inertia but
// no faster than the engine data's rates, the inertia at the engine is
// input + (output + axle) / ratio^2, and friction is taken as
// coefficient x speed / rev limit.
#include "drivetrain_parts.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
bool near(float a,float b,float within=0.0001f){return std::abs(a-b)<=within;}
void put(std::vector<uint8_t>& at,size_t offset,float v){std::memcpy(at.data()+offset,&v,4);}
// The reference's medians per level (engine, friction, wheel, shaft, capacity).
constexpr DrivetrainPart clutch_triple{90,113,94,100,160},flywheel_racing{80,109,94,100,100},
    propshaft{100,104,92,80,100};

void file_checks(){
    const auto table=read_drivetrain_figures("motorsport-ref-drivetrain-v1\n# part engine friction wheel shaft capacity\r\n"
        "clutch-twin 94 109 96 100 133\r\nflywheel-racing 80 109 94 100 100\n\n");
    require(table&&table->size()==2&&table->at("clutch-twin")==DrivetrainPart{94,109,96,100,133}&&
            table->at("flywheel-racing").engine==80,"five figures a part");
    require(!read_drivetrain_figures("clutch-twin 94 109 96 100 133\n"),"a header");
    require(!read_drivetrain_figures(""),"an empty file has none");
    for(const char* bad:{"clutch-twin 94 109 96 100","clutch-twin 94 109 96 100 133 1","clutch-twin 94 109 96 100 x",
            "clutch-twin 39 109 96 100 133","clutch-twin 94 109 96 100 301","clutch-twin  94 109 96 100 133"})
        require(!read_drivetrain_figures(std::string("motorsport-ref-drivetrain-v1\n")+bad+"\n"),bad);
    require(!read_drivetrain_figures("motorsport-ref-drivetrain-v1\nx 90 90 90 90 90\nx 90 90 90 90 90\n"),"a part once");
}
void combine_checks(){
    DrivetrainBuild b{};
    require(!changes_drivetrain(b),"no parts change nothing");
    fit_drivetrain(b,flywheel_racing);fit_drivetrain(b,clutch_triple);
    require(near(b.engine,0.72f)&&near(b.friction,1.09f*1.13f)&&near(b.wheel,0.94f*0.94f)&&near(b.shaft,1.f)&&near(b.capacity,1.6f),
            "percentages multiply");
    require(changes_drivetrain(b),"and change the car");
    DrivetrainBuild revs{};revs.rev_rpm=100;
    require(changes_drivetrain(revs),"a moved rev range alone does too");
}
void rev_checks(){
    require(near(raised_limit(500.f,1000),500.f+1000.f*3.14159265f/30.f,0.001f),"a thousand rpm on the limit");
    require(raised_limit(500.f,0)==500.f&&raised_limit(500.f,-300)==500.f,"never lowered");
    require(near(raised_limit(500.f,100000),raised_limit(500.f,2000)),"a damaged figure is held");
    require(curve_speed(300.f,50.f,68.f)==250.f,"the curve sits that much higher");
    require(curve_speed(100.f,50.f,68.f)==68.f&&curve_speed(60.f,50.f,68.f)==60.f,"not read below idle");
    require(curve_speed(300.f,0.f,68.f)==300.f,"nothing moved");
}
void copy_checks(){
    DrivetrainBuild b{};fit_drivetrain(b,flywheel_racing);fit_drivetrain(b,clutch_triple);fit_drivetrain(b,propshaft);
    std::vector<uint8_t> data(engine_data_size,0x5a),config(gearbox_config_size,0x5a);
    put(data,0x18,0.2f);put(data,0x1c,84.f);
    put(data,0x2c,6400.f);put(data,0x30,0.f);put(data,0x34,6400.f);put(data,0x38,3000.f);
    put(config,0x08,0.01f);put(config,0x0c,0.05f);put(config,0x14,0.85f);put(config,0x18,3.5f);
    const auto data_before=data,config_before=config;
    apply_engine_data(data.data(),b,1.2f);apply_gearbox_config(config.data(),b);
    require(near(copy_read(data.data(),0x18),0.2f*0.72f),"less engine inertia");
    require(near(copy_read(data.data(),0x1c),84.f*1.09f*1.13f*1.04f*1.2f,0.001f),
            "Reference friction, and as much again as the limit is raised");
    require(near(copy_read(config.data(),0x08),0.0072f)&&near(copy_read(config.data(),0x0c),0.04f),"the input and the propeller shaft");
    require(near(copy_read(config.data(),0x14),0.85f*1.6f)&&near(copy_read(config.data(),0x18),3.5f*1.6f),"the clutch holds more");
    require(near(copy_read(data.data(),0x2c),6400.f/0.72f,0.1f)&&near(copy_read(data.data(),0x34),6400.f/0.72f,0.1f),
            "rises as much faster as there is less inertia");
    require(copy_read(data.data(),0x30)==0.f&&near(copy_read(data.data(),0x38),3000.f*1.09f*1.13f*1.04f/0.72f,0.1f),
            "falls by friction over inertia; no rate stays none");
    for(size_t i=0;i<data.size();++i)if(i<0x18||(i>=0x20&&i<0x2c)||i>=0x3c)require(data[i]==data_before[i],"nothing else of the engine");
    for(size_t i=0;i<config.size();++i)if(i<0x08||(i>=0x10&&i<0x14)||i>=0x1c)require(config[i]==config_before[i],"nothing else of the gearbox");
}
void reflected_checks(){
    // input 0.01, output 0.02, axle 1.8, ratio 3; then the same in reverse.
    const float seen=0.01f+(0.02f+1.8f)/9.f;
    const float want=0.01f+(0.02f+1.8f*0.92f)/9.f;
    require(near(reflected_with_wheels(seen,0.01f,0.02f,3.f,0.92f),want),"the axle's share only");
    require(near(reflected_with_wheels(seen,0.01f,0.02f,-3.f,0.92f),want),"a gear's sign does not matter");
    require(reflected_with_wheels(seen,0.01f,0.02f,3.f,1.f)==seen||near(reflected_with_wheels(seen,0.01f,0.02f,3.f,1.f),seen),"as it was");
    require(reflected_with_wheels(seen,0.01f,0.02f,0.f,0.92f)==seen,"neutral is left alone");
    require(reflected_with_wheels(0.005f,0.01f,0.02f,3.f,0.92f)==0.005f,"a figure that holds no axle is left alone");
}
// The standing car's own solve adds the car's engine inertia itself, so there
// the whole change is given with the inertia seen: together they must come to
// the parts' total.
void unswapped_checks(){
    DrivetrainBuild b{};b.engine=0.72f;b.shaft=0.8f;b.wheel=0.92f;
    const float engine=0.2f,input=0.01f,output=0.02f,axle=1.8f,ratio=3.f;
    const float seen=input+(output+axle)/(ratio*ratio);
    const float want=input*0.72f+(output*0.8f+axle*0.92f)/(ratio*ratio)+engine*0.72f;
    require(near(reflected_unswapped(seen,input,output,ratio,engine,b)+engine,want),"the parts' total");
    require(near(reflected_unswapped(seen,input,output,ratio,engine,DrivetrainBuild{}),seen),"no parts, nothing changes");
    require(reflected_unswapped(seen,input,output,0.f,engine,b)==seen&&reflected_unswapped(0.001f,input,output,ratio,engine,b)==0.001f,
            "neutral or an implausible figure is left alone");
}
// The plan's "free-rev and pull-away times differ by part", as the title moves
// the revs: the muscle car's engine inertia 0.2, its rise rate of 6400 rpm/s
// and 1.98 at its rear axle.
float time_to(float from,float to,float torque,float inertia,float rate_rpm=1.e9f){
    float speed=from,t=0.f;
    const float most=rate_rpm*drivetrain_rad_per_rpm;
    while(speed<to&&t<10.f){speed+=std::min(torque/inertia,most)*(1.f/600.f);t+=1.f/600.f;}
    return t;
}
void timing_checks(){
    DrivetrainBuild flywheel{},both{},shaft{};
    fit_drivetrain(flywheel,flywheel_racing);fit_drivetrain(both,flywheel_racing);fit_drivetrain(both,clutch_triple);
    fit_drivetrain(shaft,propshaft);
    const float idle=68.f,limit=550.f,torque=600.f,engine=0.2f,axle=1.98f,rate=6400.f;
    // Free: the title's rate binds, so it has to move with the inertia.
    const auto free_time=[&](const DrivetrainBuild& b){
        std::vector<uint8_t> data(engine_data_size,0);put(data,0x18,engine);put(data,0x2c,rate);
        apply_engine_data(data.data(),b,1.f);
        return time_to(idle,limit,torque,copy_read(data.data(),0x18),copy_read(data.data(),0x2c));
    };
    const float stock=free_time(DrivetrainBuild{});
    require(near(stock,(limit-idle)/(rate*drivetrain_rad_per_rpm),0.01f),"the car's own rate, not its torque");
    require(near(free_time(flywheel)/stock,0.8f,0.02f),"the racing flywheel frees a fifth faster");
    require(free_time(both)<free_time(flywheel),"a clutch on top, faster still");
    // Pulling away in first (7.9) with the clutch locked, the car's 1700 kg on
    // 0.32 m wheels turning with the engine.
    const float car=1700.f*0.32f*0.32f/(7.9f*7.9f);
    const auto total=[&](const DrivetrainBuild& b){
        return engine*b.engine+reflected_with_wheels(axle/(7.9f*7.9f),0.f,0.f,7.9f,b.wheel)+car;
    };
    const float away=time_to(idle,limit,torque,total(DrivetrainBuild{}));
    require(time_to(idle,limit,torque,total(flywheel))<away,"pulls away sooner with the flywheel");
    require(time_to(idle,limit,torque,total(both))<time_to(idle,limit,torque,total(flywheel)),"sooner again with the clutch");
    require(total(shaft)<total(DrivetrainBuild{}),"the shaft takes a little off");
}
}
int main(){
    file_checks();combine_checks();rev_checks();copy_checks();reflected_checks();unswapped_checks();timing_checks();
    std::cout<<"drivetrain parts: figures, copies and timing passed\n";
}

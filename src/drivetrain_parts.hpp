#pragma once
// The reference's flywheels, clutches and propeller shaft, and the rev range its engine
// parts move, as figures of the title's drivetrain.
//
// The reference game gives a part percentages of the car's own figures and multiplies them
// together. Where each goes in the title (docs/DRIVETRAIN_PARTS.md):
//
//   The reference game                                    title, preferred offsets
//   engine side inertia (flywheel, clutch)  engine data +0x18, gearbox config +0x8;
//                                           the rates the title holds the revs to,
//                                           engine data +0x2c..+0x38 (rpm/s)
//   engine friction                         engine data +0x1c
//   wheel side inertia                      the axle's share of the reflected inertia
//   propeller shaft inertia                 gearbox config +0xc
//   clutch capacity                         gearbox config +0x14 (slipping), +0x18 (held)
//   rev limit, curve shift (rpm)            engine +0x70, the torque lookup's speed
//
// The figures come from the player's own the reference game (tools/ref_parts.py) and sit in
// ref-drivetrain.txt; none are built into the mod. Everything here is plain
// arithmetic on copies; the title's own data is never written.
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace motorsport {
// One part's figures, in percent of the car's own.
struct DrivetrainPart {
    int engine{100},friction{100},wheel{100},shaft{100},capacity{100};
    bool operator==(const DrivetrainPart&) const noexcept=default;
};
using DrivetrainTable=std::map<std::string,DrivetrainPart,std::less<>>;
inline constexpr size_t max_drivetrain_file=8192;
// "<part> <engine> <friction> <wheel> <shaft> <capacity>" after the header;
// lines starting with # are remarks.
inline std::optional<DrivetrainTable> read_drivetrain_figures(std::string_view text) {
    if(text.size()>max_drivetrain_file)return {};
    DrivetrainTable table;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-ref-drivetrain-v1")return {};header=true;continue;}
        if(line.empty()||line.front()=='#')continue;
        const auto space=line.find(' ');
        if(space==std::string_view::npos||!space)return {};
        const std::string name(line.substr(0,space));
        const char* at=line.data()+space;const char* stop=line.data()+line.size();
        std::array<int,5> v{};size_t n=0;
        for(;at<stop&&n<v.size();++n){
            if(*at!=' ')return {};
            const auto r=std::from_chars(at+1,stop,v[n]);
            if(r.ec!=std::errc{})return {};
            at=r.ptr;
        }
        if(at!=stop||n!=v.size()||std::any_of(v.begin(),v.end(),[](int p){return p<40||p>300;})||
           !table.emplace(name,DrivetrainPart{v[0],v[1],v[2],v[3],v[4]}).second)return {};
    }
    if(!header)return {};
    return table;
}

// What a car's drivetrain gets: factors on the title's figures, and how far its
// engine parts move the rev limit and the curve, in rpm.
struct DrivetrainBuild {
    float engine{1.f},friction{1.f},wheel{1.f},shaft{1.f},capacity{1.f};
    int rev_rpm{},curve_rpm{};
    bool operator==(const DrivetrainBuild&) const noexcept=default;
};
inline bool changes_drivetrain(const DrivetrainBuild& b) noexcept {return !(b==DrivetrainBuild{});}
inline void fit_drivetrain(DrivetrainBuild& b,const DrivetrainPart& p) noexcept {
    b.engine*=float(p.engine)*0.01f;
    b.friction*=float(p.friction)*0.01f;
    b.wheel*=float(p.wheel)*0.01f;
    b.shaft*=float(p.shaft)*0.01f;
    b.capacity*=float(p.capacity)*0.01f;
}
inline constexpr float drivetrain_rad_per_rpm=0.10471975512f;
// The most a rev range is moved, in rpm: every part that moves it at once is
// under this, and a damaged figure is not.
inline constexpr int max_rev_shift_rpm=2000;
inline float raised_limit(float stock_rad,int rev_rpm) noexcept {
    if(!std::isfinite(stock_rad)||stock_rad<=0.f)return stock_rad;
    return stock_rad+float(std::clamp(rev_rpm,0,max_rev_shift_rpm))*drivetrain_rad_per_rpm;
}
inline float curve_shift_rad(int curve_rpm) noexcept {
    return float(std::clamp(curve_rpm,0,max_rev_shift_rpm))*drivetrain_rad_per_rpm;
}
// The speed the title's curve is read at when its curve sits `shift` higher.
inline float curve_speed(float speed,float shift,float idle) noexcept {
    if(!(shift>0.f)||!std::isfinite(speed))return speed;
    return std::max(speed-shift,std::min(speed,idle));
}

// The title's structures as far as they are copied.
inline constexpr size_t engine_data_size=0x200,gearbox_config_size=0x200;
inline constexpr size_t data_inertia=0x18,data_friction=0x1c;
// The most the title lets the revs rise and fall in a second, by trimming the
// throttle: free, and with the clutch in. 0 sets no rate.
inline constexpr size_t data_rise=0x2c,data_fall=0x30,data_rise_loaded=0x34,data_fall_loaded=0x38;
inline constexpr size_t config_input=0x08,config_output=0x0c,config_slip=0x14,config_grip=0x18;
inline float copy_read(const uint8_t* at,size_t offset) noexcept {float v{};std::memcpy(&v,at+offset,4);return v;}
inline void copy_scale(uint8_t* at,size_t offset,float factor) noexcept {
    const float v=copy_read(at,offset)*factor;
    if(std::isfinite(v))std::memcpy(at+offset,&v,4);
}
// An engine's data as the title would hold it with these parts. The title takes
// friction by the share of the rev limit, so a raised limit needs as much more
// of it for the same drag at the same revs. Reference revs an engine by torque over
// inertia and drags it by friction over inertia, so the title's rates move the
// same way.
inline void apply_engine_data(uint8_t* copy,const DrivetrainBuild& b,float limit_ratio) noexcept {
    copy_scale(copy,data_inertia,b.engine);
    copy_scale(copy,data_friction,b.friction*(std::isfinite(limit_ratio)&&limit_ratio>=1.f?limit_ratio:1.f));
    if(!(b.engine>0.f))return;
    for(const size_t rise:{data_rise,data_rise_loaded})copy_scale(copy,rise,1.f/b.engine);
    for(const size_t fall:{data_fall,data_fall_loaded})copy_scale(copy,fall,b.friction/b.engine);
}
inline void apply_gearbox_config(uint8_t* copy,const DrivetrainBuild& b) noexcept {
    copy_scale(copy,config_input,b.engine);
    copy_scale(copy,config_output,b.shaft);
    copy_scale(copy,config_slip,b.capacity);
    copy_scale(copy,config_grip,b.capacity);
}
// The title's inertia seen at the engine is input + (output + axle) / ratio^2.
// `seen` was worked out from the copy, whose input and output are already
// scaled; this scales the axle's share.
inline float reflected_with_wheels(float seen,float input,float output,float ratio,float wheel) noexcept {
    if(!std::isfinite(seen)||!std::isfinite(input)||!std::isfinite(output)||!std::isfinite(ratio)||ratio==0.f||
       !std::isfinite(wheel)||wheel<=0.f)return seen;
    const float rest=input+output/(ratio*ratio);
    const float axle=seen-rest;
    if(!(axle>0.f))return seen;
    return rest+axle*wheel;
}
// The same where the title works from the car's own data: `seen` is from the
// car's own configuration and the title then adds the car's own engine
// inertia, so what the parts change of that is given here too.
inline float reflected_unswapped(float seen,float input,float output,float ratio,float engine_inertia,
                                 const DrivetrainBuild& b) noexcept {
    if(!std::isfinite(seen)||!std::isfinite(input)||!std::isfinite(output)||!std::isfinite(ratio)||ratio==0.f||
       !std::isfinite(engine_inertia)||engine_inertia<0.f)return seen;
    const float shaft=output/(ratio*ratio),axle=seen-input-shaft;
    if(!(axle>=0.f))return seen;
    return input*b.engine+shaft*b.shaft+axle*b.wheel+engine_inertia*(b.engine-1.f);
}
}

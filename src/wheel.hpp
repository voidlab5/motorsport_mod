#pragma once
// A racing wheel, its pedals and H-pattern shifter, apart from any device: the
// layouts, wheel.txt, and what the wheel asks of the car. No Windows here, so
// the tests run without a wheel (docs/WHEEL.md).
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <string_view>

namespace motorsport::wheel {
// The members of DirectInput's DIJOYSTATE2 an axis can come from, each 0 to 65535.
enum class Axis : int { none=-1,x=0,y,z,rx,ry,rz,slider0,slider1 };
inline constexpr std::array<const char*,8> axis_names{"x","y","z","rx","ry","rz","slider0","slider1"};
inline constexpr int axis_top=65535;

struct Raw {
    std::array<int32_t,8> axis{32767,32767,32767,32767,32767,32767,32767,32767};
    std::bitset<128> buttons;
};
struct Pedal { Axis axis{Axis::none}; bool inverted{true}; };

// Button numbers count from 0 as DirectInput does; -1 is none. In wheel.txt
// they count from 1, as Windows shows them.
struct Profile {
    std::string name{"wheel"};
    uint16_t vid{},pid{};
    Axis steer{Axis::x};
    Pedal throttle{},brake{},clutch{};
    int up{-1},down{-1};
    std::array<int,6> gears{-1,-1,-1,-1,-1,-1};
    int reverse{-1},manual{-1},handbrake{-1};
    int range{900};          // the wheel's own travel, degrees lock to lock
    int turn{540};           // degrees of it that give full lock in the car
    bool trueforce{};        // Logitech's haptic stream (trueforce.hpp)
    bool pedals_known{};     // false: only steering until wheel.txt names them
    int steer_sign{-1};      // the game's steering input is positive to the left
    int ffb_sign{1};         // flip if the wheel pushes the wrong way
    int ffb{30},haptics{40}; // strengths in percent
    int cylinders{8};
};

// Layouts of Logitech wheels in their PC modes with Logitech's driver. Only the
// C266's axes were read from a real wheel (tools/wheel_probe.cpp, 2026-12-27);
// its buttons and every other wheel here are unchecked.
inline Profile profile_for(uint16_t vid,uint16_t pid) {
    Profile p;p.vid=vid;p.pid=pid;
    if(vid!=0x046d)return p;
    const bool playstation=pid==0xc24f||pid==0xc266||pid==0xc267; // G29, G923 PS
    const bool xbox=pid==0xc262||pid==0xc26e;                     // G920, G923 Xbox
    const bool g27=pid==0xc29b;
    if(!playstation&&!xbox&&!g27)return p;
    p.throttle={Axis::y,true};p.brake={Axis::rz,true};p.clutch={Axis::slider0,true};
    p.pedals_known=true;p.up=4;p.down=5;
    if(g27){p.name="Logitech G27";p.gears={8,9,10,11,12,13};p.reverse=14;return p;}
    // The Driving Force Shifter plugged into the wheel base.
    p.gears={12,13,14,15,16,17};p.reverse=18;
    if(playstation){
        p.name=pid==0xc24f?"Logitech G29":"Logitech G923 (PlayStation)";
        p.manual=8;p.handbrake=2;p.trueforce=pid!=0xc24f;
    }else{
        p.name=pid==0xc262?"Logitech G920":"Logitech G923 (Xbox)";
        p.manual=7;p.handbrake=1;
    }
    return p;
}

inline std::string_view trim(std::string_view s) noexcept {
    while(!s.empty()&&(s.front()==' '||s.front()=='\t'))s.remove_prefix(1);
    while(!s.empty()&&(s.back()==' '||s.back()=='\t'||s.back()=='\r'))s.remove_suffix(1);
    return s;
}
inline bool parse_int(std::string_view s,int low,int high,int& out) {
    const std::string text(trim(s));
    if(text.empty())return false;
    char* end=nullptr;const long v=std::strtol(text.c_str(),&end,10);
    if(!end||*end||v<low||v>high)return false;
    out=int(v);return true;
}
inline bool parse_axis(std::string_view s,Axis& out) {
    if(s=="none"){out=Axis::none;return true;}
    for(int i=0;i<8;++i)if(s==axis_names[size_t(i)]){out=Axis(i);return true;}
    return false;
}
// "rz inverted" or "rz".
inline bool parse_pedal(std::string_view s,Pedal& out) {
    Pedal p{Axis::none,false};
    const auto space=s.find(' ');
    if(space!=std::string_view::npos){
        if(trim(s.substr(space))!="inverted")return false;
        p.inverted=true;
    }
    if(!parse_axis(s.substr(0,space),p.axis))return false;
    out=p;return true;
}
inline bool parse_button(std::string_view s,int& out) {
    if(trim(s)=="none"){out=-1;return true;}
    int v{};if(!parse_int(s,1,128,v))return false;
    out=v-1;return true;
}
// The wheel wheel.txt is about, when it names one: "device=046d:c266".
inline bool config_device(std::string_view text,uint16_t& vid,uint16_t& pid) {
    std::istringstream in{std::string(text)};
    for(std::string line;std::getline(in,line);){
        const auto t=trim(line);
        if(t.substr(0,7)!="device=")continue;
        const std::string v(t.substr(7));
        const auto colon=v.find(':');
        if(colon==std::string::npos)return false;
        vid=uint16_t(std::strtoul(v.substr(0,colon).c_str(),nullptr,16));
        pid=uint16_t(std::strtoul(v.substr(colon+1).c_str(),nullptr,16));
        return vid!=0;
    }
    return false;
}
// wheel.txt over a built-in layout. Lines it cannot use are counted, not fatal.
inline int apply_config(std::string_view text,Profile& p) {
    int bad=0;
    std::istringstream in{std::string(text)};
    for(std::string line;std::getline(in,line);){
        auto t=trim(line);
        if(const auto hash=t.find('#');hash!=std::string_view::npos)t=trim(t.substr(0,hash));
        if(t.empty())continue;
        const auto equals=t.find('=');
        if(equals==std::string_view::npos){++bad;continue;}
        const auto key=trim(t.substr(0,equals)),value=trim(t.substr(equals+1));
        bool good=true;
        if(key=="device"){}
        else if(key=="steer")good=parse_axis(value,p.steer)&&p.steer!=Axis::none;
        else if(key=="throttle"){good=parse_pedal(value,p.throttle);p.pedals_known=p.pedals_known||good;}
        else if(key=="brake"){good=parse_pedal(value,p.brake);p.pedals_known=p.pedals_known||good;}
        else if(key=="clutch")good=parse_pedal(value,p.clutch);
        else if(key=="up")good=parse_button(value,p.up);
        else if(key=="down")good=parse_button(value,p.down);
        else if(key=="reverse")good=parse_button(value,p.reverse);
        else if(key=="manual")good=parse_button(value,p.manual);
        else if(key=="handbrake")good=parse_button(value,p.handbrake);
        else if(key=="gears"){
            std::array<int,6> gears{-1,-1,-1,-1,-1,-1};
            std::istringstream words{std::string(value)};
            std::string word;int i=0;
            while(good&&words>>word){good=i<6&&parse_button(word,gears[size_t(i)]);++i;}
            if(good)p.gears=gears;
        }
        else if(key=="range")good=parse_int(value,90,2520,p.range);
        else if(key=="turn")good=parse_int(value,90,2520,p.turn);
        else if(key=="ffb")good=parse_int(value,0,100,p.ffb);
        else if(key=="trueforce")good=parse_int(value,0,100,p.haptics);
        else if(key=="cylinders")good=parse_int(value,1,16,p.cylinders);
        else if(key=="steer_sign"){int v{};good=parse_int(value,-1,1,v)&&v!=0;if(good)p.steer_sign=v;}
        else if(key=="ffb_sign"){int v{};good=parse_int(value,-1,1,v)&&v!=0;if(good)p.ffb_sign=v;}
        else good=false;
        bad+=!good;
    }
    return bad;
}

// What the wheel shows, by its profile.
struct Reading {
    float steer{};                      // -1 to 1 of its own travel, positive right
    float throttle{},brake{},clutch{};  // 0 released to 1 floored
    bool up{},down{},manual{},handbrake{};
    int lever{};                        // 0 neutral, -1 reverse, 1 to 6
};
// A pedal reads half way until the device's first report, so it gives nothing
// until it has been seen released.
class Decoder {
public:
    static float travel(int32_t raw,bool inverted) noexcept {
        const float v=std::clamp(float(raw)/float(axis_top),0.f,1.f);
        return inverted?1.f-v:v;
    }
    Reading read(const Raw& raw,const Profile& p) noexcept {
        Reading r;
        if(p.steer!=Axis::none)r.steer=std::clamp((float(raw.axis[size_t(p.steer)])-32767.5f)/32767.5f,-1.f,1.f);
        r.throttle=pedal(raw,p.throttle,0);r.brake=pedal(raw,p.brake,1);r.clutch=pedal(raw,p.clutch,2);
        const auto held=[&raw](int b){return b>=0&&b<128&&raw.buttons[size_t(b)];};
        r.up=held(p.up);r.down=held(p.down);r.manual=held(p.manual);r.handbrake=held(p.handbrake);
        for(int i=0;i<6;++i)if(held(p.gears[size_t(i)]))r.lever=i+1;
        if(held(p.reverse))r.lever=-1;
        return r;
    }
    void forget() noexcept {armed_={};}
private:
    float pedal(const Raw& raw,const Pedal& p,int which) noexcept {
        if(p.axis==Axis::none)return 0.f;
        const float v=travel(raw.axis[size_t(p.axis)],p.inverted);
        if(v<=0.1f)armed_[size_t(which)]=true;
        // The last bit of travel at either end is noise.
        return armed_[size_t(which)]?std::clamp((v-0.02f)/0.96f,0.f,1.f):0.f;
    }
    std::array<bool,3> armed_{};
};

// What is asked of the car this tick.
struct Controls {
    bool driving{};     // the wheel has the car: write the inputs below
    float steer{};      // the game's input, -1 to 1
    float throttle{};   // negative is backwards
    float brake{},handbrake{},clutch{};
    bool up{},down{},toggle{};  // pressed since the last tick
    bool h_pattern{};   // the lever chooses the gear
    int lever{};
};
// The wheel takes the car when it is moved and gives it back when a driving key
// is pressed, so the keyboard and a pad go on working beside it.
class Pilot {
public:
    static constexpr uint64_t reverse_after_ms=350;
    Controls step(const Reading& r,const Profile& p,bool keyboard,bool manual,float forward_mps,uint64_t now) noexcept {
        Controls c;
        const bool up=r.up&&!last_.up,down=r.down&&!last_.down,toggle=r.manual&&!last_.manual;
        const bool moved_lever=r.lever!=last_.lever;
        last_=r;
        if(keyboard){driving_=false;left_at_=r.steer;h_=false;reversing_=false;since_=0;}
        else if(!driving_&&(std::abs(r.steer-left_at_)>0.02f||r.throttle>0.05f||r.brake>0.05f||r.clutch>0.05f||up||down||toggle||r.handbrake||(moved_lever&&r.lever)))
            driving_=true;
        if(moved_lever&&r.lever&&!keyboard)h_=true;
        // A paddle with the lever in neutral goes back to the paddles.
        if((up||down)&&!r.lever)h_=false;
        c.driving=driving_;c.toggle=toggle;c.clutch=r.clutch;c.lever=r.lever;c.h_pattern=h_;
        c.up=up&&!h_;c.down=down&&!h_;
        const float ratio=float(p.range)/float(std::max(p.turn,1));
        c.steer=std::clamp(r.steer*ratio,-1.f,1.f)*float(p.steer_sign);
        c.throttle=r.throttle;c.brake=r.brake;c.handbrake=r.handbrake?1.f:0.f;
        // With the gears shifting themselves, the brake held at a stop backs up,
        // as the game does with a pad.
        if(manual){reversing_=false;since_=0;}
        else if(!reversing_){
            if(r.brake>0.1f&&r.throttle<0.05f&&std::abs(forward_mps)<0.7f){
                if(!since_)since_=now;
                else if(now-since_>=reverse_after_ms)reversing_=true;
            }else since_=0;
        }else if(r.throttle>0.1f&&forward_mps>-0.7f){reversing_=false;since_=0;}
        if(reversing_){c.throttle=-r.brake;c.brake=r.throttle;}
        return c;
    }
    void reset() noexcept {*this=Pilot{};}
private:
    Reading last_{};
    float left_at_{};
    uint64_t since_{};
    bool driving_{},h_{},reversing_{};
};
}

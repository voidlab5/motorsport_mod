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
    int32_t pov{-1};  // DirectInput POV hat in hundredths of a degree (0=up, 9000=right), -1 centered
};
struct Pedal {
    Axis axis{Axis::none};
    bool inverted{true};
    float deadzone{0.02f};   // release deadzone (0.0..0.45)
    float saturation{0.98f}; // full-travel ceiling (0.55..1.0)
};

enum class FfbModel : uint8_t { tyre=0, classic=1 };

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
    // Controller-equivalent buttons (0-based DirectInput indices, -1 = none).
    int accept{-1},back{-1},remove{-1},extra{-1};
    int page_left{-1},page_right{-1};
    int menu{-1},rs{-1},ls{-1},dial_enter{-1},shop{-1};
    int range{900};          // the wheel's own travel, degrees lock to lock
    int turn{900};           // degrees of it that give full lock in the car (900 = full 1:1 rotation)
    int bike_turn{180};      // degrees of it that give full lock on a bike/quad
    float steer_deadzone{0.01f};
    float steer_linearity{1.0f};
    float throttle_gamma{2.2f}; // progressive gas travel so light touch doesn't hit full revs
    float brake_gamma{1.4f};
    float clutch_gamma{1.0f};
    bool trueforce{};        // Logitech's haptic stream (trueforce.hpp)
    bool pedals_known{};     // false: only steering until wheel.txt names them
    int steer_sign{-1};      // the game's steering input is positive to the left
    int ffb_sign{1};         // flip if the wheel pushes the wrong way
    int ffb{30},haptics{40}; // strengths in percent
    int cylinders{8};
    FfbModel ffb_model{FfbModel::tyre};
    bool direct_steer{true}; // 1:1 native steering override while wheel drives
    bool cabin_anim{true};   // 1:1 cockpit steering wheel angle while wheel drives
    int wobble_damper{35};   // highway viscous wobble damper, percent
    int road_detail{60};     // surface texture and suspension kerb kick, percent
    std::string lut_file{};  // optional WheelCheck/AC .lut file in larp-motorsport\
    // Optional independent secondary USB DirectInput device (shifter/handbrake/pedals).
    uint16_t aux_vid{},aux_pid{};
    Pedal aux_handbrake{};
    std::array<int,6> aux_gears{-1,-1,-1,-1,-1,-1};
    int aux_reverse{-1};
    // Optional SimHub / Codemasters UDP telemetry (0 = disabled; 20777 standard).
    uint16_t telemetry_udp_port{};
    // Optional two-step launch control RPM while manual + clutch open + stopped (0 = off).
    int two_step_rpm{};
    // Stage 9 opt-in drivetrain extras (all 0 = off by default).
    int brake_tcs{};         // 0..10 per-wheel brake traction control
    int engine_brake{};      // 0..100% part/off-throttle compression braking
    int active_awd{};        // 0..100% adaptive AWD centre torque split
    // Stage 11 opt-in exhaust events & over-rev engine wear (all 0 = off by default).
    int exhaust_pops{};      // 0=off, 1=subtle, 2=sport, 3=loud (EV-excluded)
    int overrev_wear{};      // 0..100% mechanical over-rev engine health wear (EV-excluded)
    // Crisp auto-mode redline upshift threshold % (0=off, 80..100; default 98).
    int auto_upshift_pct{98};
    // Logitech G25/G27/G29/G923 PS RPM shift-light LEDs (1=on, 0=off).
    bool shift_leds{true};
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
        // Standard Logitech G29 / G923 PlayStation DirectInput layout (0-based):
        // 0=Cross, 1=Square, 2=Circle, 3=Triangle, 4=R1(Right Paddle), 5=L1(Left Paddle),
        // 6=R2, 7=L2, 8=Share, 9=Options, 10=R3, 11=L3, 19=Plus(+), 23=Red Dial Enter.
        p.accept=0;p.remove=1;p.back=2;p.extra=3;
        p.page_right=6;p.page_left=7;
        p.manual=8;p.menu=9;p.rs=10;p.ls=11;p.dial_enter=23;
        p.handbrake=1;p.trueforce=pid!=0xc24f;
    }else{
        p.name=pid==0xc262?"Logitech G920":"Logitech G923 (Xbox)";
        p.accept=0;p.back=1;p.remove=2;p.extra=3;
        p.menu=6;p.manual=7;p.rs=8;p.ls=9;
        p.handbrake=2;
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
inline bool parse_float(std::string_view s,float low,float high,float& out) {
    const std::string text(trim(s));
    if(text.empty())return false;
    char* end=nullptr;const float v=std::strtof(text.c_str(),&end);
    if(!end||*end||!std::isfinite(v)||v<low||v>high)return false;
    out=v;return true;
}
inline float shape_steer(float raw,float deadzone,float linearity) noexcept {
    if(!std::isfinite(raw))return 0.f;
    const float s=std::clamp(raw,-1.f,1.f);
    const float dz=std::clamp(deadzone,0.f,0.25f);
    const float mag=std::abs(s);
    if(mag<=dz)return 0.f;
    const float n=std::clamp((mag-dz)/std::max(1.f-dz,1e-4f),0.f,1.f);
    const float exp=std::clamp(linearity,0.5f,2.f);
    return std::copysign(std::pow(n,exp),s);
}
inline float shape_pedal(float linear,float gamma) noexcept {
    if(!std::isfinite(linear)||linear<=0.f)return 0.f;
    const float v=std::clamp(linear,0.f,1.f);
    const float g=std::clamp(gamma,0.5f,4.f);
    return g==1.f?v:std::pow(v,g);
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
inline bool parse_vid_pid(std::string_view s,uint16_t& vid,uint16_t& pid) {
    const std::string v(trim(s));
    const auto colon=v.find(':');
    if(colon==std::string::npos||colon==0||colon+1>=v.size())return false;
    char* e1=nullptr;char* e2=nullptr;
    const unsigned long a=std::strtoul(v.substr(0,colon).c_str(),&e1,16);
    const unsigned long b=std::strtoul(v.substr(colon+1).c_str(),&e2,16);
    if(!e1||*e1||!e2||*e2||a==0||a>0xffff||b>0xffff)return false;
    vid=uint16_t(a);pid=uint16_t(b);return true;
}
// The wheel wheel.txt is about, when it names one: "device=046d:c266".
inline bool config_device(std::string_view text,uint16_t& vid,uint16_t& pid) {
    std::istringstream in{std::string(text)};
    for(std::string line;std::getline(in,line);){
        const auto t=trim(line);
        if(t.substr(0,7)!="device=")continue;
        return parse_vid_pid(t.substr(7),vid,pid);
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
        else if(key=="accept")good=parse_button(value,p.accept);
        else if(key=="back")good=parse_button(value,p.back);
        else if(key=="remove")good=parse_button(value,p.remove);
        else if(key=="extra")good=parse_button(value,p.extra);
        else if(key=="page_left")good=parse_button(value,p.page_left);
        else if(key=="page_right")good=parse_button(value,p.page_right);
        else if(key=="menu")good=parse_button(value,p.menu);
        else if(key=="rs")good=parse_button(value,p.rs);
        else if(key=="ls")good=parse_button(value,p.ls);
        else if(key=="dial_enter")good=parse_button(value,p.dial_enter);
        else if(key=="shop")good=parse_button(value,p.shop);
        else if(key=="gears"){
            std::array<int,6> gears{-1,-1,-1,-1,-1,-1};
            std::istringstream words{std::string(value)};
            std::string word;int i=0;
            while(good&&words>>word){good=i<6&&parse_button(word,gears[size_t(i)]);++i;}
            if(good)p.gears=gears;
        }
        else if(key=="range")good=parse_int(value,90,2520,p.range);
        else if(key=="turn")good=parse_int(value,90,2520,p.turn);
        else if(key=="bike_turn")good=parse_int(value,90,900,p.bike_turn);
        else if(key=="steer_deadzone")good=parse_float(value,0.f,0.25f,p.steer_deadzone);
        else if(key=="steer_linearity")good=parse_float(value,0.5f,2.f,p.steer_linearity);
        else if(key=="throttle_gamma")good=parse_float(value,0.5f,4.f,p.throttle_gamma);
        else if(key=="brake_gamma")good=parse_float(value,0.5f,4.f,p.brake_gamma);
        else if(key=="clutch_gamma")good=parse_float(value,0.5f,4.f,p.clutch_gamma);
        else if(key=="throttle_deadzone")good=parse_float(value,0.f,0.45f,p.throttle.deadzone);
        else if(key=="throttle_max")good=parse_float(value,0.55f,1.f,p.throttle.saturation);
        else if(key=="brake_deadzone")good=parse_float(value,0.f,0.45f,p.brake.deadzone);
        else if(key=="brake_max")good=parse_float(value,0.55f,1.f,p.brake.saturation);
        else if(key=="clutch_deadzone")good=parse_float(value,0.f,0.45f,p.clutch.deadzone);
        else if(key=="clutch_max")good=parse_float(value,0.55f,1.f,p.clutch.saturation);
        else if(key=="lut"){p.lut_file=std::string(value);good=!p.lut_file.empty();}
        else if(key=="aux_device")good=parse_vid_pid(value,p.aux_vid,p.aux_pid);
        else if(key=="aux_handbrake")good=parse_pedal(value,p.aux_handbrake);
        else if(key=="aux_reverse")good=parse_button(value,p.aux_reverse);
        else if(key=="aux_gears"){
            std::array<int,6> gears{-1,-1,-1,-1,-1,-1};
            std::istringstream words{std::string(value)};
            std::string word;int i=0;
            while(good&&words>>word){good=i<6&&parse_button(word,gears[size_t(i)]);++i;}
            if(good)p.aux_gears=gears;
        }
        else if(key=="telemetry_udp_port"){int v{};good=parse_int(value,0,65535,v);if(good)p.telemetry_udp_port=uint16_t(v);}
        else if(key=="two_step_rpm")good=parse_int(value,0,15000,p.two_step_rpm);
        else if(key=="brake_tcs")good=parse_int(value,0,10,p.brake_tcs);
        else if(key=="engine_brake")good=parse_int(value,0,100,p.engine_brake);
        else if(key=="active_awd")good=parse_int(value,0,100,p.active_awd);
        else if(key=="exhaust_pops")good=parse_int(value,0,3,p.exhaust_pops);
        else if(key=="overrev_wear")good=parse_int(value,0,100,p.overrev_wear);
        else if(key=="auto_upshift_pct"){int v{};good=parse_int(value,0,100,v)&&(v==0||v>=80);if(good)p.auto_upshift_pct=v;}
        else if(key=="shift_leds"){int v{};good=parse_int(value,0,1,v);if(good)p.shift_leds=v!=0;}
        else if(key=="ffb")good=parse_int(value,0,100,p.ffb);
        else if(key=="trueforce")good=parse_int(value,0,100,p.haptics);
        else if(key=="cylinders")good=parse_int(value,1,16,p.cylinders);
        else if(key=="steer_sign"){int v{};good=parse_int(value,-1,1,v)&&v!=0;if(good)p.steer_sign=v;}
        else if(key=="ffb_sign"){int v{};good=parse_int(value,-1,1,v)&&v!=0;if(good)p.ffb_sign=v;}
        else if(key=="ffb_model"){
            if(value=="tyre"||value=="real")p.ffb_model=FfbModel::tyre;
            else if(value=="classic"||value=="road")p.ffb_model=FfbModel::classic;
            else good=false;
        }
        else if(key=="direct_steer"){int v{};good=parse_int(value,0,1,v);if(good)p.direct_steer=v!=0;}
        else if(key=="cabin_anim"){int v{};good=parse_int(value,0,1,v);if(good)p.cabin_anim=v!=0;}
        else if(key=="wobble_damper")good=parse_int(value,0,100,p.wobble_damper);
        else if(key=="road_detail")good=parse_int(value,0,100,p.road_detail);
        else good=false;
        bad+=!good;
    }
    return bad;
}

// What the wheel shows, by its profile.
struct Reading {
    float steer{};                      // -1 to 1 of its own travel, positive right
    float throttle{},brake{},clutch{};  // 0 released to 1 floored (gamma-shaped)
    float throttle_raw{};               // linear 0 to 1 physical gas travel (for stall & wake)
    float handbrake_axis{};             // optional analog handbrake from aux USB device (0..1)
    bool up{},down{},manual{},handbrake{};
    int lever{};                        // 0 neutral, -1 reverse, 1 to 6
    bool dpad_up{},dpad_down{},dpad_left{},dpad_right{};
    bool accept{},back{},remove{},extra{};
    bool page_left{},page_right{},menu{},rs{},ls{},shop{},dial_enter{};
};
// A pedal reads half way until the device's first report, so it gives nothing
// until it has been seen released.
class Decoder {
public:
    static float travel(int32_t raw,bool inverted) noexcept {
        const float v=std::clamp(float(raw)/float(axis_top),0.f,1.f);
        return inverted?1.f-v:v;
    }
    Reading read(const Raw& raw,const Profile& p,const Raw* aux=nullptr) noexcept {
        Reading r;
        if(p.steer!=Axis::none)r.steer=std::clamp((float(raw.axis[size_t(p.steer)])-32767.5f)/32767.5f,-1.f,1.f);
        r.throttle_raw=pedal(raw,p.throttle,0);
        r.throttle=shape_pedal(r.throttle_raw,p.throttle_gamma);
        r.brake=shape_pedal(pedal(raw,p.brake,1),p.brake_gamma);
        r.clutch=shape_pedal(pedal(raw,p.clutch,2),p.clutch_gamma);
        const auto held=[&raw](int b){return b>=0&&b<128&&raw.buttons[size_t(b)];};
        r.up=held(p.up);r.down=held(p.down);r.manual=held(p.manual);r.handbrake=held(p.handbrake);
        r.accept=held(p.accept);r.dial_enter=held(p.dial_enter);r.shop=held(p.shop);
        r.back=held(p.back);r.remove=held(p.remove);r.extra=held(p.extra);
        r.page_left=held(p.page_left);r.page_right=held(p.page_right);
        r.menu=held(p.menu);r.rs=held(p.rs);r.ls=held(p.ls);
        if(raw.pov>=0&&raw.pov<36000){
            r.dpad_up=raw.pov<=4500||raw.pov>=31500;
            r.dpad_right=raw.pov>=4500&&raw.pov<=13500;
            r.dpad_down=raw.pov>=13500&&raw.pov<=22500;
            r.dpad_left=raw.pov>=22500&&raw.pov<=31500;
        }
        for(int i=0;i<6;++i)if(held(p.gears[size_t(i)]))r.lever=i+1;
        if(held(p.reverse))r.lever=-1;
        if(aux){
            const auto aux_held=[aux](int b){return b>=0&&b<128&&aux->buttons[size_t(b)];};
            for(int i=0;i<6;++i)if(aux_held(p.aux_gears[size_t(i)]))r.lever=i+1;
            if(aux_held(p.aux_reverse))r.lever=-1;
            r.handbrake_axis=pedal(*aux,p.aux_handbrake,3);
        }
        return r;
    }
    void forget() noexcept {armed_={};}
private:
    float pedal(const Raw& raw,const Pedal& p,int which) noexcept {
        if(p.axis==Axis::none)return 0.f;
        const float v=travel(raw.axis[size_t(p.axis)],p.inverted);
        if(v<=0.1f)armed_[size_t(which)]=true;
        if(!armed_[size_t(which)])return 0.f;
        const float lo=std::clamp(p.deadzone,0.f,0.45f);
        const float hi=std::clamp(p.saturation,lo+0.1f,1.f);
        return std::clamp((v-lo)/(hi-lo),0.f,1.f);
    }
    std::array<bool,4> armed_{};
};

// Controller-equivalent UI and driving-layer commands decoded from wheel buttons.
struct UiCommands {
    bool open_menu{};   // edge: Options button or R3 + Share (toggles F4 shop)
    bool toggle_manual{}; // edge: R3 + D-pad Up
    bool camera{};      // held: R3 + D-pad Right (cycles driving cameras)
    bool dashboard{};   // held: R3 + D-pad Left (cycles HUD)
    bool units{};       // held: R3 + D-pad Down (toggles HUD units)
    // Held shop navigation button (matches motorsport::shopui::Action order):
    // 0=none, 1=back, 2=up, 3=down, 4=left, 5=right, 6=select, 7=remove,
    // 8=extra, 9=tab_left, 10=tab_right, 11=page_left, 12=page_right, 13=camera.
    int shop_action{};
};

class UiController {
public:
    UiCommands step(const Reading& r,bool in_front,bool menu_open) noexcept {
        UiCommands out{};
        if(!in_front){
            was_=r;was_.menu=true;was_.manual=true;was_.dpad_up=true;was_.shop=true;was_.dial_enter=true;
            cam_=dash_=units_=false;
            return out;
        }
        const Reading prev=std::exchange(was_,r);
        const bool chord_open=r.rs&&r.manual&&!(prev.rs&&prev.manual);
        const bool shop_edge=r.shop&&!prev.shop;
        const bool menu_edge=r.menu&&!prev.menu;
        // Outside F4 shop, ONLY the intentional R3+Share chord (or an explicit
        // wheel.txt `shop=` override) opens F4 shop so random button presses never
        // pop F4 open. Inside F4 shop, R3+Share, shop button, or Options closes it.
        out.open_menu=menu_open?(chord_open||shop_edge||menu_edge):(chord_open||shop_edge);

        if(menu_open){
            cam_=dash_=units_=false;
            if(r.back)out.shop_action=1;
            else if(r.dpad_up)out.shop_action=2;
            else if(r.dpad_down)out.shop_action=3;
            else if(r.dpad_left)out.shop_action=4;
            else if(r.dpad_right)out.shop_action=5;
            else if(r.accept||r.dial_enter)out.shop_action=6;
            else if(r.remove)out.shop_action=7;
            else if(r.extra)out.shop_action=8;
            else if(r.down)out.shop_action=9;
            else if(r.up)out.shop_action=10;
            else if(r.page_left)out.shop_action=11;
            else if(r.page_right)out.shop_action=12;
            else if(r.rs)out.shop_action=13;
            return out;
        }
        // Driving layer (matches pad_drive.hpp): R3 + D-pad.
        const bool layer=r.rs;
        const auto latch=[layer](bool& held,bool down,bool before){
            if(!down)held=false;
            else if(!before&&layer)held=true;
            return held;
        };
        out.camera=latch(cam_,r.dpad_right,prev.dpad_right);
        out.dashboard=latch(dash_,r.dpad_left,prev.dpad_left);
        out.units=latch(units_,r.dpad_down,prev.dpad_down);
        out.toggle_manual=layer&&r.dpad_up&&!prev.dpad_up;
        return out;
    }
    void reset() noexcept {*this=UiController{};}
private:
    Reading was_{};
    bool cam_{},dash_{},units_{};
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
        else if(!driving_&&(std::abs(r.steer-left_at_)>0.02f||r.throttle>0.05f||r.throttle_raw>0.05f||r.brake>0.05f||r.clutch>0.05f||up||down||toggle||r.handbrake||(moved_lever&&r.lever)))
            driving_=true;
        if(moved_lever&&r.lever&&!keyboard)h_=true;
        // A paddle with the lever in neutral goes back to the paddles.
        if((up||down)&&!r.lever)h_=false;
        c.driving=driving_;c.toggle=toggle;c.clutch=r.clutch;c.lever=r.lever;c.h_pattern=h_;
        c.up=up&&!h_;c.down=down&&!h_;
        const float ratio=float(p.range)/float(std::max(p.turn,1));
        const float scaled=std::clamp(r.steer*ratio,-1.f,1.f);
        c.steer=shape_steer(scaled,p.steer_deadzone,p.steer_linearity)*float(p.steer_sign);
        c.throttle=r.throttle;c.brake=r.brake;c.handbrake=r.handbrake?1.f:r.handbrake_axis;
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

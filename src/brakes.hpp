#pragma once
// The reference game's brakes on the player's car. The reference game gives each axle a brake
// balance from 0 to 10, 5 until changed, and sizes the brake torque from the
// tyres: 1.2 times the front tyres' grip with half the car's weight on each
// front wheel, and 1.5 times the rear tyres' grip at the rear's resting load.
// With anti-lock the balance sets the share of the tyre's peak slip each axle
// is held at; without, the share of that torque the pedal asks for. The reference's
// anti-lock setting turns it off (0) or on (1, its own default).
// Sources: docs/REFERENCE_BEHAVIOUR.md and docs/BRAKE_RESEARCH.md.
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace motorsport {
inline constexpr int brake_balance_max=10,brake_balance_default=5;
inline constexpr float ref_front_brake=1.2f,ref_rear_brake=1.5f;
inline bool valid_balance(int b) noexcept {return b>=0&&b<=brake_balance_max;}
// Anti-lock: the share of peak slip the axle is held at.
inline float ref_slip_share(int balance,bool front) noexcept {return (front?0.5f:0.1f)+0.1f*float(balance);}
// Without anti-lock: the share of the torque a full pedal asks for, before the
// cap at all of it. The same for both axles.
inline float ref_pedal_share(int balance) noexcept {return 0.44f+0.07f*float(balance);}

struct BrakeSetup {
    bool ref{};
    int front{brake_balance_default},rear{brake_balance_default};
    // The reference's anti-lock at 0, on a car that has it.
    bool abs_off{};
    bool operator==(const BrakeSetup&) const noexcept=default;
};
inline bool valid_brakes(const BrakeSetup& s) noexcept {return valid_balance(s.front)&&valid_balance(s.rear);}
// The whole setup in one word, so the physics step reads it without a lock.
inline uint32_t pack_brakes(const BrakeSetup& s) noexcept {
    return uint32_t(s.front&255)|(uint32_t(s.rear&255)<<8)|(s.ref?0x10000u:0u)|(s.abs_off?0x20000u:0u);
}
inline BrakeSetup unpack_brakes(uint32_t v) noexcept {return {(v&0x10000u)!=0,int(v&255u),int((v>>8)&255u),(v&0x20000u)!=0};}
// The slip for an anti-lock that is off: further than a wheel can slip, so it
// never lets the brake go.
inline constexpr float abs_off_target=-99.f;

// The title states a wheel's brake force as a multiple of the car's weight:
// the torque is this times the pedal, the weight and the wheel radius. The reference's
// torque in those units, for a wheel whose tyres have `grip` braking friction.
// `rear_share` is the part of the weight resting on the rear wheels.
inline float ref_brake_force(bool front,float grip,float rear_share,int wheels_on_axle) noexcept {
    if(wheels_on_axle<1||!(grip>0.f&&grip<20.f))return 0.f;
    if(front)return ref_front_brake*grip/float(wheels_on_axle);
    if(!(rear_share>0.f&&rear_share<1.f))return 0.f;
    return ref_rear_brake*grip*rear_share/float(wheels_on_axle);
}
// Where the weight rests, from how far ahead of and behind the centre of mass
// the wheels sit. 0 when it cannot be told.
inline float rear_weight_share(float front_reach,float rear_reach) noexcept {
    if(!(front_reach>0.05f&&front_reach<20.f&&rear_reach>0.05f&&rear_reach<20.f))return 0.f;
    return front_reach/(front_reach+rear_reach);
}

// The player's wheels as the script thread reads them.
inline constexpr int max_brake_wheels=16;
struct BrakeWheel {
    // The wheel, and its drive object, where the title keeps its anti-lock state.
    uintptr_t wheel{},drive{};
    bool front{},abs{};
    // Braking friction of the wheel's tyre, as the title has it.
    float grip{};
};
struct BrakeSet {
    uintptr_t image{};
    int count{};
    std::array<BrakeWheel,max_brake_wheels> wheel{};
    float rear_share{};
    // The title's brake force figure for the car.
    float own_force{};
};

// Saved setups, one per car model: "<model> <front balance> <rear balance>",
// with " 0" after them when the anti-lock is off. A model that is not listed
// keeps the title's brakes.
using BrakeBook=std::map<uint64_t,BrakeSetup>;
inline constexpr size_t max_brake_books=256,max_brake_file=32768;
inline std::optional<BrakeBook> read_brakes(std::string_view text) {
    if(text.size()>max_brake_file)return {};
    BrakeBook book;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-brakes-v1")return {};header=true;continue;}
        if(line.empty())continue;
        uint64_t model{};
        const char* at=line.data();const char* stop=line.data()+line.size();
        const auto m=std::from_chars(at,stop,model,16);
        if(m.ec!=std::errc{}||!model)return {};
        at=m.ptr;int v[2]{};
        for(int& value:v){
            if(at>=stop||*at!=' ')return {};
            const auto r=std::from_chars(at+1,stop,value);
            if(r.ec!=std::errc{})return {};
            at=r.ptr;
        }
        BrakeSetup s{true,v[0],v[1]};
        if(stop-at==2&&at[0]==' '&&at[1]=='0'){s.abs_off=true;at=stop;}
        if(at!=stop||!valid_brakes(s)||book.size()>=max_brake_books||!book.emplace(model,s).second)return {};
    }
    if(!header)return {};
    return book;
}
inline std::string write_brakes(const BrakeBook& book) {
    std::string out="motorsport-brakes-v1\n";
    for(const auto& [model,s]:book){
        if(!model||!s.ref||!valid_brakes(s))continue;
        char text[32];const auto r=std::to_chars(text,text+sizeof(text),model,16);
        out.append(text,r.ptr);
        for(const int v:{s.front,s.rear}){out+=' ';out+=std::to_string(v);}
        if(s.abs_off)out+=" 0";
        out+='\n';
    }
    return out;
}
}

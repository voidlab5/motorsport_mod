#pragma once
// Read-only record of the title's own nitrous on the player's car, one row a
// script tick while the marker enable-nitrous-probe is there. Nothing is
// written to the game. Offsets and what is still unknown:
// docs/NITROUS_RESEARCH.md. The reader is a callable
// `bool(uintptr_t, void*, size_t)` so the tests can stand in for it.
#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace motorsport::nitrous {
// The engine object sits inside the powertrain component, which also holds the
// tank: its level, its capacity and whether it is firing.
inline constexpr uintptr_t engine_in_component=0xf8;
inline constexpr uintptr_t level_offset=0xa4, capacity_offset=0xa8, active_offset=0xac;
// Kept whole, for fields not yet known.
inline constexpr uintptr_t raw_offset=0x90;
inline constexpr size_t raw_bytes=0x60;
// In the engine object. The torque lookup multiplies by 1 + power, adds
// `added`, takes off the two reductions and obeys the cap.
inline constexpr uintptr_t data_offset=0x10, revs_offset=0x34, torque_offset=0x3c, boost_offset=0x44,
    power_offset=0xbc, added_offset=0xc0, reduce1_offset=0xc4, reduce2_offset=0xc8, cap_offset=0xcc;
// In the engine data: the figures the title's nitrous part sets, and the next.
inline constexpr uintptr_t figures_offset=0x58;

struct Sample {
    float level{},capacity{};
    uint8_t active{};
    float revs{},torque{},boost{};
    float power{},added{},reduce1{},reduce2{},cap{};
    std::array<float,4> figures{};
    std::array<uint8_t,raw_bytes> raw{};
};

// False when any part of it cannot be read.
template<class Read> [[nodiscard]] bool read_sample(Read&& read,uintptr_t engine,Sample& out) {
    if(engine<=engine_in_component)return false;
    const uintptr_t component=engine-engine_in_component;
    const auto get=[&read](uintptr_t at,auto& value) {
        return read(at,static_cast<void*>(&value),sizeof(value));
    };
    uintptr_t data{};
    return get(component+level_offset,out.level)&&get(component+capacity_offset,out.capacity)&&
        get(component+active_offset,out.active)&&get(component+raw_offset,out.raw)&&
        get(engine+revs_offset,out.revs)&&get(engine+torque_offset,out.torque)&&get(engine+boost_offset,out.boost)&&
        get(engine+power_offset,out.power)&&get(engine+added_offset,out.added)&&
        get(engine+reduce1_offset,out.reduce1)&&get(engine+reduce2_offset,out.reduce2)&&
        get(engine+cap_offset,out.cap)&&get(engine+data_offset,data)&&data&&
        get(data+figures_offset,out.figures);
}

inline std::string header() {
    return "ms,model,speed_mps,level,capacity,active,revs_rad_s,torque,boost,power,added,reduce1,reduce2,cap,"
           "figure_58,figure_5c,figure_60,figure_64,component_90\n";
}

inline std::string row(uint64_t ms,uint64_t model,float speed,const Sample& s) {
    std::ostringstream out;out.imbue(std::locale::classic());
    out<<ms<<','<<std::hex<<model<<std::dec<<','<<speed<<','<<s.level<<','<<s.capacity<<','<<unsigned(s.active)
       <<','<<s.revs<<','<<s.torque<<','<<s.boost<<','<<s.power<<','<<s.added<<','<<s.reduce1<<','<<s.reduce2
       <<','<<s.cap;
    for(const float figure:s.figures)out<<','<<figure;
    out<<','<<std::hex<<std::setfill('0');
    for(const uint8_t byte:s.raw)out<<std::setw(2)<<unsigned(byte);
    out<<'\n';
    return out.str();
}
}

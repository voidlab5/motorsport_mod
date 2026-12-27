#pragma once
// The reference's downforce on the title's car (docs/AERO_PARTS.md).
//
// The reference game gives a car with aero parts a downforce setting for each end. Its physics
// makes it a force of half the air's density x the frontal area x Cl x speed
// squared, Cl being the setting / 100, and adds a little drag for every step
// above the part's least. The rear range is that of the reference's own rear wing; the
// front range is the one reference gives most cars that have front downforce. The
// frontal area is the median of the reference's cars.
//
// The title has a downforce of its own, which stays: ours is added to it.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>

namespace motorsport {
inline constexpr int downforce_min=5,downforce_max=20;
inline constexpr int front_downforce_default=10,rear_downforce_default=15;

// A sheet's settings. Each counts only while its part is on the car.
struct AeroSetup {
    int front{front_downforce_default},rear{rear_downforce_default};
    bool operator==(const AeroSetup&) const noexcept=default;
};
inline bool valid_downforce(int v) noexcept {return v>=downforce_min&&v<=downforce_max;}
inline bool valid_aero(const AeroSetup& s) noexcept {return valid_downforce(s.front)&&valid_downforce(s.rear);}

// What a car's parts and settings make of its aero: 0 on an end without a part.
struct AeroBuild {
    int front{},rear{};
    bool operator==(const AeroBuild&) const noexcept=default;
};
inline bool changes_aero(const AeroBuild& b) noexcept {return b.front>0||b.rear>0;}
// The builds the mod drives with, one per car model that has any.
using AeroBook=std::map<uint64_t,AeroBuild>;
// The whole build in one word, so the physics step reads it without a lock.
inline uint32_t pack_aero(const AeroBuild& b) noexcept {return uint32_t(b.front&255)|(uint32_t(b.rear&255)<<8);}
inline AeroBuild unpack_aero(uint32_t v) noexcept {return {int(v&255u),int((v>>8)&255u)};}

inline constexpr float air_density=1.2f,ref_frontal_area=1.89f;
// Newtons per (m/s) squared, for a coefficient of 1.
inline constexpr float aero_pressure=0.5f*air_density*ref_frontal_area;
// The reference's drag for downforce: 0.001 of a coefficient a step, taken at 40%.
inline constexpr float drag_per_step=0.001f*0.4f;
inline constexpr float aero_speed_limit=150.f;

struct AeroForce {float front{},rear{},drag{};};
// The forces at a forward speed in m/s: newtons down on each end, and back.
// Nothing backwards or standing.
inline AeroForce aero_force(const AeroBuild& b,float forward_mps) noexcept {
    if(!(forward_mps>0.f)||!std::isfinite(forward_mps))return {};
    const bool front=valid_downforce(b.front),rear=valid_downforce(b.rear);
    const float v=std::min(forward_mps,aero_speed_limit),q=aero_pressure*v*v;
    const int above=(front?b.front-downforce_min:0)+(rear?b.rear-downforce_min:0);
    return {front?q*float(b.front)*0.01f:0.f,rear?q*float(b.rear)*0.01f:0.f,q*float(above)*drag_per_step};
}
}

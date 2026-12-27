#pragma once
#include "gear_setup.hpp"
#include <ostream>

// What the car did, ten times a second while it moves or a pedal is used, so
// that top speed, acceleration and speed per rev come from a file and not from
// reading the screen. Plain data and formatting; no game or host calls.
// tools/drive_report.py reads the file.
namespace motorsport {
struct DriveRow {
    uint64_t id{},tick{},model{};
    float speed{},engine_rpm{},redline_rpm{},throttle{},wheel_rad_s{-1.f},wheel_radius{};
    // Forward gears count from 1; 0 is reverse.
    int gear{};
    bool shifting{},manual{},own{true};
    // The gearing the step ran on.
    GearSetup setup{};
};
inline constexpr uint64_t drive_period_ms=100;
inline constexpr size_t drive_capacity=32;
// A car standing with the pedals up writes nothing.
inline bool drive_row_due(uint64_t now,uint64_t last,float speed,float throttle) noexcept {
    return std::isfinite(speed)&&speed>=0.f&&now>=last+drive_period_ms&&(speed>0.5f||std::abs(throttle)>0.05f);
}
inline constexpr const char* drive_header=
    "tick_ms,model,speed_mps,engine_rpm,redline_rpm,throttle,wheel_rad_s,wheel_radius_m,gear,shifting,manual,own_gearing,final_drive,gear_ratios\n";
inline void write_drive_row(std::ostream& out,const DriveRow& r) {
    out<<r.tick<<','<<std::hex<<r.model<<std::dec<<','<<r.speed<<','<<r.engine_rpm<<','<<r.redline_rpm<<','<<r.throttle<<','<<r.wheel_rad_s<<','<<r.wheel_radius
       <<','<<r.gear<<','<<r.shifting<<','<<r.manual<<','<<r.own<<','<<r.setup.final_drive<<',';
    for(int i=0;i<r.setup.gears&&i<16;++i)out<<(i?";":"")<<r.setup.ratio[i];
    out<<'\n';
}
}

#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace motorsport {
// Index-based, independent of title addresses. Shifting follows Gran
// Turismo 5's paddle rule: a downshift is never refused for engine speed, and
// the revs are capped at the limit instead (engine_rev.hpp).
struct ManualFrame {
    int count{}, minimum{}, maximum{}, engaged{}, wanted{}, first{}, reverse{}, drive_state{};
    float rpm{}, redline{};
    std::array<float,16> ratios{};
    bool gearless{},torque_cut{},stationary{};
    float idle_rpm{};
    // Wheel-side engine speed, when the verified signal is there. Only used
    // to record what a new gear is expected to do.
    bool shaft_valid{};
    float shaft_rpm{};
    // The reference game\'s pause after a shift: no new one yet.
    bool locked{};
    // The car's final gear, which the game multiplies every ratio by.
    float final_drive{};
};
enum class ManualResult { idle, held, up, down, invalid, shifting, boundary, reverse, script_range, expired, disabled, conflict, warmup };
inline const char* manual_result_name(ManualResult r) noexcept {
    switch(r){
    case ManualResult::idle:return "idle";case ManualResult::held:return "held";case ManualResult::up:return "upshift";
    case ManualResult::down:return "downshift";
    case ManualResult::invalid:return "invalid-gear-or-engine";case ManualResult::shifting:return "shift-in-progress";
    case ManualResult::boundary:return "gear-boundary";case ManualResult::reverse:return "reverse-active";
    case ManualResult::script_range:return "script-range-conflict";case ManualResult::expired:return "driver-lease-expired";
    case ManualResult::disabled:return "disabled";case ManualResult::conflict:return "limit-restore-conflict";
    case ManualResult::warmup:return "waiting-for-physics";
    }return "unknown";
}
inline bool valid_manual_frame(const ManualFrame& f) noexcept {
    if(f.gearless||f.count<2||f.count>16||f.first<0||f.first>=f.count||
       f.reverse< -1||f.reverse>=f.first||(f.reverse>=0&&f.reverse+1!=f.first)||f.minimum<0||f.maximum>=f.count||f.minimum>f.maximum||
       f.engaged<0||f.engaged>=f.count||f.wanted<0||f.wanted>=f.count||f.drive_state<0||f.drive_state>4||
       !std::isfinite(f.rpm)||!std::isfinite(f.redline)||f.rpm<0||f.redline<=0||f.redline>50000||f.rpm>50000)return false;
    if(f.reverse>=0&&(!std::isfinite(f.ratios[f.reverse])||f.ratios[f.reverse]>=0))return false;
    for(int i=f.first;i<f.count;++i){
        if(!std::isfinite(f.ratios[i])||f.ratios[i]<=0|| (i>f.first&&f.ratios[i]>=f.ratios[i-1]))return false;
    }
    return (f.engaged==f.reverse||f.engaged>=f.first)&&(f.wanted==f.reverse||f.wanted>=f.first);
}
struct ManualHud {
    bool available{},active{},arming{};
    int engaged{-1},target{-1},first{1},reverse{-1};
    float rpm{},redline{};
    ManualResult reason{ManualResult::idle};
    // Name of the key that switches manual, for the on-screen line.
    const char* key{"F2"};
    bool stalled{};
    // The H-pattern lever has no gear engaged, and how often one would not go in.
    bool neutral{};
    uint32_t refusals{};
    // Whether that was for a gear the car has not got, and how many it has.
    bool missing{};
    int gears{};
};
struct ManualDecision {bool constrain{};int target{-1},minimum{},maximum{};float predicted_rpm{};ManualResult result{ManualResult::idle};};
inline ManualDecision manual_decide(const ManualFrame& f,int target,int delta) noexcept {
    ManualDecision d{};d.target=target;
    if(!valid_manual_frame(f)){d.result=ManualResult::invalid;return d;}
    if(target==-1){
        if(f.engaged!=f.wanted||f.drive_state>2){d.result=ManualResult::shifting;return d;}
        target=f.engaged;
    }
    // Reverse is a gear the player picks like any other, below first.
    const bool in_reverse=f.reverse>=0&&target==f.reverse;
    if((!in_reverse&&target<f.first)||target<f.minimum||target>f.maximum){d.result=ManualResult::script_range;return d;}
    d.target=target;d.result=ManualResult::held;
    const bool settled=f.engaged==f.wanted&&f.drive_state<=2;
    const bool wheels=f.shaft_valid&&std::isfinite(f.shaft_rpm)&&f.shaft_rpm>=0.f&&f.shaft_rpm<=50000.f;
    if(delta){
        if(in_reverse){
            // Shifting up out of reverse selects first, once the car has stopped.
            if(delta==1&&settled&&f.stationary){d.target=f.first;d.result=ManualResult::up;}
            else d.result=ManualResult::reverse;
        }
        else if(!settled||f.engaged!=target||f.locked)d.result=ManualResult::shifting;
        else if(delta!=1&&delta!=-1)d.result=ManualResult::invalid;
        // And down out of first selects reverse, once it has stopped.
        else if(delta==-1&&target==f.first&&f.reverse>=0){
            if(!f.stationary)d.result=ManualResult::reverse;
            else if(f.reverse<f.minimum)d.result=ManualResult::boundary;
            else {d.target=f.reverse;d.result=ManualResult::down;}
        }
        else {
            const int next=target+delta;
            if(next<f.first||next<f.minimum||next>f.maximum)d.result=ManualResult::boundary;
            else {
                if(delta<0)d.predicted_rpm=(wheels?f.shaft_rpm:f.rpm)*f.ratios[next]/f.ratios[f.engaged];
                d.target=next;d.result=delta<0?ManualResult::down:ManualResult::up;
            }
        }
    }
    if(d.target<f.minimum||d.target>f.maximum){d.result=ManualResult::script_range;return d;}
    // Only the selected gear is open to the title. Left open below first, any
    // brake held at a standstill puts the car back in reverse, where the
    // accelerator key brakes and the car will not move off.
    d.maximum=d.target;d.minimum=d.target;
    d.constrain=true;return d;
}
// The H-pattern lever: 0 neutral, -1 reverse, 1 up to the sixth. As the
// reference game asks, a gear goes in only with the clutch open, and reverse
// only standing still.
struct Lever {
    int in{};          // the lever position whose gear is engaged
    int refused{};     // the last one that would not go in
    uint32_t refusals{};
    bool missing{};    // the last refusal: the car has no such gear
};
// How many forward gears the car's gearbox has.
inline int forward_gears(const ManualFrame& f) noexcept {return f.count>f.first?f.count-f.first:0;}
// The gearbox index to keep the car in, or -1 for neutral. The lever reaches
// only the gears this car has.
inline int lever_gear(Lever& s,const ManualFrame& f,int lever,bool clutch_open) noexcept {
    if(!lever){s.in=0;s.refused=0;return -1;}
    const bool has=lever>0?lever<=forward_gears(f):f.reverse>=0;
    const int index=lever<0?f.reverse:f.first+lever-1;
    const bool there=has&&index>=f.minimum&&index<=f.maximum;
    if(there&&s.in==lever)return index;
    if(there&&clutch_open&&(lever>0||f.stationary)){s.in=lever;s.refused=0;return index;}
    if(s.refused!=lever){s.refused=lever;++s.refusals;s.missing=!has;}
    s.in=0;
    return -1;
}
// Keeps the car in the lever's gear; a negative gear is neutral, which keeps
// whatever the gearbox has in while the drivetrain is left open.
inline ManualDecision manual_select(const ManualFrame& f,int target,int gear) noexcept {
    ManualDecision d{};d.target=target;
    if(!valid_manual_frame(f)){d.result=ManualResult::invalid;return d;}
    if(target==-1){
        if(f.engaged!=f.wanted||f.drive_state>2){d.result=ManualResult::shifting;return d;}
        target=f.engaged;d.target=target;
    }
    if(gear<0)gear=target;
    if(gear<f.minimum||gear>f.maximum||(gear<f.first&&gear!=f.reverse)){d.result=ManualResult::script_range;return d;}
    d.result=gear>target?ManualResult::up:gear<target?ManualResult::down:ManualResult::held;
    d.target=gear;d.minimum=gear;d.maximum=gear;
    d.constrain=true;return d;
}
}



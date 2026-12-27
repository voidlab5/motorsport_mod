#pragma once
// The physics side of the brakes. The title asks 0x145192da0 for each wheel's
// brake force (rcx wheel, xmm1 pedal), then, on a wheel with anti-lock, runs
// 0x1402c57a0 with the slip it is to hold. The mod answers the first and
// scales the slip of the second, for the player's wheels only.
#include "brakes.hpp"
#include <windows.h>
#include <atomic>
#include <cmath>
#include <ostream>

namespace motorsport {
// Which axle of the player's car an address belongs to: 0 front, 1 rear, -1
// not ours. Entries have bit 0 set for a front one.
template<class Slots>
inline int brake_axle(const Slots& slots,uintptr_t at) noexcept {
    if(!at)return -1;
    for(const auto& slot:slots){
        const uintptr_t v=slot.load(std::memory_order_relaxed);
        if((v&~uintptr_t(1))==at)return (v&1u)?0:1;
    }
    return -1;
}

// Where a wheel keeps what the two routines read.
inline constexpr uintptr_t wheel_kind=0x1160,wheel_handling=0x1170,wheel_drive=0x1188,
    wheel_state=0x1190,wheel_options=0x1198,wheel_position=0x11b4;
inline constexpr uintptr_t handling_brake_force=0xb4,handling_abs=0xd8,kind_class=0xfa;
// A forced brake figure, no brake, an automatic one.
inline constexpr uint64_t state_forced=0x20000000,state_no_brake=4,state_auto=8;
inline constexpr uint64_t option_abs=0x100000;

struct WheelBrakeTraits {
    // The pedal works this wheel the ordinary way.
    bool pedal{},abs{};
};
// False when the wheel cannot be read.
inline bool wheel_brake_traits(uintptr_t wheel,WheelBrakeTraits& out) noexcept {
    if(!wheel)return false;
    __try {
        const auto state=*reinterpret_cast<const uint64_t*>(wheel+wheel_state);
        const auto options=*reinterpret_cast<const uint64_t*>(wheel+wheel_options);
        const auto kind=*reinterpret_cast<const uintptr_t*>(wheel+wheel_kind);
        const auto handling=*reinterpret_cast<const uintptr_t*>(wheel+wheel_handling);
        if(!kind||!handling)return false;
        out.pedal=(state&(state_forced|state_no_brake|state_auto))==0&&*reinterpret_cast<const uint8_t*>(kind+kind_class)!=8;
        out.abs=(options&option_abs)!=0&&(state&state_forced)==0&&*reinterpret_cast<const float*>(handling+handling_abs)>0.f;
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// The wheel's brake force under the reference's rule. `full` is ref_brake_force for the
// wheel. False leaves the title's figure.
inline bool ref_wheel_brake(float pedal,float full,int balance,bool abs,float& out) noexcept {
    // Written so that a NaN fails.
    if(!(pedal>0.f&&pedal<=2.f)||!(full>0.f&&full<60.f)||!valid_balance(balance))return false;
    const float foot=std::min(pedal,1.f);
    out=(abs?foot:std::min(foot*ref_pedal_share(balance),1.f))*full;
    return true;
}
// The slip the anti-lock is to hold: the title's figure is minus the tyre's
// peak slip.
inline float ref_abs_target(float target,int balance,bool front) noexcept {
    if(!(target<0.f&&target>-100.f)||!valid_balance(balance))return target;
    return target*ref_slip_share(balance,front);
}

struct BrakeSample {
    uint64_t tick{};
    int axle{},balance{};
    bool abs{};
    // The pedal, the title's figure for the wheel and the one used.
    float pedal{},own{},used{};
};
inline const char* brake_trace_header() noexcept {return "tick_ms,axle,balance,abs,pedal,own_force,used_force\n";}
inline void brake_trace_row(std::ostream& out,const BrakeSample& s) {
    out<<s.tick<<','<<s.axle<<','<<s.balance<<','<<(s.abs?1:0)<<','<<s.pedal<<','<<s.own<<','<<s.used<<'\n';
}
}

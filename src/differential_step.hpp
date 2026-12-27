#pragma once
// The physics step's side of the differential: what one call of the title's
// torque limit reads and writes. Kept apart from differential.hpp, which the
// menu includes, so that Windows headers stay out of it.
#include "differential.hpp"
#include <windows.h>
#include <ostream>

namespace motorsport {
// What the physics step knows about one call, read from the title's memory.
struct DiffCall {
    uintptr_t state{};
    // -1 while the gear turns the wheels backwards, else 1.
    float direction{1.f};
};
// True when this step belongs to the car whose gearbox is given. The direction
// is read as the title reads it (0x144ec73e0): the ratio counts only while
// gearbox+0xd4 is positive.
inline bool diff_call(uintptr_t ctx,uintptr_t gearbox,DiffCall& out) noexcept {
    if(!ctx||!gearbox)return false;
    __try {
        const auto state=*reinterpret_cast<const uintptr_t*>(ctx+0x10);
        if(!state||*reinterpret_cast<const uintptr_t*>(state+0x2a8)!=gearbox)return false;
        const bool geared=*reinterpret_cast<const int*>(gearbox+0xd4)>0;
        const float ratio=geared?*reinterpret_cast<const float*>(gearbox+0x84):1.f;
        out={state,ratio<0.f?-1.f:1.f};
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

// What one call came to, for the player's car.
struct DiffApplied {
    DiffCall call{};
    // The axle's torque in the gear's direction (positive: the engine drives),
    // the title's own limit and the one it is left with.
    float torque{},own{},used{};
    bool custom{};
};
// Right after the title has put its own limit in *out: on the player's car a
// custom axle gets the reference's instead. `wheel_torque` is the title's figure, signed
// the way the wheels turn, so it is negative while driving backwards. False,
// with nothing written, for another car or the centre.
inline bool diff_apply(uintptr_t ctx,uintptr_t gearbox,const DiffSetup& setup,float wheel_torque,uint32_t axle,float* out,
                       DiffApplied& done) noexcept {
    if(axle>1||!out||!diff_call(ctx,gearbox,done.call))return false;
    const AxleSetup& a=axle?setup.rear:setup.front;
    done.custom=a.custom;done.torque=done.call.direction*wheel_torque;
    __try {
        done.own=done.used=*out;
        if(a.custom&&std::isfinite(done.torque)){done.used=ref_lock_limit(a,done.torque);*out=done.used;}
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

// The title sometimes locks an axle solid, and each step asks this same limit
// whether to let go: it does once the torque the axle puts into the road is
// larger (0x1404e2a60). For a custom axle the answer is set to nothing, so the
// lock lets go under any torque and the coupling, with the reference's limit, decides
// from the two wheels' own speeds. An axle the car's data locks (handling+0x80,
// +0x98) stays locked, as does the title's other unlimited mode (block+0x33).
inline bool diff_release(uintptr_t ctx,uintptr_t gearbox,const DiffSetup& setup,uint32_t axle,float* out) noexcept {
    DiffCall call{};
    if(axle>1||!out||!diff_call(ctx,gearbox,call))return false;
    if(!(axle?setup.rear:setup.front).custom)return false;
    __try {
        const auto vehicle=*reinterpret_cast<const uintptr_t*>(ctx+8);
        const auto handling=*reinterpret_cast<const uintptr_t*>(vehicle+0x38);
        if(*reinterpret_cast<const uint8_t*>(handling+0x80+uintptr_t(axle)*0x18)||
           *reinterpret_cast<const uint8_t*>(call.state+0x1070+uintptr_t(axle)*0x34+0x33)==1)return false;
        *out=0.f;
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

// One axle as the title's differential is about to see it, for the trace.
struct DiffSample {
    uint64_t tick{};
    uint32_t axle{};
    float direction{},input{},native{},used{};
    // Left and right: wheel speed, speed predicted without the differential,
    // drive torque, and what the differential gave each wheel last time.
    std::array<float,2> speed{},predicted{},drive{},moved{};
};
// Fills the wheel figures from the two records of this axle. False when the
// axle does not have one record for each side.
inline bool diff_axle_read(uintptr_t state,uint32_t axle,DiffSample& s) noexcept {
    __try {
        const auto records=*reinterpret_cast<const uint32_t*>(state+0x6c4);
        if(axle>1||records>16)return false;
        unsigned seen=0;
        for(uint32_t i=0;i<records;++i){
            const auto at=state+0x6d0+uintptr_t(i)*0x70;
            if(*reinterpret_cast<const uint32_t*>(at+0x24)!=axle)continue;
            const auto side=*reinterpret_cast<const uint32_t*>(at+0x28);
            if(side>1||(seen&(1u<<side)))return false;
            seen|=1u<<side;
            s.speed[side]=*reinterpret_cast<const float*>(at+0x14);
            s.predicted[side]=*reinterpret_cast<const float*>(at+0x18);
            s.drive[side]=*reinterpret_cast<const float*>(at+0x2c);
        }
        const auto block=state+0x1070+uintptr_t(axle)*0x34;
        s.moved={*reinterpret_cast<const float*>(block+0x18),*reinterpret_cast<const float*>(block+0x1c)};
        return seen==3u;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline const char* diff_trace_header() noexcept {
    return "tick_ms,axle,direction,input_nm,own_limit_nm,used_limit_nm,speed_l,speed_r,predicted_l,predicted_r,drive_l,drive_r,moved_l,moved_r\n";
}
inline void diff_trace_row(std::ostream& out,const DiffSample& s) {
    out<<s.tick<<','<<s.axle<<','<<s.direction<<','<<s.input<<','<<s.native<<','<<s.used;
    for(const auto* pair:{&s.speed,&s.predicted,&s.drive,&s.moved})out<<','<<(*pair)[0]<<','<<(*pair)[1];
    out<<'\n';
}
}

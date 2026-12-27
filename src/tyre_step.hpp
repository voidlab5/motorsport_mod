#pragma once
// The physics side of the tyre grades: what one call of the title's grip
// routine (0x144ea9e50) leaves behind and how a grade changes it. It writes two
// pairs, peak friction and sliding friction, cornering then braking and drive:
//
//   peak  = mu_peak  x tyre+0x20 x axis x (surface, load, pedals, tyre+0x100)
//   slide = mu_slide x tyre+0x24 x axis x (the same)
//   axis  = cornering:    tyre+0x2c x data+0x1c
//           longitudinal: tyre+0x28 x data+0x18
//
// data is the pointer at tyre+8; mu_peak is data+0x10, or what tyre+0x10 points
// at when that is above zero. docs/TYRE_RESEARCH.md.
#include "tyres.hpp"
#include <windows.h>
#include <cmath>
#include <ostream>

namespace motorsport {
// Which axle of the player's car a tyre is on: 0 front, 1 rear, -1 not ours.
// Entries are tyre addresses with bit 0 set for a front one.
template<class Slots>
inline int tyre_axle(const Slots& slots,uintptr_t tyre) noexcept {
    if(!tyre)return -1;
    for(const auto& slot:slots){
        const uintptr_t v=slot.load(std::memory_order_relaxed);
        if((v&~uintptr_t(1))==tyre)return (v&1u)?0:1;
    }
    return -1;
}

// The car's own peak friction on a level dry road at its resting load: what a
// grade takes the place of.
struct TyreCar {float cornering{},longitudinal{};};
// False when the tyre cannot be read or its figures are not plausible.
inline bool tyre_car(uintptr_t tyre,TyreCar& out) noexcept {
    if(!tyre)return false;
    __try {
        const auto data=*reinterpret_cast<const uintptr_t*>(tyre+8);
        if(!data)return false;
        const auto other=*reinterpret_cast<const uintptr_t*>(tyre+0x10);
        float mu=*reinterpret_cast<const float*>(data+0x10);
        if(other){const float v=*reinterpret_cast<const float*>(other);if(v>0.f)mu=v;}
        mu*=*reinterpret_cast<const float*>(tyre+0x20);
        const float cornering=mu**reinterpret_cast<const float*>(tyre+0x2c)**reinterpret_cast<const float*>(data+0x1c);
        const float longitudinal=mu**reinterpret_cast<const float*>(tyre+0x28)**reinterpret_cast<const float*>(data+0x18);
        // Written so that a NaN fails.
        if(!(cornering>0.05f&&cornering<20.f&&longitudinal>0.05f&&longitudinal<20.f))return false;
        out={cornering,longitudinal};
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

struct TyreApplied {
    // The car's own figures, and the tyre's factor at +0x100 (meaning not
    // established).
    float own_a{},own_b{},factor{};
    // Peak and slide, cornering and then longitudinal, as the title is left
    // with them.
    float peak_a{},peak_b{},slide_a{},slide_b{};
    bool replaced{};
};
// Right after the title has written its two pairs. A grade puts the reference's number in
// place of the car's own in each direction by scaling peak and slide together,
// so the title's slip curve, its sliding to peak ratio and its load, pedal and
// surface factors stay. Grade 0 only reads. False, with nothing written, when
// the tyre cannot be read.
inline bool tyre_apply(uintptr_t tyre,int grade,float* peak,float* slide,TyreApplied& done) noexcept {
    TyreCar car{};
    if(!peak||!slide||!valid_grade(grade)||!tyre_car(tyre,car))return false;
    __try {
        done.own_a=car.cornering;done.own_b=car.longitudinal;done.factor=*reinterpret_cast<const float*>(tyre+0x100);
        if(grade){
            const float k[2]{grade_cornering(grade)/car.cornering,grade_cornering(grade)*grade_longitudinal_share(grade)/car.longitudinal};
            for(int i=0;i<2;++i){peak[i]*=k[i];slide[i]*=k[i];}
            done.replaced=true;
        }
        done.peak_a=peak[0];done.peak_b=peak[1];done.slide_a=slide[0];done.slide_b=slide[1];
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

struct TyreSample {
    uint64_t tick{};
    int axle{},grade{};
    // From the wheel solver, which passes the wheel's true load; the other
    // call passes 1.
    bool solver{};
    float load{};
    TyreApplied figures{};
};
inline const char* tyre_trace_header() noexcept {
    return "tick_ms,axle,grade,solver,load,factor,own_corner,own_long,peak_corner,peak_long,slide_corner,slide_long\n";
}
inline void tyre_trace_row(std::ostream& out,const TyreSample& s) {
    const auto& f=s.figures;
    out<<s.tick<<','<<s.axle<<','<<s.grade<<','<<s.solver<<','<<s.load<<','<<f.factor<<','<<f.own_a<<','<<f.own_b
       <<','<<f.peak_a<<','<<f.peak_b<<','<<f.slide_a<<','<<f.slide_b<<'\n';
}
}

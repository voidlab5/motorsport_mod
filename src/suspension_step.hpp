#pragma once
// The physics side of the suspension. The title's suspension step
// (0x145193320) asks, for each strut, the spring force (0x145193d10) and the
// damper force (0x145193dd0), then moves load between the two struts of an
// axle for the anti-roll bar (0x145193f70). The mod goes round the step to
// note which struts are the player's, and changes the three answers for them.
#include "suspension.hpp"
#include <windows.h>
#include <atomic>
#include <ostream>

namespace motorsport {
inline constexpr int max_struts=16;
// Where the step's context, the vehicle and the wheels keep what is read.
inline constexpr uintptr_t context_vehicle=0x8,context_state=0x10,
    vehicle_strut_count=0x60,vehicle_wheel_count=0x64,vehicle_wheels=0x2e8,vehicle_wheel_strut=0x398,
    state_struts=0x350,strut_entry_size=0x28,strut_entry_strut=0x8,strut_entry_force=0x20,
    strut_weight_a=0x40,strut_weight_b=0x44,strut_travel=0x3c,wheel_fore_aft=0x11b4;

// The struts of one of the player's cars, for the length of one suspension
// step on one thread. Axle 0 front, 1 rear.
struct StrutSet {
    struct Strut {uintptr_t strut{},entry{};int axle{};};
    int count{};
    std::array<Strut,max_struts> struts{};
    std::array<AxleSuspension,2> setup{};
    [[nodiscard]] int index_of(uintptr_t strut) const noexcept {
        for(int i=0;i<count;++i)if(struts[size_t(i)].strut==strut)return i;
        return -1;
    }
    // By the address of a strut's force, which the anti-roll bar is given.
    [[nodiscard]] int index_of_force(uintptr_t force) const noexcept {
        for(int i=0;i<count;++i)if(struts[size_t(i)].entry+strut_entry_force==force)return i;
        return -1;
    }
    [[nodiscard]] int axle_of(uintptr_t strut) const noexcept {
        const int i=index_of(strut);return i<0?-1:struts[size_t(i)].axle;
    }
    [[nodiscard]] int axle_of_force(uintptr_t force) const noexcept {
        const int i=index_of_force(force);return i<0?-1:struts[size_t(i)].axle;
    }
};
// Fills `out` when the step is for the car whose wheels are listed. False,
// with `out` empty, for any other car or when something cannot be read. A
// strut is a front one when a wheel on it is ahead of the centre of mass.
template<class Slots>
inline bool gather_struts(uintptr_t context,const Slots& wheels,StrutSet& out) noexcept {
    out.count=0;
    if(!context)return false;
    __try {
        const auto vehicle=*reinterpret_cast<const uintptr_t*>(context+context_vehicle);
        if(!vehicle)return false;
        const int wheel_count=*reinterpret_cast<const int*>(vehicle+vehicle_wheel_count);
        if(wheel_count<1||wheel_count>max_struts)return false;
        const auto first=*reinterpret_cast<const uintptr_t*>(vehicle+vehicle_wheels);
        bool ours=false;
        for(const auto& slot:wheels){
            const uintptr_t v=slot.load(std::memory_order_relaxed);
            if(v&&v==first){ours=true;break;}
        }
        if(!ours)return false;
        const int struts=*reinterpret_cast<const int*>(vehicle+vehicle_strut_count);
        const auto state=*reinterpret_cast<const uintptr_t*>(context+context_state);
        if(!state||struts<1||struts>max_struts)return false;
        for(int i=0;i<struts;++i){
            const uintptr_t entry=state+state_struts+uintptr_t(i)*strut_entry_size;
            const auto strut=*reinterpret_cast<const uintptr_t*>(entry+strut_entry_strut);
            if(!strut){out.count=0;return false;}
            bool front=false,found=false;
            for(int w=0;w<wheel_count;++w){
                if(*reinterpret_cast<const uint32_t*>(vehicle+vehicle_wheel_strut+uintptr_t(w)*4)!=uint32_t(i))continue;
                const auto wheel=*reinterpret_cast<const uintptr_t*>(vehicle+vehicle_wheels+uintptr_t(w)*8);
                if(!wheel){out.count=0;return false;}
                found=true;
                if(*reinterpret_cast<const float*>(wheel+wheel_fore_aft)>=0.f)front=true;
            }
            if(!found)continue;
            out.struts[size_t(out.count++)]={strut,entry,front?0:1};
        }
        return out.count>0;
    }__except(EXCEPTION_EXECUTE_HANDLER){out.count=0;return false;}
}
// Each wheel's direction in the step, a unit vector in the world, and its
// place across the car.
inline constexpr uintptr_t vehicle_wheel_forward=0x1d70,wheel_across=0x1200;
// The toe each axle is stepped with, in degrees per wheel, positive toe-in:
// half the angle between its two wheels' directions about the world's up (a
// level car). False when it cannot be read.
inline bool stepped_toe(uintptr_t context,std::array<float,2>& degrees) noexcept {
    degrees={};
    __try {
        const auto vehicle=*reinterpret_cast<const uintptr_t*>(context+context_vehicle);
        if(!vehicle)return false;
        const int count=*reinterpret_cast<const int*>(vehicle+vehicle_wheel_count);
        if(count<1||count>max_struts)return false;
        int left[2]{-1,-1},right[2]{-1,-1};
        for(int i=0;i<count;++i){
            const auto wheel=*reinterpret_cast<const uintptr_t*>(vehicle+vehicle_wheels+uintptr_t(i)*8);
            if(!wheel)return false;
            const int axle=*reinterpret_cast<const float*>(wheel+wheel_fore_aft)>=0.f?0:1;
            const float x=*reinterpret_cast<const float*>(wheel+wheel_across);
            (x<0.f?left:right)[axle]=i;
        }
        for(int axle=0;axle<2;++axle){
            if(left[axle]<0||right[axle]<0)continue;
            const auto* l=reinterpret_cast<const float*>(vehicle+vehicle_wheel_forward+uintptr_t(left[axle])*0x10);
            const auto* r=reinterpret_cast<const float*>(vehicle+vehicle_wheel_forward+uintptr_t(right[axle])*0x10);
            const float cross=l[0]*r[1]-l[1]*r[0],dot=l[0]*r[0]+l[1]*r[1];
            if(!std::isfinite(cross)||!std::isfinite(dot))return false;
            degrees[size_t(axle)]=std::atan2(cross,dot)*0.5f*180.f/3.14159265f;
        }
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// The weight a strut carries standing, in newtons, and its travel in metres.
inline bool strut_load(uintptr_t strut,float mass,float gravity,float& load,float& travel) noexcept {
    if(!strut)return false;
    __try {
        load=(*reinterpret_cast<const float*>(strut+strut_weight_a)+*reinterpret_cast<const float*>(strut+strut_weight_b))*mass*gravity;
        travel=*reinterpret_cast<const float*>(strut+strut_travel);
        // Written so that a NaN fails.
        return load>1.f&&load<1e7f&&travel>0.005f&&travel<5.f;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// The spring force with the rate changed by `share` of the car's own. A power
// law around the standing load: at that load the force is the same and the
// rate is `share` times the title's, so the car keeps its height, and there is
// no force where the title has none.
inline float tuned_spring(float force,float load,float share) noexcept {
    if(!(force>0.f))return 0.f;
    if(!(load>0.f)||!(share>0.f)||share==1.f)return force;
    const float out=load*std::pow(force/load,share);
    return std::isfinite(out)?out:force;
}
// Raising the car is asking the spring for the force it would give with the
// wheel that much further in.
inline float tuned_compression(float compression,int height_mm) noexcept {return compression+float(height_mm)*0.001f;}
// The damper force at a level. The title counts a positive speed as
// compression, and never lets the damper pull harder than the spring pushes.
inline float tuned_damper(float force,float speed,float spring,bool front,const AxleSuspension& a) noexcept {
    const bool compression=speed>0.f;
    const float out=force*damper_factor(front,compression,compression?a.compression:a.extension)*
        float(compression?a.damp_compression:a.damp_extension)*0.01f;
    if(!std::isfinite(out))return force;
    return std::isfinite(spring)?std::max(out,-spring):out;
}
// A spring rate as reference writes it, kgf per mm.
inline float spring_rate_kgf_mm(float load,float travel) noexcept {return travel>0.f?load/travel/9806.65f:0.f;}

struct SuspensionSample {
    uint64_t tick{};
    int axle{};
    float compression{},speed{},load{},own_spring{},spring{},own_damper{},damper{};
    // How much further in one strut of the axle is than the other, as last
    // seen: how far the body leans.
    float lean_mm{};
};
inline const char* suspension_trace_header() noexcept {
    return "tick_ms,axle,compression_m,speed_mps,standing_n,own_spring_n,spring_n,own_damper_n,damper_n,lean_mm\n";
}
inline void suspension_trace_row(std::ostream& out,const SuspensionSample& s) {
    out<<s.tick<<','<<s.axle<<','<<s.compression<<','<<s.speed<<','<<s.load<<','<<s.own_spring<<','<<s.spring
       <<','<<s.own_damper<<','<<s.damper<<','<<s.lean_mm<<'\n';
}
}

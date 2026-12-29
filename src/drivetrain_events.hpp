#pragma once
// Stage 11: Exhaust decel/shift/2-step audio events and optional mechanical
// over-rev engine wear (EV-excluded, unrestricted downshifts preserved, repairable
// through existing GT Auto). Native audio calls validate 1.0.2.1 prologues first
// and flow through 0x1408407b0 so EngineAudio never doubles audio.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#ifdef _WINUSER_
#include "call_patch.hpp"
#endif

namespace motorsport::drivetrain {

// Verified GTA VI 1.0.2.1 exhaust event hashes.
inline constexpr uint32_t exhaust_lift_hash=0xd09ae492u;
inline constexpr uint32_t exhaust_crackle_hash=0xf57e41c7u;
inline constexpr uint32_t exhaust_pop_hash=0x5f6b9093u;

struct ExhaustEvent {
    uint32_t hash{};
    float intensity{};
};

struct ExhaustInput {
    uint64_t now_ms{};
    bool is_ice{};       // false for EVs (tank <= 0 or single-speed gearless)
    bool engine_running{};
    float rpm{};
    float redline{};
    float throttle{};    // 0..1
    float speed_mps{};
    int gear{};          // 1..N forward
    bool two_step_active{};
    int mode{};          // 0=off, 1=subtle, 2=sport, 3=loud
};

class ExhaustPopController {
public:
    std::optional<ExhaustEvent> step(const ExhaustInput& in) noexcept {
        const int mode=std::clamp(in.mode,0,3);
        if(mode==0||!in.is_ice||!in.engine_running||!(in.redline>500.f)||!std::isfinite(in.rpm+in.throttle+in.speed_mps)){
            pending_=0;prev_throttle_=0.f;prev_gear_=in.gear;
            return std::nullopt;
        }
        const float rpm_frac=in.rpm/in.redline;
        const float base_int=mode==1?0.45f:mode==2?0.75f:1.0f;
        const int max_burst=mode==1?2:mode==2?3:5;

        // 1. Two-step launch bounce pop.
        if(in.two_step_active&&in.now_ms>=next_pop_ms_){
            next_pop_ms_=in.now_ms+110;
            prev_throttle_=in.throttle;prev_gear_=in.gear;
            return ExhaustEvent{exhaust_pop_hash,base_int};
        }

        // 2. Upshift pop at high RPM.
        if(prev_gear_>=1&&in.gear>prev_gear_&&rpm_frac>=0.62f&&in.speed_mps>=4.f&&in.now_ms>=cooldown_ms_){
            cooldown_ms_=in.now_ms+300;
            next_pop_ms_=in.now_ms+90;
            prev_throttle_=in.throttle;prev_gear_=in.gear;
            return ExhaustEvent{exhaust_pop_hash,std::min(1.f,base_int*0.95f)};
        }

        // 3. Throttle-lift overrun burst.
        const bool lifted=prev_throttle_>=0.32f&&in.throttle<=0.08f;
        if(lifted&&rpm_frac>=0.50f&&in.speed_mps>=4.f&&in.now_ms>=cooldown_ms_){
            pending_=max_burst;
            burst_int_=base_int*std::clamp((rpm_frac-0.42f)/0.45f,0.4f,1.f);
            next_pop_ms_=in.now_ms+65;
            cooldown_ms_=in.now_ms+650;
        }
        // Cancel remaining overrun burst if driver gets back on throttle or slows down.
        if(in.throttle>0.18f||rpm_frac<0.32f||in.speed_mps<2.f)pending_=0;

        prev_throttle_=in.throttle;
        prev_gear_=in.gear;

        if(pending_>0&&in.now_ms>=next_pop_ms_){
            --pending_;
            const uint32_t h=(pending_==0)?exhaust_lift_hash:((pending_&1)?exhaust_crackle_hash:exhaust_pop_hash);
            next_pop_ms_=in.now_ms+85+uint64_t((pending_*23)%55);
            return ExhaustEvent{h,std::clamp(burst_int_,0.15f,1.f)};
        }
        return std::nullopt;
    }

    void reset() noexcept {*this=ExhaustPopController{};}

private:
    float prev_throttle_{};
    int prev_gear_{};
    int pending_{};
    float burst_int_{};
    uint64_t next_pop_ms_{},cooldown_ms_{};
};

// Optional mechanical over-rev engine wear (Stage 11). Never refuses downshifts;
// accumulates gentle GTA engine-health wear (0..1000 scale) when an ICE car runs
// above 1.02 * redline, repairable through existing GT Auto.
inline float overrev_health_loss(float rpm,float redline,bool is_ice,bool engine_running,
                                 float dt_s,int strength_pct) noexcept {
    if(strength_pct<=0||!is_ice||!engine_running||!(redline>500.f)||
       !std::isfinite(rpm+redline+dt_s)||dt_s<=0.f||dt_s>0.5f)return 0.f;
    const float over=(rpm/redline)-1.02f;
    if(over<=0.f)return 0.f;
    const float scale=std::clamp(float(strength_pct)*0.01f,0.f,1.f);
    // Gentle quadratic curve: 10% over redline for 1 s at 100% strength loses ~35 / 1000 health.
    const float rate=std::min(120.f,scale*(150.f*over+2000.f*over*over));
    return std::clamp(rate*dt_s,0.f,60.f);
}

#ifdef _WINUSER_
// Fires a native GTA VI 1.0.2.1 exhaust audio event on the game script thread.
// Validates all 6 function prologues once per image before calling; if any
// byte mismatches, safely returns false without touching memory.
inline bool trigger_native_exhaust_event(uintptr_t image,uint32_t veh_handle,uint32_t hash,float intensity) noexcept {
    if(!image||!veh_handle||!hash||!std::isfinite(intensity))return false;
    constexpr uintptr_t audio_comp_rva=0x506c3d0;
    constexpr uintptr_t audio_ent_rva=0x7a0c50;
    constexpr uintptr_t exhaust_fn_rva=0x8407b0;
    constexpr uintptr_t audio_init_rva=0x52b3070;
    constexpr uintptr_t audio_append_rva=0x544b920;
    constexpr uintptr_t audio_dtor_rva=0x4de1380;
    constexpr uint32_t intensity_key=0xefcd993du;
    constexpr uintptr_t audio_engine_off=0x68;
    constexpr size_t dtor_off=0x37a;

    static uintptr_t verified_image=0;
    static bool verified_ok=false;
    if(verified_image!=image){
        constexpr uint8_t p_comp[]={0xe9,0x4b,0x6d,0xd6,0xff};
        constexpr uint8_t p_ent[]={0x48,0x83,0xec,0x28,0x48,0x85,0xc9,0x75};
        constexpr uint8_t p_fire[]={0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57};
        constexpr uint8_t p_init[]={0x56,0x57,0x48,0x83,0xec,0x28,0xc5,0xfa};
        constexpr uint8_t p_app[]={0xc5,0xf9,0x7e,0xd0,0x25,0xff,0xff,0xff};
        constexpr uint8_t p_dtor[]={0xe9,0x0b,0x00,0x00,0x00};
        verified_ok=bytes_match(image+audio_comp_rva,p_comp,sizeof(p_comp))&&
                    bytes_match(image+audio_ent_rva,p_ent,sizeof(p_ent))&&
                    bytes_match(image+exhaust_fn_rva,p_fire,sizeof(p_fire))&&
                    bytes_match(image+audio_init_rva,p_init,sizeof(p_init))&&
                    bytes_match(image+audio_append_rva,p_app,sizeof(p_app))&&
                    bytes_match(image+audio_dtor_rva,p_dtor,sizeof(p_dtor));
        verified_image=image;
    }
    if(!verified_ok)return false;

    using GetCompFn=void*(*)(uint32_t);
    using GetEntFn=void*(*)(void*);
    using InitFn=void(*)(uint8_t*);
    using AppendFn=void(*)(uint8_t*,uint32_t,float,uint8_t);
    using FireFn=void(*)(void*,uint32_t,const uint8_t*);
    using DtorFn=void(*)(uint8_t*);
    const auto ptr_ok=[](uintptr_t p){return p>=0x10000ULL&&p<0x800000000000ULL;};

    __try {
        void* comp=reinterpret_cast<GetCompFn>(image+audio_comp_rva)(veh_handle);
        if(!ptr_ok(reinterpret_cast<uintptr_t>(comp)))return false;
        void* ent=reinterpret_cast<GetEntFn>(image+audio_ent_rva)(comp);
        if(!ptr_ok(reinterpret_cast<uintptr_t>(ent)))return false;
        const uintptr_t engine_audio=*reinterpret_cast<const uintptr_t*>(reinterpret_cast<uintptr_t>(ent)+audio_engine_off);
        if(!ptr_ok(engine_audio))return false;
        alignas(32) uint8_t params[0x400]{};
        reinterpret_cast<InitFn>(image+audio_init_rva)(params);
        reinterpret_cast<AppendFn>(image+audio_append_rva)(params,intensity_key,std::clamp(intensity,0.05f,1.f),1);
        reinterpret_cast<FireFn>(image+exhaust_fn_rva)(reinterpret_cast<void*>(engine_audio),hash,params);
        reinterpret_cast<DtorFn>(image+audio_dtor_rva)(params+dtor_off);
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){
        return false;
    }
}
#endif

}

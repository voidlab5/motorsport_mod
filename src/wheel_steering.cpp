#include "wheel_steering.hpp"
#include "call_patch.hpp"
#include "entry_hook.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>

namespace motorsport::wheel {
namespace {

// Verified GTA VI 1.0.2.1 RVAs.
constexpr uintptr_t steer_set_rva=0x5135ca0;
constexpr uintptr_t cabin_driver_site_rva=0x3d6cad3;
constexpr uintptr_t cabin_driver_target_rva=0x528a840;
constexpr uintptr_t cabin_vehicle_site_rva=0x3d00c4e;
constexpr uintptr_t cabin_mailbox_site_rva=0x3d00ca0;
constexpr uintptr_t cabin_bone_target_rva=0x528a820;

constexpr uintptr_t veh_model_off=0x20;
constexpr uintptr_t model_wheel_scale_off=0x218;
constexpr uint64_t fresh_ms=120;
constexpr float max_anim_rad=6.f*3.1415926535f;

// Verified Win64 ABIs from 0x145135ab2..0x145135ae5 and 0x143d6cab5..0x143d00ca0.
using SetSteerFn=void(*)(uintptr_t component,float steer,float arg3,float smoothing,uint32_t mode,const float* vel);
using CabinAnimFn=void(*)(uintptr_t vehicle,int32_t bone,uint32_t axis,float angle_rad,uint8_t p5,uint64_t p6,uint8_t p7);

bool ptr_ok(uintptr_t p) noexcept {return p>=0x10000ULL&&p<0x800000000000ULL;}

template<class T>
bool safe_read(uintptr_t addr,T& out) noexcept {
    if(!ptr_ok(addr)||sizeof(T)>0x800000000000ULL-addr)return false;
    __try {
        std::memcpy(&out,reinterpret_cast<const void*>(addr),sizeof(T));
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){
        return false;
    }
}

float load_f32(const std::atomic<uint32_t>& a) noexcept {
    float v{};
    const uint32_t bits=a.load(std::memory_order_relaxed);
    std::memcpy(&v,&bits,sizeof(v));
    return v;
}
void store_f32(std::atomic<uint32_t>& a,float v) noexcept {
    uint32_t bits{};
    std::memcpy(&bits,&v,sizeof(bits));
    a.store(bits,std::memory_order_relaxed);
}

// Shared atomic state for physics/animation threads.
std::atomic<SetSteerFn> stock_steer{};
std::atomic<CabinAnimFn> stock_cabin_driver{};
std::atomic<CabinAnimFn> stock_cabin_bone{};

std::atomic<uintptr_t> target_component{};
std::atomic<uintptr_t> target_vehicle{};
std::atomic<uint32_t> steer_target_bits{};
std::atomic<uint32_t> angle_rad_bits{};
std::atomic<uint64_t> target_at_ms{};
std::atomic<uint64_t> direct_count{};
std::atomic<uint64_t> anim_count{};

// Script-thread hook state.
motorsport::hooks::CodePages steer_pages;
motorsport::hooks::Hook steer_hook{};
bool steer_prepared{},steer_yielded{};

std::array<uintptr_t,3> anim_sites{},anim_targets{},anim_relays{};
std::array<bool,3> anim_patched{},anim_yielded{};
void* anim_relay_page{};
bool anim_prepared{};
uintptr_t installed_image{};
bool fatal{};
const char* hook_reason="not-installed";

void set_steer_wrapper(uintptr_t component,float steer,float arg3,float smoothing,uint32_t mode,const float* vel) noexcept {
    const auto original=stock_steer.load(std::memory_order_acquire);
    const uintptr_t want_comp=target_component.load(std::memory_order_acquire);
    if(want_comp&&component==want_comp&&(mode==1||mode==2)){
        const uint64_t at=target_at_ms.load(std::memory_order_acquire);
        const uint64_t now=GetTickCount64();
        if(at&&now>=at&&now-at<fresh_ms){
            const float target=load_f32(steer_target_bits);
            if(std::isfinite(target)){
                steer=std::clamp(target,-1.f,1.f);
                smoothing=0.f;
                direct_count.fetch_add(1,std::memory_order_relaxed);
            }
        }
    }
    original(component,steer,arg3,smoothing,mode,vel);
}

float compute_cabin_angle(uintptr_t vehicle,float current,float sign,bool scaled) noexcept {
    const uintptr_t want_veh=target_vehicle.load(std::memory_order_acquire);
    if(!want_veh||vehicle!=want_veh)return current;
    const uint64_t at=target_at_ms.load(std::memory_order_acquire);
    const uint64_t now=GetTickCount64();
    if(!at||now<at||now-at>=fresh_ms)return current;
    const float angle=load_f32(angle_rad_bits);
    if(!std::isfinite(angle))return current;
    float scale_sign=1.f;
    if(scaled){
        uintptr_t model{};
        float scale{};
        if(!safe_read(vehicle+veh_model_off,model)||!safe_read(model+model_wheel_scale_off,scale)||
           !std::isfinite(scale)||scale==0.f||std::abs(scale)>20.f)
            return current;
        scale_sign=scale<0.f?-1.f:1.f;
    }
    anim_count.fetch_add(1,std::memory_order_relaxed);
    return std::clamp(-angle*(sign<0.f?-1.f:1.f)*scale_sign,-max_anim_rad,max_anim_rad);
}

void cabin_driver_wrapper(uintptr_t vehicle,int32_t bone,uint32_t axis,float angle_rad,uint8_t p5,uint64_t p6,uint8_t p7) noexcept {
    const auto original=stock_cabin_driver.load(std::memory_order_acquire);
    original(vehicle,bone,axis,compute_cabin_angle(vehicle,angle_rad,-1.f,true),p5,p6,p7);
}
void cabin_vehicle_wrapper(uintptr_t vehicle,int32_t bone,uint32_t axis,float angle_rad,uint8_t p5,uint64_t p6,uint8_t p7) noexcept {
    const auto original=stock_cabin_bone.load(std::memory_order_acquire);
    original(vehicle,bone,axis,compute_cabin_angle(vehicle,angle_rad,1.f,true),p5,p6,p7);
}
void cabin_mailbox_wrapper(uintptr_t vehicle,int32_t bone,uint32_t axis,float angle_rad,uint8_t p5,uint64_t p6,uint8_t p7) noexcept {
    const auto original=stock_cabin_bone.load(std::memory_order_acquire);
    original(vehicle,bone,axis,compute_cabin_angle(vehicle,angle_rad,-1.f,false),p5,p6,p7);
}

bool prepare_steer(uintptr_t image) noexcept {
    constexpr uint8_t expected[8]{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54};
    uint8_t lead{};
    if(safe_read(image+steer_set_rva,lead)&&lead==0xE9){
        // Another mod (e.g. Villain-FPV) already hooked SetSteerAngles; yield cleanly.
        steer_yielded=true;
        if(std::strcmp(hook_reason,"installed")!=0)hook_reason="yielded-to-other-mod";
        return false;
    }
    if(!steer_pages.create(image+steer_set_rva,1)){hook_reason="steer-relay-alloc-failed";return false;}
    if(!motorsport::hooks::prepare(steer_hook,image+steer_set_rva,8,expected,
                                   reinterpret_cast<void*>(&set_steer_wrapper),
                                   steer_pages.relay(0),steer_pages.trampoline(0))){
        hook_reason="steer-signature-mismatch";return false;
    }
    HMODULE pinned{};
    if(!steer_pages.seal()||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&set_steer_wrapper),&pinned)){
        hook_reason="steer-seal-failed";return false;
    }
    stock_steer.store(reinterpret_cast<SetSteerFn>(steer_pages.trampoline(0)),std::memory_order_release);
    steer_prepared=true;
    return true;
}

bool anim_signatures(uintptr_t image) noexcept {
    constexpr unsigned char drv_before[]={0x88,0x44,0x24,0x30,0x88,0x44,0x24,0x20,0xe8};
    constexpr unsigned char drv_after[]={0xe9,0x18,0x01,0x00,0x00};
    constexpr unsigned char veh_before[]={0xc6,0x44,0x24,0x20,0x01,0xe8};
    constexpr unsigned char veh_after[]={0x48,0x8b,0x47,0x20,0x48,0x8b,0x80,0xf8,0x00,0x00,0x00};
    constexpr unsigned char box_before[]={0xc6,0x44,0x24,0x20,0x01,0xe8};
    constexpr unsigned char box_after[]={0xc7,0x86,0x6c,0x04,0x00,0x00,0xff,0xff,0x7f,0x7f};
    const auto at=[image](uintptr_t rva,const auto& bytes){return bytes_match(image+rva,bytes,sizeof(bytes));};
    return at(cabin_driver_site_rva-8,drv_before)&&at(cabin_driver_site_rva+5,drv_after)&&
           at(cabin_vehicle_site_rva-5,veh_before)&&at(cabin_vehicle_site_rva+5,veh_after)&&
           at(cabin_mailbox_site_rva-5,box_before)&&at(cabin_mailbox_site_rva+5,box_after);
}

bool prepare_anim(uintptr_t image) noexcept {
    if(!anim_signatures(image)){hook_reason="anim-signature-mismatch";return false;}
    void* page=near_relay(image+cabin_driver_site_rva);
    if(!page){hook_reason="anim-no-rel32-relay";return false;}
    auto* code=static_cast<uint8_t*>(page);
    const std::array<uintptr_t,3> wrappers{
        reinterpret_cast<uintptr_t>(&cabin_driver_wrapper),
        reinterpret_cast<uintptr_t>(&cabin_vehicle_wrapper),
        reinterpret_cast<uintptr_t>(&cabin_mailbox_wrapper)
    };
    for(size_t i=0;i<3;++i){
        motorsport::hooks::write_far_jump(code+i*16,wrappers[i]);
        anim_relays[i]=reinterpret_cast<uintptr_t>(code+i*16);
    }
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,64)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&cabin_driver_wrapper),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="anim-relay-setup-failed";return false;
    }
    anim_relay_page=page;
    anim_sites={image+cabin_driver_site_rva,image+cabin_vehicle_site_rva,image+cabin_mailbox_site_rva};
    anim_targets={image+cabin_driver_target_rva,image+cabin_bone_target_rva,image+cabin_bone_target_rva};
    stock_cabin_driver.store(reinterpret_cast<CabinAnimFn>(anim_targets[0]),std::memory_order_release);
    stock_cabin_bone.store(reinterpret_cast<CabinAnimFn>(anim_targets[1]),std::memory_order_release);
    anim_prepared=true;
    return true;
}

void disarm_all() noexcept {
    target_component.store(0,std::memory_order_release);
    target_vehicle.store(0,std::memory_order_release);
    target_at_ms.store(0,std::memory_order_release);
    bool any=false;
    if(steer_hook.on){
        any=true;
        if(!motorsport::hooks::disarm(steer_hook))fatal=true;
    }
    for(size_t i=0;i<3;++i){
        if(!anim_patched[i])continue;
        any=true;bool unclean=false;
        if(retarget_call(anim_sites[i],anim_relays[i],anim_targets[i],unclean))anim_patched[i]=false;
        else fatal=true;
        if(unclean)fatal=true;
    }
    const bool still_on=steer_hook.on||anim_patched[0]||anim_patched[1]||anim_patched[2];
    if(fatal&&still_on)hook_reason="unpatch-conflict-pass-through";
    else if(any&&!fatal)hook_reason="unpatched";
}

} // namespace

void WheelSteering::tick(uintptr_t image,uintptr_t vehicle_entity,uintptr_t wheel_component,
                         bool want_direct,bool want_anim) noexcept {
    try {
        if(!ptr_ok(image)||(!want_direct&&!want_anim)||fatal){
            if(fatal||(!want_direct&&!want_anim))disarm_all();
            else{
                target_component.store(0,std::memory_order_release);
                target_vehicle.store(0,std::memory_order_release);
            }
            return;
        }
        if(installed_image&&installed_image!=image){
            hook_reason="image-moved";fatal=true;disarm_all();return;
        }
        installed_image=image;

        if(want_direct&&ptr_ok(wheel_component)){
            if(!steer_prepared&&!steer_yielded&&!prepare_steer(image)&&!steer_yielded){fatal=true;disarm_all();return;}
            if(steer_prepared&&!steer_hook.on&&!motorsport::hooks::arm(steer_hook)){
                hook_reason="steer-arm-failed";fatal=true;disarm_all();return;
            }
            target_component.store(steer_hook.on?wheel_component:0,std::memory_order_release);
        }else{
            target_component.store(0,std::memory_order_release);
            if(!want_direct&&steer_hook.on){
                if(!motorsport::hooks::disarm(steer_hook)){fatal=true;hook_reason="steer-disarm-failed";return;}
            }
        }

        if(want_anim&&ptr_ok(vehicle_entity)){
            if(!anim_prepared&&!prepare_anim(image)){fatal=true;disarm_all();return;}
            for(size_t i=0;i<3;++i){
                if(anim_patched[i]||anim_yielded[i])continue;
                // If another mod (e.g. Villain-FPV) already retargeted this callsite, yield cleanly.
                uint8_t op{};int32_t rel{};
                if(safe_read(anim_sites[i],op)&&op==0xE8&&safe_read(anim_sites[i]+1,rel)&&
                   anim_sites[i]+5+int64_t(rel)!=anim_targets[i]){
                    anim_yielded[i]=true;
                    continue;
                }
                bool unclean=false;
                anim_patched[i]=retarget_call(anim_sites[i],anim_targets[i],anim_relays[i],unclean);
                if(!anim_patched[i]||unclean){
                    hook_reason="anim-callsite-race";fatal=true;disarm_all();return;
                }
            }
            target_vehicle.store((anim_patched[0]||anim_patched[1]||anim_patched[2])?vehicle_entity:0,std::memory_order_release);
        }else{
            target_vehicle.store(0,std::memory_order_release);
            if(!want_anim){
                for(size_t i=0;i<3;++i){
                    if(!anim_patched[i])continue;
                    bool unclean=false;
                    if(retarget_call(anim_sites[i],anim_relays[i],anim_targets[i],unclean))anim_patched[i]=false;
                    else fatal=true;
                    if(unclean)fatal=true;
                }
            }
        }
        if(!fatal&&(steer_hook.on||anim_patched[0]||anim_patched[1]||anim_patched[2]))
            hook_reason="installed";
        else if(!fatal&&(steer_yielded||anim_yielded[0]||anim_yielded[1]||anim_yielded[2]))
            hook_reason="yielded-to-other-mod";
    }catch(...){
        disarm_all();
    }
}

void WheelSteering::publish(bool driving,float game_steer,float physical_angle_deg) noexcept {
    if(!driving||!std::isfinite(game_steer)||!std::isfinite(physical_angle_deg)){
        target_at_ms.store(0,std::memory_order_release);
        return;
    }
    store_f32(steer_target_bits,std::clamp(game_steer,-1.f,1.f));
    store_f32(angle_rad_bits,physical_angle_deg*0.0174532925f);
    const uint64_t now=GetTickCount64();
    target_at_ms.store(now?now:1,std::memory_order_release);
}

void WheelSteering::idle() noexcept {
    disarm_all();
}

SteeringStatus WheelSteering::status() const noexcept {
    SteeringStatus s{};
    s.direct_installed=steer_hook.on;
    s.anim_installed=int(anim_patched[0])+int(anim_patched[1])+int(anim_patched[2]);
    s.fault=fatal;
    s.reason=hook_reason;
    s.direct_overrides=direct_count.load(std::memory_order_relaxed);
    s.anim_overrides=anim_count.load(std::memory_order_relaxed);
    return s;
}

}

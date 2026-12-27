#include "effect_filter.hpp"
#include "call_patch.hpp"
#include "top_speed_backend.hpp"
#include <atomic>

namespace motorsport {
namespace {
// The title's build of a car's figures, and its two callers.
constexpr uintptr_t build_rva=0x0a981d0;
constexpr size_t sites_count=2;
constexpr std::array<uintptr_t,sites_count> site_rva{0x0a981ae,0x1e3a3d7};
struct EffectList { const uint32_t* keys; uint32_t count; };
using Build=void(*)(uintptr_t figures,uint32_t set,uint32_t trim,const EffectList* list);
constexpr uint64_t lease_ms=3000;

// Shared with the game's threads. A module owning a reachable stub is pinned
// until the process ends, so these outlive a hot reload.
std::atomic<Build> stock{};
std::atomic<uintptr_t> wanted_component{},wanted_image{};
std::atomic<uint32_t> wanted_pairs{};
std::atomic<uint64_t> wanted_until{},builds{};
// Script thread only.
std::array<uintptr_t,sites_count> sites{},relays{},targets{};
std::array<bool,sites_count> patched{};
void* relay_page{};
bool fatal{};
const char* hook_reason="not-installed";

bool copy(uintptr_t at,void* out,size_t size) noexcept {return TopSpeedBackend::copy(at,out,size);}

void build_call(uintptr_t figures,uint32_t set,uint32_t trim,const EffectList* list) {
    const auto original=stock.load(std::memory_order_acquire);
    const uintptr_t component=wanted_component.load(std::memory_order_acquire);
    if(component&&list&&GetTickCount64()<=wanted_until.load(std::memory_order_relaxed)){
        EffectList given{};uintptr_t own{};
        // The watched car's build passes that car's own list.
        if(copy(reinterpret_cast<uintptr_t>(list),&given,sizeof(given))&&copy(component+0x360,&own,sizeof(own))&&
           own&&own==reinterpret_cast<uintptr_t>(given.keys)&&given.count<=max_listed){
            std::array<uint32_t,max_listed> kept{};uint32_t count=0;bool read=false;
            try {
                count=kept_effects(copy,wanted_image.load(std::memory_order_relaxed),component,
                                   wanted_pairs.load(std::memory_order_relaxed),given.keys,given.count,kept);
                read=true;
            }catch(...){}
            if(read){
                const EffectList mine{kept.data(),count};
                original(figures,set,trim,&mine);
                builds.fetch_add(1,std::memory_order_release);
                return;
            }
        }
    }
    original(figures,set,trim,list);
}

bool installed() noexcept {return patched[0]||patched[1];}
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char build[]={0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xec,0x28,0x4c,0x89,0xce,0x44,0x89,0xc7};
    // What loads the last arguments before each call.
    constexpr unsigned char first[]={0x44,0x8b,0x80,0xa8,0x03,0x00,0x00};
    constexpr unsigned char second[]={0x4c,0x89,0xf1,0x44,0x0f,0x44,0xc2};
    return bytes_match(image+build_rva,build,sizeof(build))&&bytes_match(image+site_rva[0]-sizeof(first),first,sizeof(first))&&
        bytes_match(image+site_rva[1]-sizeof(second),second,sizeof(second));
}
// The relay page: a jmp qword ptr [rip+0] and its address, for each site.
bool prepare(uintptr_t image) noexcept {
    if(!signatures(image)){hook_reason="callsite-signature-mismatch";return false;}
    void* page=near_relay(image+site_rva[0]);
    if(!page){hook_reason="no-rel32-relay";return false;}
    const uint64_t hook=reinterpret_cast<uint64_t>(&build_call);
    auto* code=static_cast<uint8_t*>(page);
    for(size_t i=0;i<sites_count;++i){
        const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
        std::memcpy(code+i*16,jump.data(),jump.size());
        std::memcpy(code+i*16+jump.size(),&hook,8);
    }
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,sites_count*16)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&build_call),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="relay-setup-failed";return false;}
    relay_page=page;
    for(size_t i=0;i<sites_count;++i){
        sites[i]=image+site_rva[i];relays[i]=reinterpret_cast<uintptr_t>(code+i*16);targets[i]=image+build_rva;
    }
    stock.store(reinterpret_cast<Build>(image+build_rva),std::memory_order_release);
    return true;
}
void uninstall() noexcept {
    wanted_component.store(0,std::memory_order_release);wanted_until.store(0,std::memory_order_relaxed);
    bool any=false;
    for(size_t i=0;i<sites_count;++i){
        if(!patched[i])continue;
        any=true;bool unclean=false;
        if(retarget_call(sites[i],relays[i],targets[i],unclean))patched[i]=false;
        else fatal=true;
        if(unclean)fatal=true;
    }
    if(fatal&&installed())hook_reason="unpatch-conflict-pass-through";
    else if(any&&!fatal)hook_reason="unpatched";
}
// Both calls or neither.
bool install(uintptr_t image) noexcept {
    if(fatal){uninstall();return false;}
    if(!relay_page){
        if(!prepare(image)){fatal=true;return false;}
    }else if(sites[0]!=image+site_rva[0]){hook_reason="image-moved";fatal=true;uninstall();return false;}
    for(size_t i=0;i<sites_count;++i){
        if(patched[i])continue;
        bool unclean=false;
        patched[i]=retarget_call(sites[i],targets[i],relays[i],unclean);
        if(!patched[i]||unclean){fatal=true;uninstall();hook_reason="callsite-race-or-protection";return false;}
    }
    hook_reason="installed";
    return true;
}
}

bool EffectFilter::watch(uintptr_t image,uintptr_t component,uint32_t pairs) noexcept {
    if(!image||!component||!install(image))return false;
    wanted_image.store(image,std::memory_order_relaxed);wanted_pairs.store(pairs,std::memory_order_relaxed);
    wanted_until.store(GetTickCount64()+lease_ms,std::memory_order_relaxed);
    wanted_component.store(component,std::memory_order_release);
    return true;
}
void EffectFilter::stop() noexcept {if(installed())uninstall();}
uint64_t EffectFilter::seen() noexcept {return builds.load(std::memory_order_acquire);}
const char* EffectFilter::reason() noexcept {return hook_reason;}
}

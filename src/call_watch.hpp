#pragma once
// One call of the title's, led through a function of ours that calls on. The
// module is pinned once the title can reach it, so what the title may still be
// running outlives a hot reload. Script thread only.
#include "call_patch.hpp"
#include <atomic>
#include <span>

namespace motorsport {
class CallWatch {
public:
    // `before`, up to 32 bytes, must be what precedes the call. `through` gets
    // the title's own function before the first call can arrive at `hook`.
    bool install(uintptr_t image,uintptr_t site,uintptr_t target,std::span<const uint8_t> before,
                 uintptr_t hook,std::atomic<uintptr_t>& through) noexcept {
        if(on_)return site_==image+site;
        if(fault_)return false;
        if(!relay_){
            const auto refuse=[this](const char* why){fault_=true;reason_=why;return false;};
            if(!bytes_match(image+site-before.size(),before.data(),before.size()))return refuse("callsite-signature-mismatch");
            void* page=near_relay(image+site);
            if(!page)return refuse("no-rel32-relay");
            const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
            std::memcpy(page,jump.data(),jump.size());std::memcpy(static_cast<uint8_t*>(page)+jump.size(),&hook,8);
            DWORD old{};HMODULE pinned{};
            if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,16)||
               !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(hook),&pinned)){
                VirtualFree(page,0,MEM_RELEASE);return refuse("relay-setup-failed");}
            site_=image+site;target_=image+target;relay_=reinterpret_cast<uintptr_t>(page);
            through.store(target_,std::memory_order_release);
        }
        bool unclean=false;
        on_=retarget_call(site_,target_,relay_,unclean);
        if(unclean){fault_=true;release();}
        reason_=on_?"installed":"callsite-race-or-protection";
        if(!on_)fault_=true;
        return on_;
    }
    void release() noexcept {
        if(!on_)return;
        bool unclean=false;
        if(retarget_call(site_,relay_,target_,unclean)){on_=false;reason_="unpatched";}
        else {fault_=true;reason_="unpatch-conflict-pass-through";}
        if(unclean)fault_=true;
    }
    [[nodiscard]] bool on() const noexcept {return on_;}
    [[nodiscard]] bool fault() const noexcept {return fault_;}
    [[nodiscard]] const char* reason() const noexcept {return reason_;}
private:
    uintptr_t site_{},target_{},relay_{};
    const char* reason_="not-installed";
    bool on_{},fault_{};
};
}

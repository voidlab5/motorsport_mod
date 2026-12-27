#pragma once
// Entry hooks for the title's script functions. Each begins with register saves
// only, so those bytes can be copied aside and run from anywhere. The patch is
// one atomic 8-byte write: a near jump over the saves.
#include "call_patch.hpp"
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace motorsport::hooks {
inline constexpr size_t relay_size=16,trampoline_size=32;

// jmp qword ptr [rip+0], then the address.
inline void write_far_jump(uint8_t* at,uintptr_t to) noexcept {
    const uint8_t jump[6]{0xff,0x25,0,0,0,0};
    std::memcpy(at,jump,6);std::memcpy(at+6,&to,8);
}
inline uint64_t word_at(uintptr_t at) noexcept {
    uint64_t word{};
    __try {std::memcpy(&word,reinterpret_cast<const void*>(at),8);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
    return word;
}

// Memory within reach of a near jump from `at`: a free region, searched first
// above and then below.
inline void* near_alloc(uintptr_t at,size_t size) noexcept {
    SYSTEM_INFO system{};GetSystemInfo(&system);
    const uintptr_t step=system.dwAllocationGranularity,reach=0x70000000ull;
    const auto try_at=[size](uintptr_t candidate){
        return VirtualAlloc(reinterpret_cast<void*>(candidate),size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    };
    for(uintptr_t offset=step;offset<reach;){
        MEMORY_BASIC_INFORMATION m{};
        const uintptr_t where=(at+offset)&~(step-1);
        if(!VirtualQuery(reinterpret_cast<void*>(where),&m,sizeof(m)))break;
        if(m.State==MEM_FREE&&m.RegionSize>=size)if(void* p=try_at(where))return p;
        const uintptr_t next=reinterpret_cast<uintptr_t>(m.BaseAddress)+m.RegionSize;
        offset=next>at+offset?((next-at+step-1)&~(step-1)):offset+step;
    }
    for(uintptr_t offset=step;offset<reach&&offset<at;offset+=step){
        const uintptr_t where=(at-offset)&~(step-1);
        MEMORY_BASIC_INFORMATION m{};
        if(!VirtualQuery(reinterpret_cast<void*>(where),&m,sizeof(m)))break;
        if(m.State==MEM_FREE&&m.RegionSize>=size)if(void* p=try_at(where))return p;
    }
    return nullptr;
}

// Memory for the jumps to the wrappers (near the title) and for the copied
// prologues. It is never freed: a thread may still be inside it.
class CodePages {
public:
    bool create(uintptr_t title,size_t hooks) noexcept {
        relay_bytes_=(hooks*relay_size+0xfff)&~size_t(0xfff);
        trampoline_bytes_=(hooks*trampoline_size+0xfff)&~size_t(0xfff);
        relays_=static_cast<uint8_t*>(near_alloc(title,relay_bytes_));
        trampolines_=static_cast<uint8_t*>(VirtualAlloc(nullptr,trampoline_bytes_,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        return relays_&&trampolines_;
    }
    uint8_t* relay(size_t index) const noexcept {return relays_+index*relay_size;}
    uint8_t* trampoline(size_t index) const noexcept {return trampolines_+index*trampoline_size;}
    // Once every jump and copy is written.
    bool seal() noexcept {
        DWORD old{};
        const bool ok=VirtualProtect(relays_,relay_bytes_,PAGE_EXECUTE_READ,&old)&&
            VirtualProtect(trampolines_,trampoline_bytes_,PAGE_EXECUTE_READ,&old);
        return ok&&FlushInstructionCache(GetCurrentProcess(),nullptr,0);
    }
private:
    uint8_t *relays_{},*trampolines_{};
    size_t relay_bytes_{},trampoline_bytes_{};
};

struct Hook {
    uintptr_t target{};
    uint64_t original{},patched{};
    bool on{};
};

// Where the jump someone else put over the saves leads, or 0. The loader hooks
// a few of these functions itself; its jump covers 5 bytes and leaves the rest,
// or pads the saves with nops.
inline uintptr_t other_jump(uintptr_t target,unsigned length,const uint8_t (&expected)[8]) noexcept {
    const uint64_t word=word_at(target);
    uint8_t live[8];std::memcpy(live,&word,8);
    if(live[0]!=0xe9)return 0;
    for(unsigned i=5;i<8;++i)if(live[i]!=expected[i]&&!(i<length&&live[i]==0x90))return 0;
    int32_t offset{};std::memcpy(&offset,live+1,4);
    const uintptr_t to=uintptr_t(int64_t(target+5)+offset);
    MEMORY_BASIC_INFORMATION m{};
    constexpr DWORD runs=PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY;
    if(!VirtualQuery(reinterpret_cast<const void*>(to),&m,sizeof(m))||m.State!=MEM_COMMIT||!(m.Protect&runs))return 0;
    return to;
}
// Writes the jump and the copy. Nothing of the title changes until arm(). On a
// function someone else already hooks, the copy is a jump on to their hook, so
// both see every call.
inline bool prepare(Hook& hook,uintptr_t target,unsigned length,const uint8_t (&expected)[8],void* wrapper,
                    uint8_t* relay,uint8_t* trampoline) noexcept {
    uint64_t want{};std::memcpy(&want,expected,8);
    if(length<5||length>8||(target&7))return false;
    const uint64_t live=word_at(target);
    const uintptr_t theirs=live==want?0:other_jump(target,length,expected);
    if(live!=want&&!theirs)return false;
    const int64_t distance=int64_t(reinterpret_cast<uintptr_t>(relay))-int64_t(target+5);
    if(distance<INT32_MIN||distance>INT32_MAX)return false;
    write_far_jump(relay,reinterpret_cast<uintptr_t>(wrapper));
    if(theirs)write_far_jump(trampoline,theirs);
    else{
        std::memcpy(trampoline,expected,length);
        write_far_jump(trampoline+length,target+length);
    }
    uint8_t bytes[8];std::memcpy(bytes,&live,8);
    const int32_t offset=int32_t(distance);
    bytes[0]=0xe9;std::memcpy(bytes+1,&offset,4);
    if(!theirs)for(unsigned i=5;i<length;++i)bytes[i]=0x90;
    hook.target=target;hook.original=live;std::memcpy(&hook.patched,bytes,8);hook.on=false;
    return true;
}
inline bool arm(Hook& hook) noexcept {
    bool unclean=false;
    hook.on=hook.target&&swap_code_word(hook.target,hook.original,hook.patched,unclean);
    return hook.on;
}
// False when someone else changed the bytes since; they are left alone then.
inline bool disarm(Hook& hook) noexcept {
    if(!hook.on)return true;
    bool unclean=false;
    if(!swap_code_word(hook.target,hook.patched,hook.original,unclean))return false;
    hook.on=false;
    return true;
}
}

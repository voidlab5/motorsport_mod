#pragma once
// Shared by every call-site hook: signature check, a page within reach of a
// rel32 call, and an atomic swap of one aligned 8-byte word of code.
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
namespace motorsport {
inline bool bytes_match(uintptr_t at,const void* bytes,size_t n) noexcept {
    __try {return n<=32&&std::memcmp(reinterpret_cast<const void*>(at),bytes,n)==0;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline void* near_relay(uintptr_t at) noexcept {
    SYSTEM_INFO si{};GetSystemInfo(&si);
    const uintptr_t gran=si.dwAllocationGranularity,reach=0x7fff0000ULL;
    const uintptr_t low=std::max(reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress),at>reach?at-reach:0);
    const uintptr_t high=std::min(reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress),at+reach);
    // Walk actual VM regions, not thousands of 64-KiB gaps, on initialization.
    for(uintptr_t cursor=at;cursor<high;){
        MEMORY_BASIC_INFORMATION m{};if(!VirtualQuery(reinterpret_cast<void*>(cursor),&m,sizeof(m)))break;
        const auto b=reinterpret_cast<uintptr_t>(m.BaseAddress),end=b+m.RegionSize;
        if(end<=cursor)break;
        if(m.State==MEM_FREE){const auto candidate=(std::max(b,cursor)+gran-1)&~(gran-1);
            if(candidate<high&&candidate<=end&&end-candidate>=4096)if(auto p=VirtualAlloc(reinterpret_cast<void*>(candidate),4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE))return p;}
        cursor=end;
    }
    for(uintptr_t cursor=at;cursor>low;){
        MEMORY_BASIC_INFORMATION m{};if(!VirtualQuery(reinterpret_cast<void*>(cursor-1),&m,sizeof(m)))break;
        const auto b=reinterpret_cast<uintptr_t>(m.BaseAddress);if(b>=cursor)break;
        if(m.State==MEM_FREE&&cursor>=4096){const auto candidate=(cursor-4096)&~(gran-1);
            if(candidate>=b&&candidate>=low)if(auto p=VirtualAlloc(reinterpret_cast<void*>(candidate),4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE))return p;}
        cursor=b;
    }return nullptr;
}
// `at` must be 8-byte aligned. False when nothing was changed. `unclean` is set
// when the bytes may have changed but flushing or re-protecting them failed.
inline bool swap_code_word(uintptr_t at,uint64_t expected,uint64_t replacement,bool& unclean) noexcept {
    DWORD protection{};auto* p=reinterpret_cast<void*>(at);
    if((at&7)||!VirtualProtect(p,8,PAGE_EXECUTE_READWRITE,&protection))return false;
    const bool swapped=uint64_t(InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(p),LONG64(replacement),LONG64(expected)))==expected;
    const BOOL flushed=FlushInstructionCache(GetCurrentProcess(),p,8);
    DWORD unused{};const BOOL restored=VirtualProtect(p,8,protection,&unused);
    if(!flushed||!restored)unclean=true;
    return swapped;
}
// Points the rel32 call at `site` from one target to another while other
// threads may be running it. An offset inside one aligned word is swapped at
// once. One that straddles two words is changed in three steps, with a jump to
// itself holding any thread that arrives meanwhile. False when nothing was
// changed; `unclean` as above, and also when the call is left holding.
inline bool retarget_call(uintptr_t site,uintptr_t from,uintptr_t to,bool& unclean) noexcept {
    const uintptr_t first=site&~uintptr_t(7);
    const unsigned at=unsigned(site&7);
    const bool one_word=((site+1)&7)<=4;
    std::array<uint8_t,16> old_bytes{};
    __try {std::memcpy(old_bytes.data(),reinterpret_cast<const void*>(one_word?(site+1)&~uintptr_t(7):first),one_word?8:16);}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    const unsigned offset_at=one_word?unsigned((site+1)&7):at+1;
    int32_t old_offset{};std::memcpy(&old_offset,old_bytes.data()+offset_at,4);
    const int64_t distance=int64_t(to)-int64_t(site+5);
    if(*reinterpret_cast<const uint8_t*>(site)!=0xe8||uintptr_t(int64_t(site+5)+old_offset)!=from||
       distance<INT32_MIN||distance>INT32_MAX)return false;
    const int32_t new_offset=int32_t(distance);
    auto new_bytes=old_bytes;std::memcpy(new_bytes.data()+offset_at,&new_offset,4);
    const auto word=[](const std::array<uint8_t,16>& bytes,unsigned index){uint64_t v{};std::memcpy(&v,bytes.data()+index*8,8);return v;};
    if(one_word)return swap_code_word((site+1)&~uintptr_t(7),word(old_bytes,0),word(new_bytes,0),unclean);
    if(at>6)return false;
    auto holding=old_bytes;holding[at]=0xeb;holding[at+1]=0xfe;
    if(!swap_code_word(first,word(old_bytes,0),word(holding,0),unclean))return false;
    FlushProcessWriteBuffers();
    if(!swap_code_word(first+8,word(old_bytes,1),word(new_bytes,1),unclean)){
        if(!swap_code_word(first,word(holding,0),word(old_bytes,0),unclean))unclean=true;
        return false;
    }
    FlushProcessWriteBuffers();
    if(!swap_code_word(first,word(holding,0),word(new_bytes,0),unclean)){unclean=true;return false;}
    FlushProcessWriteBuffers();
    return true;
}
}

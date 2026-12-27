#pragma once
#include <array>
#include <cstdint>
#include <cstring>
namespace motorsport {
// An x64 leaf relay: only RAX and flags are touched; RCX, XMM1..3,
// the caller's stack argument cells, return address and nonvolatiles stay
// intact. Non-target cars jump directly to stock (no C++ stack frame).
using GearboxStock=float(*)(uintptr_t,float,float,float,float,uint8_t,float,float,float,float,float,float,float,float);
inline std::array<uint8_t,43> gearbox_relay(uintptr_t target_address,uintptr_t selected,uintptr_t stock) noexcept {
    std::array<uint8_t,43> code{0x48,0xb8,0,0,0,0,0,0,0,0, // mov rax, address
        0x48,0x3b,0x08, // cmp rcx,[rax]
        0x75,0x0e, // jne stock
        0xff,0x25,0,0,0,0,0,0,0,0,0,0,0,0, // jmp [rip]
        0xff,0x25,0,0,0,0,0,0,0,0,0,0,0,0};
    std::memcpy(code.data()+2,&target_address,8);std::memcpy(code.data()+21,&selected,8);std::memcpy(code.data()+35,&stock,8);return code;
}
constexpr uint64_t gearbox_call_word(uint64_t original,int32_t displacement) noexcept {
    return (original&0xffffff00000000ffULL)|(uint64_t(uint32_t(displacement))<<8);
}
constexpr uint64_t gearbox_limit_word(int maximum,int minimum) noexcept {
    return uint64_t(uint32_t(maximum))|(uint64_t(uint32_t(minimum))<<32);
}
}

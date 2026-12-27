#include "manual_relay.hpp"
#include <windows.h>
#include <atomic>
#include <cstdlib>
#include <iostream>
using namespace motorsport;
namespace {
unsigned stock_calls{},chosen_calls{};
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
void validate(uintptr_t g,float a,float b,float c,float d,uint8_t e,float f,float h,float i,float j,float k,float l,float m,float n){
    check((g==123||g==456)&&a==1&&b==2&&c==3&&d==4&&e==7&&f==6&&h==7&&i==8&&j==9&&k==10&&l==11&&m==12&&n==13,"all 14 argument cells preserved");
}
float stock(uintptr_t g,float a,float b,float c,float d,uint8_t e,float f,float h,float i,float j,float k,float l,float m,float n){validate(g,a,b,c,d,e,f,h,i,j,k,l,m,n);++stock_calls;return 12.5f;}
float chosen(uintptr_t g,float a,float b,float c,float d,uint8_t e,float f,float h,float i,float j,float k,float l,float m,float n){validate(g,a,b,c,d,e,f,h,i,j,k,l,m,n);++chosen_calls;return 22.5f;}
}
int main(){
    std::atomic<uintptr_t> target{123};static_assert(sizeof(target)==8&&std::atomic<uintptr_t>::is_always_lock_free);
    const auto code=gearbox_relay(reinterpret_cast<uintptr_t>(&target),reinterpret_cast<uintptr_t>(&chosen),reinterpret_cast<uintptr_t>(&stock));
    auto* p=VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);check(p!=nullptr,"relay allocation");
    std::memcpy(p,code.data(),code.size());DWORD old{};check(VirtualProtect(p,4096,PAGE_EXECUTE_READ,&old)!=0,"RX relay");
    check(FlushInstructionCache(GetCurrentProcess(),p,code.size())!=0,"flush");
    const auto fn=reinterpret_cast<GearboxStock>(p);
    auto call=[&](uintptr_t g){return fn(g,1,2,3,4,7,6,7,8,9,10,11,12,13);};
    check(call(123)==22.5f&&call(456)==12.5f,"float return preserved");target=0;check(call(123)==12.5f,"stock return");target=456;check(call(456)==22.5f,"selected return");
    check(stock_calls==2&&chosen_calls==2,"selected direct branch and stock bypass");
    check(gearbox_call_word(0x768b4c00000d6be8ULL,-8)==0x768b4cfffffff8e8ULL,"preserved opcode and next instruction");
    check(gearbox_limit_word(3,0)==3&&gearbox_limit_word(2,2)==0x200000002ULL,"atomic pair encoding");
    VirtualFree(p,0,MEM_RELEASE);std::cout<<"Manual relay tests passed: executable x64 stock/selected branch, all 14 args and exact call/limit encoding.\n";
}

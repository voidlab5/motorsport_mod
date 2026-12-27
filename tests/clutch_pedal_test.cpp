#include "clutch_pedal.hpp"
#include "launch_clutch.hpp"
#include "engine_rev.hpp"
#include "manual_policy.hpp"
#include "manual_relay.hpp"
#include <windows.h>
#include <string_view>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
using namespace motorsport;
namespace {
unsigned stock_calls{},chosen_calls{};
void check(bool v,const char* s){if(!v){std::cerr<<s<<'\n';std::exit(1);}}
void validate(uintptr_t g,float a,float b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t h,uint64_t i){
    check((g==123||g==456)&&a==1.5f&&b==2.5f&&c==0x1111111111111111ULL&&d==0x2222222222222222ULL&&e==0x3333333333333333ULL&&
          f==0x4444444444444444ULL&&h==0x5555555555555555ULL&&i==0x6666666666666666ULL,"all nine argument cells preserved");
}
void stock(uintptr_t g,float a,float b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t h,uint64_t i){validate(g,a,b,c,d,e,f,h,i);++stock_calls;}
void chosen(uintptr_t g,float a,float b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,uint64_t h,uint64_t i){validate(g,a,b,c,d,e,f,h,i);++chosen_calls;}
}
int main(){
    check(pedal_engagement(1.f,0.f)==1.f,"released pedal is stock");
    check(pedal_engagement(1.f,pedal_floored)==0.f&&pedal_engagement(0.3f,2.f)==0.f,"floored pedal disengages");
    check(std::abs(pedal_engagement(1.f,pedal_half)-0.4f)<1e-6f,"half pedal leaves a bite");
    check(pedal_engagement(0.2f,pedal_half)==0.2f,"never raises stock engagement");
    check(pedal_engagement(5.f,1.f)==5.f&&pedal_engagement(-1.f,1.f)==-1.f,"unknown values left alone");
    check(pedal_engagement(0.5f,std::numeric_limits<float>::quiet_NaN())==0.5f,"nonfinite pedal ignored");

    // Letting go eases the clutch in: little grip early, all of it at the end.
    check(releasing_pedal(1.f,0)==1.f&&releasing_pedal(1.f,release_ms)==0.f&&releasing_pedal(0.f,10)==0.f,"release ends");
    check(std::abs(releasing_pedal(1.f,release_ms/2)-0.5f)<1e-5f&&std::abs(releasing_pedal(0.6f,release_ms/2)-0.3f)<1e-5f,"the pedal rises evenly");
    check(bite_engagement(bite_open)==0.f&&bite_engagement(1.f)==0.f&&bite_engagement(bite_full)==1.f&&bite_engagement(0.f)==1.f,"Reference bite points");
    check(std::abs(bite_engagement(0.5625f)-0.5f)<1e-5f,"linear between them");
    for(uint64_t ms=1;ms<=release_ms;++ms)check(releasing_pedal(1.f,ms)<=releasing_pedal(1.f,ms-1),"release never goes back down");
    PedalState state;
    check(state.value(100)==0.f,"starts released");
    state.set(1.f,1000);check(state.value(1000)==1.f&&state.value(1900)==1.f,"held while refreshed");
    check(state.value(1000+PedalState::lease_ms+1)==0.f,"lapses when the script thread stops");
    state.set(1.f,2000);state.set(0.f,2100);state.set(0.f,2400);
    check(std::abs(state.value(2500)-0.5f)<1e-5f,"released from when the key was let go");
    check(state.value(2100+release_ms)==0.f,"fully up");
    state.set(0.f,2500);state.set(1.f,2600);check(state.value(2600)==1.f,"pressed again mid-release");
    state.set(0.f,2700);state.drop();check(state.value(2700)==0.f,"dropped at once");
    // The reference's automatic clutch from a standstill: the torque, up to an eighth more
    // as the speeds differ by over 500 rpm, and a twentieth.
    check(std::abs(ref_slip_torque(100.f,0.f)-105.f)<1e-3f&&std::abs(ref_slip_torque(100.f,500.f)-105.f)<1e-3f,"no extra up to 500 rpm apart");
    check(std::abs(ref_slip_torque(100.f,1000.f)-111.25f)<1e-3f,"rising with the difference");
    check(std::abs(ref_slip_torque(100.f,1500.f)-117.5f)<1e-3f&&std::abs(ref_slip_torque(100.f,6000.f)-117.5f)<1e-3f,"an eighth at most");
    check(std::abs(launch_engagement(1.f,100.f,6000.f,470.f)-0.25f)<1e-5f,"the engagement that passes it");
    check(launch_engagement(0.1f,100.f,6000.f,470.f)==0.1f,"never above the title's own");
    check(launch_engagement(0.8f,0.f,600.f,470.f)==0.8f&&launch_engagement(0.8f,-5.f,600.f,470.f)==0.8f&&launch_engagement(0.8f,100.f,600.f,0.f)==0.8f,"no torque or no figure: the title's");
    bool launching=false;
    check(launch_step(launching,true,650.f,0.f,650.f),"starts at rest in first");
    check(launch_step(launching,true,3000.f,1500.f,650.f),"holds while slipping");
    check(!launch_step(launching,true,2000.f,1950.f,650.f),"over once they meet");
    check(!launch_step(launching,true,5000.f,2000.f,650.f),"not started again on the move");
    launching=true;check(!launch_step(launching,false,650.f,0.f,650.f)&&!launching,"nor in another gear");
    check(!launch_step(launching,true,650.f,-1.f,650.f),"nor without a wheel speed");
    PedalMemory memory;check(memory.keep(7,0.8f,0.25f)==0.25f&&memory.before(7,0.25f)==0.8f,"the ramp gets its own value back");

    check(parse_clutch_key("")==0xA4&&parse_clutch_key("nonsense")==0xA4&&parse_clutch_key(" lalt ")==0xA4,"left alt by default");
    check(parse_clutch_key("lshift\r")==0xA0&&parse_clutch_key("lctrl")==0xA2&&parse_clutch_key("ralt")==0xA5&&parse_clutch_key("x")=='X'&&parse_clutch_key("Z")=='Z'&&parse_clutch_key("5")=='5',"named keys");

    check(parse_manual_key("").code==0x71&&std::string_view(parse_manual_key("nonsense").name)=="F2"&&parse_manual_key("f13").code==0x71,"F2 by default");
    check(parse_manual_key("f12\r").code==0x7B&&parse_manual_key(" F4 ").code==0x73&&parse_manual_key("f1").code==0x70,"named function keys");
    // Larp acts on F5 to F11 itself; F11 takes W, A and D away.
    for(const char* larps:{"f5","f7","f10","F11"})check(parse_manual_key(larps).code==0x71,"a key Larp uses is refused");

    // The engine is freed by the game's own no-drive state, then given back.
    const float idle=68.f,limit=550.f;
    alignas(8) unsigned char box[0x60]{};auto& drive=*reinterpret_cast<int32_t*>(box+drive_state_offset);
    const auto at=reinterpret_cast<uintptr_t>(box);NeutralHold neutral;
    drive=1;check(neutral.hold(at)&&drive==drive_none&&neutral.holding(),"held in no drive");
    neutral.release();check(drive==1&&!neutral.holding(),"real state given back");
    drive=2;check(neutral.hold(at),"slipping state held");drive=4;neutral.release();check(drive==4,"a value the game wrote since is kept");
    drive=4;check(!neutral.hold(at)&&drive==4,"a shift in progress is left alone");
    drive=3;check(!neutral.hold(at)&&drive==3,"the game's own no drive is left alone");
    neutral.release();check(drive==3,"nothing to give back");
    check(!neutral.hold(0),"no gearbox, no write");
    check(plausible_engine(300.f,idle,limit)&&!plausible_engine(300.f,0.f,limit)&&!plausible_engine(300.f,limit,idle)&&
          !plausible_engine(std::numeric_limits<float>::infinity(),idle,limit),"implausible engine refused");
    EngineProof proof;check(!proof.check(68.07f,68.07f)&&!proof.check(68.07f,68.07f)&&!proof.check(90.f,68.07f)&&proof.matches==0,"a mismatch starts over");
    check(!proof.check(1.f,1.f)&&!proof.check(2.f,2.f)&&proof.check(3.f,3.f)&&proof.check(4.f,4.f),"proved after three matching steps");
    check(!proof.check(9.f,1.f)&&!proof.check(1.f,1.f),"a later mismatch starts over");

    // The ramp must read its own value back, never the pedal's.
    PedalMemory m;
    check(m.after(7,1.f,pedal_floored)==0.f&&m.before(7,0.f)==1.f,"ramp gets its own value back");
    check(m.before(7,0.f)==0.f,"handed back once");
    check(m.after(7,0.8f,pedal_half)<0.41f&&m.before(8,0.4f)==0.4f,"another gearbox is untouched");
    m.after(7,1.f,pedal_floored);check(m.before(7,0.3f)==0.3f,"a value the game wrote since is kept");
    check(m.after(7,0.5f,0.f)==0.5f&&m.before(7,0.5f)==0.5f,"released pedal keeps nothing");

    // The exact call site: E8 rel32 followed by three bytes of the next
    // instruction, to the stock ramp at 0x14519d530 from 0x14519c5b0.
    constexpr uint64_t word=0x28f8c500000f7be8ULL;
    constexpr unsigned char bytes[]={0xe8,0x7b,0x0f,0x00,0x00,0xc5,0xf8,0x28};
    uint64_t packed{};std::memcpy(&packed,bytes,8);check(packed==word,"original call word");
    int32_t displacement{};std::memcpy(&displacement,bytes+1,4);
    check(0x14519c5b0ULL+5+displacement==0x14519d530ULL,"original call target");
    check(gearbox_call_word(word,-8)==0x28f8c5fffffff8e8ULL,"next instruction preserved");

    std::atomic<uintptr_t> target{123};
    const auto code=gearbox_relay(reinterpret_cast<uintptr_t>(&target),reinterpret_cast<uintptr_t>(&chosen),reinterpret_cast<uintptr_t>(&stock));
    auto* p=VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);check(p!=nullptr,"relay allocation");
    std::memcpy(p,code.data(),code.size());DWORD old{};
    check(VirtualProtect(p,4096,PAGE_EXECUTE_READ,&old)!=0&&FlushInstructionCache(GetCurrentProcess(),p,code.size())!=0,"RX relay");
    const auto fn=reinterpret_cast<ClutchStock>(p);
    auto call=[&](uintptr_t g){fn(g,1.5f,2.5f,0x1111111111111111ULL,0x2222222222222222ULL,0x3333333333333333ULL,0x4444444444444444ULL,0x5555555555555555ULL,0x6666666666666666ULL);};
    call(123);call(456);check(chosen_calls==1&&stock_calls==1,"only the selected car is intercepted");
    target=0;call(123);check(stock_calls==2,"cleared target is stock");
    VirtualFree(p,0,MEM_RELEASE);

    std::cout<<"Clutch pedal tests passed: engagement limits, reference bite points, no-drive hold, rev cap, release ramp, key names, ramp hand-back, call word and nine-argument relay.\n";
}

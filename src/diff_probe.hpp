#pragma once
// Passive picture of one physics step's differential records, for the
// player's car. Layout: docs/DIFFERENTIAL_RESEARCH.md. Reads only.
#include <windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <ostream>

namespace motorsport {
constexpr int probe_wheels=16,probe_records=16;

struct ProbeWheel {
    int record{-1},wheel_id{},partner_side{},partner_twin{};
    uint32_t flags{};
    float radius{},inertia{},share_set{},share{},speed{};
};
struct ProbeRecord {
    int flag{},group{},side{};
    float inertia{},share{},speed{},drive{},extra{},reaction{};
    std::array<float,3> brake{};
};
struct ProbeSample {
    uint64_t id{},tick{},calls{},model{};
    uintptr_t vehicle{};
    // Which physics step it came from, and what identified the car.
    int path{},match{};
    float dt{},speed{};
    uint32_t handling_flags{};
    int byte75{},lock_front{},lock_rear{},lock_centre{},centre_active{},drive_select{},gear{},wheels{},records{};
    float centre_split{},total_torque{},torque_334{},torque_338{},engine_speed{},gear_ratio{};
    std::array<ProbeWheel,probe_wheels> wheel{};
    std::array<ProbeRecord,probe_records> record{};
};

// The player's car as the script thread sees it.
struct ProbeTarget { uintptr_t image{},component{},first_wheel{},gearbox{}; };
constexpr int probe_match_wheel=1,probe_match_component=2,probe_match_gearbox=4;

template<class T> T probe_at(uintptr_t address) noexcept {return *reinterpret_cast<const T*>(address);}

// Which ways of knowing the car agree that this step is the player's.
inline int probe_match(uintptr_t vehicle,uintptr_t state,const ProbeTarget& car) noexcept {
    if(!vehicle||!state||(!car.first_wheel&&!car.component&&!car.gearbox))return 0;
    __try {
        int bits=0;
        if(car.first_wheel&&probe_at<int>(vehicle+100)>0&&probe_at<uintptr_t>(vehicle+0x2e8)==car.first_wheel)bits|=probe_match_wheel;
        if(car.component&&probe_at<uintptr_t>(vehicle+0x10)==car.component)bits|=probe_match_component;
        if(car.gearbox&&probe_at<uintptr_t>(state+0x2a8)==car.gearbox)bits|=probe_match_gearbox;
        return bits;
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}

// Fills everything but id, tick, calls, model and speed. False when the
// picture is not plausible or cannot be read.
inline bool probe_read(uintptr_t vehicle,uintptr_t state,float dt,ProbeSample& s) noexcept {
    __try {
        const int wheels=probe_at<int>(vehicle+100),records=probe_at<int>(state+0x6c4);
        if(wheels<1||wheels>probe_wheels||records<0||records>probe_records)return false;
        s.vehicle=vehicle;s.dt=dt;s.wheels=wheels;s.records=records;
        const auto handling=probe_at<uintptr_t>(vehicle+0x38);
        s.handling_flags=probe_at<uint32_t>(handling+0x208);s.byte75=probe_at<uint8_t>(vehicle+0x75);
        s.lock_front=probe_at<uint8_t>(handling+0x80);s.lock_rear=probe_at<uint8_t>(handling+0x98);s.lock_centre=probe_at<uint8_t>(handling+0xb0);
        s.total_torque=probe_at<float>(state);s.torque_334=probe_at<float>(state+0x334);s.torque_338=probe_at<float>(state+0x338);
        s.drive_select=probe_at<int>(state+0x33c);s.centre_split=probe_at<float>(state+0x10e0);s.centre_active=probe_at<uint8_t>(state+0x110a);
        const auto engine=probe_at<uintptr_t>(state+0x2a0),gearbox=probe_at<uintptr_t>(state+0x2a8);
        s.engine_speed=engine?probe_at<float>(engine+0x34):0.f;
        s.gear_ratio=gearbox?probe_at<float>(gearbox+0x84):0.f;s.gear=gearbox?probe_at<int>(gearbox+0xc4):-1;
        for(int i=0;i<wheels;++i){
            auto& w=s.wheel[i];
            const auto wheel=probe_at<uintptr_t>(vehicle+0x2e8+uintptr_t(i)*8);
            const auto drive=probe_at<uintptr_t>(wheel+0x1188);
            w.record=probe_at<int>(state+0x1320+uintptr_t(i)*4);
            w.wheel_id=probe_at<int16_t>(wheel+0x11a0);
            w.partner_side=probe_at<int8_t>(wheel+0x11b2);w.partner_twin=probe_at<int8_t>(wheel+0x11b3);
            w.flags=probe_at<uint32_t>(wheel+0x1198);w.radius=probe_at<float>(wheel+0x1290);
            w.inertia=drive?probe_at<float>(drive):0.f;w.share_set=drive?probe_at<float>(drive+4):0.f;
            w.share=drive?probe_at<float>(drive+8):0.f;w.speed=drive?probe_at<float>(drive+0x14):0.f;
        }
        for(int i=0;i<records;++i){
            auto& r=s.record[i];
            const auto at=state+0x6d0+uintptr_t(i)*0x70;
            r.flag=probe_at<uint8_t>(at);r.inertia=probe_at<float>(at+4);r.share=probe_at<float>(at+8);
            r.speed=probe_at<float>(at+0x14);r.group=probe_at<int>(at+0x24);r.side=probe_at<int>(at+0x28);
            r.drive=probe_at<float>(at+0x2c);r.extra=probe_at<float>(at+0x30);r.reaction=probe_at<float>(at+0x34);
            for(int b=0;b<3;++b)r.brake[b]=probe_at<float>(at+0x38+uintptr_t(b)*4);
        }
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

// How often to keep a step: often while the car moves, seldom while it stands,
// at once for another car, and never more than a fixed amount per model.
class ProbeSampler {
public:
    static constexpr uint64_t moving_ms=100,parked_ms=2000;
    static constexpr unsigned per_model=600,total=3000;
    [[nodiscard]] bool due(uint64_t now,uintptr_t car,uint64_t model,float speed) noexcept {
        if(kept_>=total)return false;
        const bool another=car!=car_||model!=model_;
        const uint64_t wait=speed>0.5f||speed<-0.5f?moving_ms:parked_ms;
        if(!another&&last_&&now-last_<wait)return false;
        int slot=-1;
        for(int i=0;i<models_;++i)if(model_key_[i]==model){slot=i;break;}
        if(slot<0){if(models_==int(model_key_.size()))return false;slot=models_++;model_key_[slot]=model;model_count_[slot]=0;}
        if(model_count_[slot]>=per_model)return false;
        ++model_count_[slot];++kept_;car_=car;model_=model;last_=now;
        return true;
    }
    [[nodiscard]] bool complete() const noexcept {return kept_>=total;}
    [[nodiscard]] unsigned kept() const noexcept {return kept_;}
private:
    uint64_t last_{},model_{};uintptr_t car_{};unsigned kept_{};
    std::array<uint64_t,32> model_key_{};std::array<unsigned,32> model_count_{};int models_{};
};

inline const char* probe_header() noexcept {
    return "S,sample,path,match,tick_ms,dt,speed_mps,model,vehicle,calls,handling_flags,byte75,lock_front,lock_rear,lock_centre,drive_select,centre_split,centre_active,total_torque,torque_334,torque_338,engine_rad_s,gear_ratio,gear,wheels,records\n"
           "W,sample,wheel,record,wheel_id,partner_side,partner_twin,flags,radius,inertia,share_set,share,speed\n"
           "R,sample,record,flag,inertia,share,speed,group,side,drive,extra,reaction,brake0,brake1,brake2\n";
}
inline void probe_format(std::ostream& out,const ProbeSample& s) {
    out<<"S,"<<s.id<<','<<s.path<<','<<s.match<<','<<s.tick<<','<<s.dt<<','<<s.speed<<','<<std::hex<<s.model<<','<<s.vehicle<<std::dec<<','<<s.calls<<','
       <<std::hex<<s.handling_flags<<std::dec<<','<<s.byte75<<','<<s.lock_front<<','<<s.lock_rear<<','<<s.lock_centre<<','<<s.drive_select<<','
       <<s.centre_split<<','<<s.centre_active<<','<<s.total_torque<<','<<s.torque_334<<','<<s.torque_338<<','<<s.engine_speed<<','<<s.gear_ratio<<','
       <<s.gear<<','<<s.wheels<<','<<s.records<<'\n';
    for(int i=0;i<s.wheels;++i){const auto& w=s.wheel[i];
        out<<"W,"<<s.id<<','<<i<<','<<w.record<<','<<w.wheel_id<<','<<w.partner_side<<','<<w.partner_twin<<','<<std::hex<<w.flags<<std::dec<<','
           <<w.radius<<','<<w.inertia<<','<<w.share_set<<','<<w.share<<','<<w.speed<<'\n';}
    for(int i=0;i<s.records;++i){const auto& r=s.record[i];
        out<<"R,"<<s.id<<','<<i<<','<<r.flag<<','<<r.inertia<<','<<r.share<<','<<r.speed<<','<<r.group<<','<<r.side<<','<<r.drive<<','
           <<r.extra<<','<<r.reaction<<','<<r.brake[0]<<','<<r.brake[1]<<','<<r.brake[2]<<'\n';}
}

// Both physics steps call the per-wheel loop 0x145192470(ctx, ...) right after
// the first drivetrain pass has assigned torque. The probe wraps either call
// without knowing the loop's twelve arguments: the stub saves every volatile
// register, hands over ctx and the caller's stack pointer, restores them all
// and jumps to the loop, which returns straight to the caller.
using ProbeHook=void(*)(uintptr_t ctx,uintptr_t entry_stack,uint32_t site);
// The loop's last argument, the step length, as the callee finds it.
constexpr size_t probe_dt_at=0x60;
inline std::array<uint8_t,136> probe_relay(uintptr_t hook,uint32_t site,uintptr_t stock) noexcept {
    std::array<uint8_t,136> code{
        0x50,0x51,0x52,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,        // push rax,rcx,rdx,r8..r11
        0x48,0x81,0xec,0x80,0x00,0x00,0x00,                            // sub rsp,80h
        0x0f,0x11,0x44,0x24,0x20,0x0f,0x11,0x4c,0x24,0x30,             // movups [rsp+..],xmm0..5
        0x0f,0x11,0x54,0x24,0x40,0x0f,0x11,0x5c,0x24,0x50,
        0x0f,0x11,0x64,0x24,0x60,0x0f,0x11,0x6c,0x24,0x70,
        0x48,0x8d,0x94,0x24,0xb8,0x00,0x00,0x00,                       // lea rdx,[entry rsp]
        0x41,0xb8,0,0,0,0,                                             // mov r8d,site
        0x48,0xb8,0,0,0,0,0,0,0,0,                                     // mov rax,hook
        0xff,0xd0,                                                     // call rax
        0x0f,0x10,0x44,0x24,0x20,0x0f,0x10,0x4c,0x24,0x30,             // movups xmm0..5,[rsp+..]
        0x0f,0x10,0x54,0x24,0x40,0x0f,0x10,0x5c,0x24,0x50,
        0x0f,0x10,0x64,0x24,0x60,0x0f,0x10,0x6c,0x24,0x70,
        0x48,0x81,0xc4,0x80,0x00,0x00,0x00,                            // add rsp,80h
        0x41,0x5b,0x41,0x5a,0x41,0x59,0x41,0x58,0x5a,0x59,0x58,        // pop r11..r8,rdx,rcx,rax
        0xff,0x25,0,0,0,0,0,0,0,0,0,0,0,0};                            // jmp [rip] -> stock
    std::memcpy(code.data()+0x3a,&site,4);
    std::memcpy(code.data()+0x40,&hook,8);
    std::memcpy(code.data()+128,&stock,8);
    return code;
}
// A call is patched by swapping the aligned word that holds its offset. The
// offset must lie wholly inside one word.
constexpr bool call_patchable(uintptr_t site) noexcept {return ((site+1)&7)<=4;}
constexpr uintptr_t call_word_at(uintptr_t site) noexcept {return (site+1)&~uintptr_t(7);}
constexpr unsigned call_shift(uintptr_t site) noexcept {return unsigned((site+1)&7)*8;}
constexpr int32_t call_offset(uint64_t word,uintptr_t site) noexcept {return int32_t(uint32_t(word>>call_shift(site)));}
constexpr uint64_t call_word(uint64_t word,uintptr_t site,int32_t offset) noexcept {
    return (word&~(uint64_t(0xffffffffu)<<call_shift(site)))|(uint64_t(uint32_t(offset))<<call_shift(site));
}
}

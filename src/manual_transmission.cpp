#include "manual_transmission.hpp"
#include "manual_relay.hpp"
#include "call_patch.hpp"
#include "shift_timing.hpp"
#include "clutch_trace.hpp"
#include "clutch_pedal.hpp"
#include "engine_rev.hpp"
#include "launch_clutch.hpp"
#include <fstream>
#include <bit>
#include "diagnostic_io.hpp"
#include <windows.h>
#include <atomic>
#include <algorithm>
#include <cstring>
#include <limits>
#include <sstream>
#include <locale>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
constexpr uintptr_t site_rva=0x5198b80,original_rva=0x51998f0;
// Gearbox fields: the pointer to its ratio list and its final gear.
constexpr uintptr_t ratio_list=0x28,final_gear=0x78;
constexpr uint64_t original_word=0x768b4c00000d6be8ULL;
constexpr uintptr_t clutch_site_rva=0x519c5b0,clutch_original_rva=0x519d530;
constexpr uint64_t clutch_original_word=0x28f8c500000f7be8ULL;
// A held pedal is dropped after this long whatever the caller does.
constexpr uint64_t pedal_hold_ms=15000;
constexpr uint64_t lease_ms=1000,test_duration_ms=20000;
enum class ShiftEventKind {request,rejected,native_start,complete,aborted,timing_conflict,settled};
const char* event_name(ShiftEventKind k) noexcept {
    switch(k){case ShiftEventKind::request:return "request";case ShiftEventKind::rejected:return "rejected";
    case ShiftEventKind::native_start:return "native-start";case ShiftEventKind::complete:return "complete";
    case ShiftEventKind::aborted:return "aborted";case ShiftEventKind::timing_conflict:return "timing-conflict";
    case ShiftEventKind::settled:return "settled";}return "unknown";
}
// What the guard saw in the physics frame of a request.
struct RequestEvidence {
    float engine_rpm{},shaft_rpm{-1.f},idle_rpm{},speed{},from_ratio{},to_ratio{};
    bool shaft_valid{},cut{},stationary{};float pedal{};
};
struct ShiftTrack {
    uint64_t requested{},started{};int from{-1},to{-1};float rate{1.f},duration{},sim_seconds{},predicted{},redline{};
    uint32_t matched{},adjusted{},cut_steps{};float min_gate{1.f};bool active{};
    RequestEvidence at{};float peak_rpm{},peak_shaft_rpm{-1.f};
};
struct ShiftEvent {
    uint64_t id{},tick{},elapsed_ms{},request_ms{};ShiftEventKind kind{};ManualResult reason{};
    int from{-1},to{-1},engaged{-1},wanted{-1},state{};
    float rate{1.f},duration{},sim_seconds{},prediction{},redline{},timer{},gate{-1.f},min_gate{1.f},clutch{},clutch_target{};
    uint32_t matched{},adjusted{},cut_steps{};
    RequestEvidence at{};float peak_rpm{},peak_shaft_rpm{-1.f};
};
constexpr size_t event_capacity=64;
constexpr uint64_t settle_ms=1500;
constexpr size_t clutch_capacity=64;
struct ClutchRow {
    uint64_t id{},tick{},lo{},hi{};
    ClutchObservation before{},after{};
    ClutchEvidence evidence{};
};
struct Physics {
    ManualTarget identity{};
    uint64_t lease{},test_deadline{},calls{},writes{},restores{},conflicts{},overhead_max{};
    unsigned warm{};
    uint64_t driver_stamp{};
    bool parked{},torque_cut{};
    int drive_state{};
    bool active{},test{},settled{};
    int target{-1},delta{},engaged{-1},wanted{-1},first{1},reverse{-1},min{-1},max{-1};
    float rpm{},redline{},prediction{};
    ManualResult reason{ManualResult::idle};
    ShiftSample shift_sample{};ShiftTrack shift{};std::array<ShiftEvent,event_capacity> events{};
    uint64_t event_id{},timing_matches{},timing_writes{},timing_conflicts{};
    unsigned timing_proof{};bool timer_writable{},sample_valid{};
    float requested_rate{1.f};
    // Reference shift timing: upshift waits end early; a pause follows each shift.
    bool ref_timing{},rpm_gate{};uint64_t lock_pending{},lock_until{},early_engages{};
    bool clutch_probe{};
    float driver_speed{};
    uint64_t clutch_last{},clutch_samples{},clutch_invalid{},clutch_moving{},clutch_coupled{};
    std::array<ClutchRow,clutch_capacity> clutch_rows{};
    bool road{};
    float step_down{};
    // The player's gear ratios, and how often they stood in for the car's own.
    GearSetup gears{};
    bool gears_on{};
    uint64_t gear_swaps{},gear_restores{};
    // The drive record (drive_record.hpp).
    uint64_t model{},drive_samples{},drive_last{};
    std::array<DriveRow,drive_capacity> drive_rows{};
    uint64_t launch_samples{};
    std::array<LaunchRow,launch_capacity> launch_rows{};
    // Engine speed as the reference game treats it (engine_rev.hpp).
    EngineProof engine_proof{};bool engine_proved{};float throttle{};
    uint64_t rev_caps{},two_step_caps{},neutral_steps{};
    // Peak engine and shaft speed for a while after a completed downshift.
    ShiftTrack settle{};uint64_t settle_until{};
    // The H-pattern lever's gear, and how many forward gears the car has.
    Lever lever{};
    int gear_count{};
    // Crisp auto-mode redline upshift assist (manual_policy.hpp).
    AutoUpshift auto_upshift{};
    uint64_t auto_upshifts{};
};
// A generation that owns a reachable relay is pinned until process exit. The
// unmodified stock path remains callable even for an already fetched CALL.
SRWLOCK lock=SRWLOCK_INIT;
std::atomic<uintptr_t> target_pointer{};
static_assert(sizeof(target_pointer)==8&&std::atomic<uintptr_t>::is_always_lock_free);
Physics physics{};
GearboxStock stock{};
uintptr_t callsite{};
void* relay{};
uint64_t patched_word{},qpc_frequency{};
bool installed{},timing_supported{},clutch_supported{};
std::atomic<bool> fatal{};
// Clutch pedal: written by the script thread, read in the physics step.
PedalState pedal{};
// The list the gearbox reads during a step with the player's ratios. It lives
// as long as the module, which is pinned once hooked.
std::array<float,16> swapped_ratios{};
std::atomic<uint64_t> pedal_steps{};
NeutralHold neutral{};
// A stalled engine gives no drive.
std::atomic<bool> engine_dead{};
// For the stall rule, from the last physics step: what the wheels would turn
// the engine at, its idle and the throttle. Atomic, so reading them never
// makes a physics step pass by.
std::atomic<float> seen_wheel_rpm{-1.f},seen_idle_rpm{},seen_throttle{};
// Road speed for the drive record, read every script frame; negative when unknown.
std::atomic<float> speed_now{-1.f};
// Marker enable-input-trace: record every step of a manual session, not only
// those with the clutch pedal in use.
std::atomic<bool> trace_all{};
ClutchStock clutch_stock{};
PedalMemory pedal_memory{};
uintptr_t clutch_callsite{};
void* clutch_relay{};
uint64_t clutch_patched_word{};
bool clutch_installed{};
// The wheel: its clutch pedal, lever and paddles, from the script thread. The
// lever's neutral counts as an open clutch, which leaves the engine free.
constexpr int no_lever=100;
PedalState wheel_clutch{};
std::atomic<int> wheel_lever{no_lever},wheel_paddle{};
std::atomic<bool> wheel_needs_clutch{},lever_neutral{},live_reverse{};
std::atomic<float> two_step_rpm_target{};
std::atomic<int> auto_upshift_pct{98};
std::atomic<bool> auto_writes_ok{false};
float real_pedal(uint64_t now) noexcept {return std::max(pedal.value(now),wheel_clutch.value(now));}
float live_pedal(uint64_t now) noexcept {return lever_neutral.load()?1.f:real_pedal(now);}
// The pull-away on the automatic clutch (launch_clutch.hpp). The engine object
// is set only while that clutch is in charge; `launching` is the physics step's.
std::atomic<uintptr_t> launch_engine{},clutch_image{};
std::atomic<bool> launch_apply{};
std::atomic<uint64_t> launch_steps{};
bool launching{};
// Reference caps the revs at the limit in every state. Writes the engine speed only,
// and only to the object proved to be this car's. Returns the speed everything
// after this point should see.
float cap_revs(float passed,uint64_t now,float throttle) noexcept {
    const auto object=physics.identity.engine;
    physics.engine_proved=false;
    if(!object)return passed;
    __try {
        auto* stored=reinterpret_cast<float*>(object+engine_speed);
        const float idle=*reinterpret_cast<const float*>(object+engine_idle);
        const float limit=*reinterpret_cast<const float*>(object+engine_limit);
        physics.engine_proved=physics.engine_proof.check(*stored,passed)&&plausible_engine(passed,idle,limit);
        if(!physics.engine_proved)return passed;
        const float launch_rpm=two_step_rpm_target.load(std::memory_order_relaxed);
        const float spd=speed_now.load(std::memory_order_relaxed);
        const bool clutch_open=bite_engagement(live_pedal(now))<=0.05f;
        const bool launch_armed=launch_rpm>0.f&&clutch_open&&spd>=0.f&&spd<=0.8f&&std::abs(throttle)>0.2f;
        const float cap=effective_rev_cap(idle,limit,launch_rpm,launch_armed);
        if(passed<=cap)return passed;
        *stored=cap;
        if(launch_armed&&cap<rev_cap(limit))++physics.two_step_caps;
        else ++physics.rev_caps;
        return cap;
    }__except(EXCEPTION_EXECUTE_HANDLER){physics.engine_proved=false;physics.engine_proof={};return passed;}
}
// Every pull-away is recorded; the engagement is lowered only with the opt-in.
void launch_clutch_step(uintptr_t g,uintptr_t engine,float computed,float* engagement) noexcept {
    const auto i=[g](uintptr_t off){return *reinterpret_cast<const int*>(g+off);};
    const auto f=[](uintptr_t at){return *reinterpret_cast<const float*>(at);};
    const int engaged=i(0xc4);
    const bool pulling=engaged==i(0xcc)&&(engaged==i(0xe8)||engaged==i(0xe4));
    const float rpm=f(engine+engine_speed)*9.5492965855f,idle=f(engine+engine_idle)*9.5492965855f,wheels=seen_wheel_rpm.load();
    if(!launch_step(launching,pulling,rpm,wheels,idle))return;
    auto config=*reinterpret_cast<const uintptr_t*>(g+8);
    if(!config)config=clutch_image.load()+0x92e3330;
    const float boost=f(g+0x7c);
    LaunchRow row{};row.engine_rpm=rpm;row.wheel_rpm=wheels;row.torque=f(engine+engine_torque);
    row.full=f(config+0x14)*f(g+0x68)*(boost>1.f?boost:1.f);row.stock=computed;row.written=computed;
    if(launch_apply.load()){
        row.written=launch_engagement(computed,row.torque,rpm-wheels,row.full);
        if(row.written!=computed){*engagement=pedal_memory.keep(g,computed,row.written);launch_steps.fetch_add(1,std::memory_order_relaxed);}
    }
    // Sitting still with the engine idling is not worth a row.
    if(row.torque<=0.f||!TryAcquireSRWLockExclusive(&lock))return;
    row.id=++physics.launch_samples;row.tick=GetTickCount64();physics.launch_rows[(row.id-1)%launch_capacity]=row;
    ReleaseSRWLockExclusive(&lock);
}
// Runs inside the drivetrain's clutch update. Stock first, then only the
// selected car's freshly computed engagement is lowered.
void clutch_dispatch(uintptr_t g,float a2,float a3,uint64_t a4,uint64_t a5,uint64_t a6,uint64_t a7,uint64_t a8,uint64_t a9) {
    const bool chosen=g==target_pointer.load(std::memory_order_acquire);
    auto* engagement=reinterpret_cast<float*>(g+0x58);
    if(chosen&&pedal_memory.owner){
        __try {*engagement=pedal_memory.before(g,*engagement);}
        __except(EXCEPTION_EXECUTE_HANDLER){pedal.drop();wheel_clutch.drop();pedal_memory.owner=0;}
    }
    clutch_stock(g,a2,a3,a4,a5,a6,a7,a8,a9);
    if(!chosen)return;
    const float held_pedal=live_pedal(GetTickCount64());
    const uintptr_t engine=held_pedal>0.f?0:launch_engine.load(std::memory_order_acquire);
    if(held_pedal<=0.f&&!engine){launching=false;return;}
    __try {
        if(engine)launch_clutch_step(g,engine,*engagement,engagement);
        else {
            launching=false;
            const float computed=*engagement,held=pedal_memory.after(g,computed,held_pedal);
            if(held!=computed){*engagement=held;pedal_steps.fetch_add(1,std::memory_order_relaxed);}
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){pedal.drop();wheel_clutch.drop();launch_engine.store(0);}
}
const char* hook_reason="not-installed";

bool read_frame(uintptr_t g,float engine,float top,float idle,uint64_t now,ManualFrame& f) noexcept {
    __try {
        const auto& t=physics.identity;const auto& id=t.identity;
        if(g!=t.gearbox||*reinterpret_cast<const uint32_t*>(id.entity+0x9c)!=id.entity_id||
           *reinterpret_cast<const uint32_t*>(t.image+0xabbdfe4)!=id.multiplier||
           *reinterpret_cast<const uintptr_t*>(t.image+0xabbdff0)!=id.table||
           *reinterpret_cast<const uintptr_t*>(t.image+0xabbe000)!=id.descriptor||
           *reinterpret_cast<const uint16_t*>(t.entry)!=t.index||
           *reinterpret_cast<const uintptr_t*>(id.descriptor+0x100)!=t.array||
           *reinterpret_cast<const uint64_t*>(id.descriptor+0x108)!=264||
           g!=t.array+uintptr_t(t.index)*264+0x10)return false;
        auto i32=[g](uintptr_t off){return *reinterpret_cast<const int*>(g+off);};
        f.count=i32(0xd4);f.maximum=i32(0xd8);f.minimum=i32(0xdc);f.engaged=i32(0xc4);f.wanted=i32(0xcc);
        f.first=i32(0xe8);f.reverse=i32(0xe4);f.drive_state=i32(0x50);
        f.gearless=*reinterpret_cast<const uint8_t*>(g+0xf5)!=0;
        f.torque_cut=(f.drive_state==1||f.drive_state==2)&&*reinterpret_cast<const uint8_t*>(g+0x6c)!=0;
        f.rpm=engine*9.5492965855f;f.redline=top*9.5492965855f;f.idle_rpm=idle*9.5492965855f;
        const float live_spd=speed_now.load(std::memory_order_relaxed);
        f.stationary=live_spd>=0.f?live_spd<=0.8f:(physics.parked&&now>=physics.driver_stamp&&now-physics.driver_stamp<=800);
        f.final_drive=*reinterpret_cast<const float*>(g+final_gear);
        const auto ratios=*reinterpret_cast<const float* const*>(g+ratio_list);
        if(!ratios||f.count<2||f.count>16)return false;
        for(int i=0;i<f.count;++i)f.ratios[i]=ratios[i];
        return valid_manual_frame(f);
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool read_shift_sample(uintptr_t g,ShiftSample& s) noexcept {
    __try {
        const auto i=[g](uintptr_t off){return *reinterpret_cast<const int*>(g+off);};
        const auto f=[g](uintptr_t off){return *reinterpret_cast<const float*>(g+off);};
        auto c=*reinterpret_cast<const uintptr_t*>(g+8);
        if(!c)c=physics.identity.image+0x92e3330;
        if(!c||c>std::numeric_limits<uintptr_t>::max()-0xb5)return false;
        s.config=c;s.engaged=i(0xc4);s.wanted=i(0xcc);s.first=i(0xe8);s.count=i(0xd4);s.state=i(0x50);
        s.elapsed=f(0x70);s.coupling=f(0x58);s.coupling_target=f(0x60);
        s.common=*reinterpret_cast<const float*>(c+0x80);s.up=*reinterpret_cast<const float*>(c+0x84);s.down=*reinterpret_cast<const float*>(c+0x88);
        s.rpm_gate=*reinterpret_cast<const uint8_t*>(c+0xb4)==1;s.cut=*reinterpret_cast<const uint8_t*>(g+0x6c)!=0;
        return shift_sample_valid(s);
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool read_clutch(uintptr_t g,const ManualFrame& f,const ShiftSample& s,float throttle,float shaft,float dt,ClutchObservation& o) noexcept {
    __try {
        const auto v=[g](uintptr_t off){return *reinterpret_cast<const float*>(g+off);};
        o.shaft_rad_s=shaft;o.throttle=throttle;o.dt=dt;o.speed=physics.driver_speed;o.rpm=f.rpm;o.redline=f.redline;
        o.engaged=f.engaged;o.wanted=f.wanted;o.first=f.first;o.state=s.state;o.gear_ratio=f.ratios[f.engaged];
        o.effective_ratio=v(0x84);o.ratio_scale=v(0x78);o.ramp=v(0x54);o.slip=v(0x5c);o.capacity=v(0x68);
        o.coupling=s.coupling;o.target=s.coupling_target;o.gate=native_torque_multiplier(s);o.cut=s.cut;
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool guarded_timer_cas(uintptr_t g,float expected,float next) noexcept {
    __try {return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(g+0x70),std::bit_cast<LONG>(next),std::bit_cast<LONG>(expected))==std::bit_cast<LONG>(expected);}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void record_event(ShiftEventKind kind,ManualResult reason,const ShiftTrack& t,const ShiftSample& f,uint64_t now) noexcept {
    const auto id=++physics.event_id;
    auto& e=physics.events[(id-1)%event_capacity];
    e={};e.id=id;e.tick=now;e.kind=kind;e.reason=reason;e.from=t.from;e.to=t.to;e.engaged=f.engaged;e.wanted=f.wanted;e.state=f.state;
    e.elapsed_ms=t.started&&now>=t.started?now-t.started:0;e.request_ms=t.requested&&now>=t.requested?now-t.requested:0;
    e.rate=t.rate;e.duration=t.duration;e.sim_seconds=t.sim_seconds;e.prediction=t.predicted;e.redline=t.redline;e.timer=f.elapsed;
    e.gate=native_torque_multiplier(f);e.min_gate=t.min_gate;e.clutch=f.coupling;e.clutch_target=f.coupling_target;
    e.matched=t.matched;e.adjusted=t.adjusted;e.cut_steps=t.cut_steps;
    e.at=t.at;e.peak_rpm=t.peak_rpm;e.peak_shaft_rpm=t.peak_shaft_rpm;
}
void flush_settle(uint64_t now) noexcept {
    if(!physics.settle_until)return;
    record_event(ShiftEventKind::settled,ManualResult::down,physics.settle,physics.shift_sample,now);
    physics.settle_until=0;physics.settle={};
}
void abort_shift(ManualResult reason) noexcept {
    if(physics.shift.active){record_event(ShiftEventKind::aborted,reason,physics.shift,physics.shift_sample,GetTickCount64());physics.shift={};}
}
// The engine's limit in rad/s, for the gearing graph; 0 when unreadable.
float read_redline(uintptr_t engine) noexcept {
    if(!engine)return 0.f;
    __try {
        const float limit=*reinterpret_cast<const float*>(engine+engine_limit);
        return std::isfinite(limit)&&limit>0.f&&limit<5000.f?limit:0.f;
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0.f;}
}
// The car's own gearing, for the settings page. Never read while swapped.
bool read_stock(uintptr_t g,GearStock& out) noexcept {
    __try {
        const auto ratios=*reinterpret_cast<const float* const*>(g+ratio_list);
        GearStock s{};
        s.count=*reinterpret_cast<const int*>(g+0xd4);s.first=*reinterpret_cast<const int*>(g+0xe8);
        s.final_drive=*reinterpret_cast<const float*>(g+final_gear);
        if(!ratios||ratios==swapped_ratios.data()||s.count<2||s.count>16)return false;
        for(int i=0;i<s.count;++i)s.ratios[i]=ratios[i];
        if(!valid_stock(s))return false;
        out=s;return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Driven-wheel angular speed (rad/s): the step's seventh argument is the ratio
// in use times it.
float wheel_speed(uintptr_t g,float shaft) noexcept {
    __try {
        const float ratio=*reinterpret_cast<const float*>(g+0x84);
        return std::isfinite(shaft)&&std::isfinite(ratio)&&std::abs(ratio)>=0.01f?std::abs(shaft/ratio):-1.f;
    }__except(EXCEPTION_EXECUTE_HANDLER){return -1.f;}
}
float read_speed(vise::Host host,vise::NativeHandle vehicle) noexcept {
    vise::NativeCall c;
    if(!vehicle.valid()||!c.push_handle(vehicle)||
       host.invoke_native(vise::natives::ENTITY::GET_ENTITY_SPEED,c)!=VISE_OK||!c.ctx.return_count)return -1.f;
    const float v=c.return_f32();
    return std::isfinite(v)&&v>=0.f&&v<300.f?v:-1.f;
}
void disarm(ManualResult reason) noexcept {
    neutral.release();abort_shift(reason);flush_settle(GetTickCount64());physics.lock_pending=0;physics.lock_until=0;physics.active=false;physics.test=false;physics.target=-1;physics.delta=0;physics.reason=reason;
    physics.lever={};physics.auto_upshift.reset();lever_neutral.store(false);live_reverse.store(false);
}
bool engine_switch_available(vise::Host host) noexcept {
    namespace N=vise::natives;
    auto matches=[host](const char* name,uint64_t expected){
        uint64_t hash{};return host.resolve_native_name(name,&hash)==VISE_OK&&hash==expected;
    };
    return host.has_natives()&&matches("VEHICLE::SET_VEHICLE_ENGINE_ON",N::VEHICLE::SET_VEHICLE_ENGINE_ON)&&
        matches("VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING",N::VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING);
}
// 1 running, 0 off, -1 when the game did not answer.
int engine_running(vise::Host host,vise::NativeHandle vehicle) noexcept {
    vise::NativeCall c;
    if(!vehicle.valid()||!c.push_handle(vehicle)||
       host.invoke_native(vise::natives::VEHICLE::GET_IS_VEHICLE_ENGINE_RUNNING,c)!=VISE_OK)return -1;
    return c.return_bool()?1:0;
}
uint64_t qpc() noexcept {LARGE_INTEGER t{};return QueryPerformanceCounter(&t)?uint64_t(t.QuadPart):0;}
// All 14 ABI arguments are forwarded. The relay takes the direct stock path
// for every other car. The selected car alone enters this guarded callback.
float dispatch(uintptr_t g,float throttle,float idle,float top,float engine,uint8_t flag,
              float a7,float a8,float a9,float a10,float a11,float a12,float a13,float a14) {
    // The gearbox logic sees the real drive state.
    neutral.release();
    if(g!=target_pointer.load(std::memory_order_acquire)||!TryAcquireSRWLockExclusive(&lock)){
        return stock(g,throttle,idle,top,engine,flag,a7,a8,a9,a10,a11,a12,a13,a14);
    }
    bool changed=false;uint64_t old_pair{},new_pair{},start=qpc(),before_stock{},after_stock{};
    float result{};ShiftSample pre{};bool timing_observed=false;ClutchObservation clutch_before{};
    bool trace_this_step=false;float trace_lower_ratio{};
    bool swapped=false;LONG64 own_ratios{};
    auto* list=reinterpret_cast<volatile LONG64*>(g+ratio_list);
    const auto ours=LONG64(reinterpret_cast<uintptr_t>(swapped_ratios.data()));
    auto* limits=reinterpret_cast<volatile LONG64*>(g+0xd8);
    float revs=engine;
    float stock_throttle=throttle;
    __try {
        ManualFrame f{};
        const auto now=GetTickCount64();
        if(g!=physics.identity.gearbox||g!=target_pointer.load(std::memory_order_relaxed)||now>physics.lease||(physics.test&&now>physics.test_deadline)){
            physics.warm=0;physics.gears_on=false;disarm(ManualResult::expired);target_pointer.store(0,std::memory_order_release);
        }else if(!read_frame(g,revs=physics.active?cap_revs(engine,now,throttle):engine,top,idle,now,f)){
            physics.warm=0;disarm(ManualResult::invalid);
        }else {
            ++physics.calls;if(physics.warm<5)++physics.warm;
            // The player's ratios stand in for the car's own for this step
            // only. Everything below, and the game, sees the same list.
            std::array<float,16> chosen{};
            const GearStock car{f.count,f.first,f.final_drive,f.ratios};
            if(physics.gears_on&&build_ratios(car,physics.gears,chosen)){
                own_ratios=*list;
                if(own_ratios!=ours){
                    swapped_ratios=chosen;
                    if(InterlockedCompareExchange64(list,ours,own_ratios)==own_ratios){
                        swapped=true;++physics.gear_swaps;f.ratios=chosen;
                    }
                }
            }
            // Revs, gear and ratios of one step, with this frame's road speed.
            const float road=speed_now.load(std::memory_order_relaxed);
            if(drive_row_due(now,physics.drive_last,road,throttle)){
                physics.drive_last=now;
                DriveRow r{};
                r.id=++physics.drive_samples;r.tick=now;r.model=physics.model;
                r.speed=road;r.engine_rpm=f.rpm;r.redline_rpm=f.redline;r.throttle=throttle;
                r.wheel_rad_s=clutch_supported?wheel_speed(g,a7):-1.f;r.wheel_radius=physics.identity.wheel_radius;
                r.gear=f.engaged>=f.first?f.engaged-f.first+1:0;r.shifting=f.engaged!=f.wanted;
                r.manual=physics.active;r.own=!swapped;r.setup=swapped?physics.gears:stock_setup(car);
                physics.drive_rows[(r.id-1)%drive_capacity]=r;
            }
            {
                const bool reversing=f.reverse>=0&&(f.engaged==f.reverse||f.wanted==f.reverse);
                physics.throttle=gas_pedal(throttle,reversing);
            }
            physics.engaged=f.engaged;physics.wanted=f.wanted;physics.first=f.first;physics.reverse=f.reverse;physics.gear_count=forward_gears(f);
            physics.min=f.minimum;physics.max=f.maximum;physics.rpm=f.rpm;physics.redline=f.redline;
            physics.settled=f.engaged==f.wanted&&f.drive_state<=2;
            physics.drive_state=f.drive_state;physics.torque_cut=f.torque_cut;
            seen_idle_rpm.store(f.idle_rpm);seen_throttle.store(physics.throttle);
            seen_wheel_rpm.store(clutch_supported&&std::isfinite(a7)?std::abs(a7)*9.5492965855f:-1.f);
            physics.step_down=f.engaged>f.first?f.ratios[f.engaged-1]/f.ratios[f.engaged]:0.f;
            if(physics.settle_until){
                physics.settle.peak_rpm=std::max(physics.settle.peak_rpm,f.rpm);
                const float shaft=std::abs(a7)*9.5492965855f;
                if(clutch_supported&&std::isfinite(shaft))physics.settle.peak_shaft_rpm=std::max(physics.settle.peak_shaft_rpm,shaft);
                if(now>=physics.settle_until)flush_settle(now);
            }
            if(timing_supported){timing_observed=read_shift_sample(g,pre);physics.sample_valid=timing_observed;if(timing_observed)physics.shift_sample=pre;}
            if(clutch_supported&&((physics.clutch_probe&&!physics.active)||physics.road||live_pedal(now)>0.f||((physics.active||physics.gears_on)&&trace_all.load()))&&now>=physics.clutch_last+100){
                physics.clutch_last=now;
                trace_this_step=timing_observed&&read_clutch(g,f,pre,throttle,a7,a13,clutch_before);
                if(f.engaged>f.first)trace_lower_ratio=f.ratios[f.engaged-1];
                if(!trace_this_step)++physics.clutch_invalid;
            }
            const int paddle=wheel_paddle.exchange(0);
            if(physics.active){
                physics.auto_upshift.reset();
                int delta=physics.delta;physics.delta=0;
                const int lever=wheel_lever.load(std::memory_order_relaxed);
                if(!delta&&lever==no_lever)delta=paddle;
                // The pause starts once the clutch is back in (or half a second on).
                if(physics.lock_pending&&((timing_observed&&pre.coupling>=0.999f)||now-physics.lock_pending>=500)){
                    physics.lock_until=now+ref_lockout_ms;physics.lock_pending=0;
                }
                f.locked=physics.ref_timing&&(physics.lock_pending||now<physics.lock_until);
                if(timing_observed)physics.rpm_gate=pre.rpm_gate;
                // Wheel-side speed for the shift record, from the verified
                // same-call sample. It never decides anything.
                if(delta<0&&clutch_supported){
                    ClutchObservation o{};
                    if(timing_observed&&read_clutch(g,f,pre,throttle,a7,a13,o)){
                        const auto e=clutch_evidence(o,0.f);
                        f.shaft_valid=e.valid&&e.ratio_matches&&f.engaged==f.wanted&&f.engaged>=f.first&&
                            o.shaft_rad_s>=0.f&&e.shaft_rpm<=50000.f;
                        f.shaft_rpm=e.shaft_rpm;
                    }
                }
                ManualDecision d;
                if(lever!=no_lever){
                    const bool open=!wheel_needs_clutch.load()||bite_engagement(real_pedal(now))<=0.15f;
                    const int gear=lever_gear(physics.lever,f,lever,open);
                    lever_neutral.store(gear<0);
                    d=manual_select(f,physics.target,gear);
                    delta=d.constrain&&physics.target!=-1&&d.target!=physics.target?(d.target>physics.target?1:-1):0;
                }else {
                    physics.lever={};lever_neutral.store(false);
                    d=manual_decide(f,physics.target,delta);
                }
                if(!d.constrain)disarm(d.result);
                else {
                    physics.target=d.target;
                    stock_throttle=manual_stock_throttle(throttle,f,d);
                    live_reverse.store(f.reverse>=0&&(d.target==f.reverse||f.engaged==f.reverse));
                    if(timing_observed){
                        if(physics.shift.active&&d.target!=physics.shift.to)abort_shift(d.result);
                        if(delta){
                            flush_settle(now);
                            ShiftTrack event{};event.from=f.engaged;event.to=lever!=no_lever?d.target:f.engaged+delta;event.requested=now;event.predicted=d.predicted_rpm;event.redline=f.redline;
                            event.at.engine_rpm=f.rpm;event.at.idle_rpm=f.idle_rpm;event.at.speed=physics.driver_speed;
                            event.at.cut=pre.cut;event.at.stationary=f.stationary;
                            event.at.pedal=live_pedal(now);
                            event.at.shaft_valid=f.shaft_valid;
                            event.at.shaft_rpm=event.at.shaft_valid?f.shaft_rpm:-1.f;
                            event.at.from_ratio=f.ratios[f.engaged];
                            if(event.to>=0&&event.to<f.count)event.at.to_ratio=f.ratios[event.to];
                            if(d.result==ManualResult::up||d.result==ManualResult::down){
                                abort_shift(ManualResult::shifting);event.to=d.target;event.active=true;
                                if(physics.timer_writable&&!physics.timing_conflicts&&physics.timing_proof>=3)event.rate=physics.requested_rate;
                                physics.shift=event;record_event(ShiftEventKind::request,d.result,event,pre,now);
                            }else record_event(ShiftEventKind::rejected,d.result,event,pre,now);
                        }
                    }
                    if(delta||d.result!=ManualResult::held||physics.reason==ManualResult::warmup){
                        physics.reason=d.result;physics.prediction=d.predicted_rpm;
                    }
                    old_pair=gearbox_limit_word(f.maximum,f.minimum);new_pair=gearbox_limit_word(d.maximum,d.minimum);
                    if(old_pair!=new_pair){
                        if(uint64_t(InterlockedCompareExchange64(limits,LONG64(new_pair),LONG64(old_pair)))==old_pair){
                            changed=true;++physics.writes;
                        }else {++physics.conflicts;disarm(ManualResult::conflict);fatal=true;}
                    }
                }
            }else if(physics.warm>=5&&!fatal&&auto_writes_ok.load(std::memory_order_relaxed)){
                const int prev_hold=physics.auto_upshift.hold_gear;
                const auto au=auto_upshift_decide(physics.auto_upshift,f,throttle,road,now,auto_upshift_pct.load(std::memory_order_relaxed));
                if(au.nudge){
                    old_pair=gearbox_limit_word(f.maximum,f.minimum);
                    new_pair=gearbox_limit_word(au.maximum,au.minimum);
                    if(old_pair!=new_pair){
                        if(uint64_t(InterlockedCompareExchange64(limits,LONG64(new_pair),LONG64(old_pair)))==old_pair){
                            changed=true;++physics.writes;
                            if(physics.auto_upshift.hold_gear!=prev_hold)++physics.auto_upshifts;
                        }else {++physics.conflicts;disarm(ManualResult::conflict);fatal=true;}
                    }
                }
            }
        }
        before_stock=qpc();
        result=stock(g,stock_throttle,idle,top,revs,flag,a7,a8,a9,a10,a11,a12,a13,a14);
        after_stock=qpc();
        if(trace_this_step){
            // Same verified component and exact native call only. No clutch,
            // gear, solver output, configuration, RPM, throttle or timer writes.
            ManualFrame after_frame{};ShiftSample after_sample{};ClutchObservation clutch_after{};
            const auto stamp=GetTickCount64();
            if(read_frame(g,revs,top,idle,stamp,after_frame)&&read_shift_sample(g,after_sample)&&
               read_clutch(g,after_frame,after_sample,throttle,a7,a13,clutch_after)){
                // The input shaft speed describes the pre-update ratio, not a
                // newly committed gear. Avoid applying it to the post ratio.
                const auto e=clutch_evidence(clutch_before,trace_lower_ratio);
                const auto id=++physics.clutch_samples;
                auto& row=physics.clutch_rows[(id-1)%clutch_capacity];
                row={id,stamp,physics.identity.identity.handle.lo,physics.identity.identity.handle.hi,clutch_before,clutch_after,e};
                if(!e.valid)++physics.clutch_invalid;
                if(e.moving)++physics.clutch_moving;
                if(e.coupled_candidate)++physics.clutch_coupled;
                physics.shift_sample=after_sample;
            }else ++physics.clutch_invalid;
        }
        if(timing_observed&&physics.active){
            ShiftSample post{};
            if(!read_shift_sample(g,post)){physics.sample_valid=false;abort_shift(ManualResult::invalid);}
            else {
                physics.shift_sample=post;
                auto& t=physics.shift;
                // Only an accepted manual shift, never a generic clock override.
                if(t.active){
                    const auto stamp=GetTickCount64();
                    if(!t.started&&post.wanted==t.to&&post.engaged==t.from){
                        t.started=stamp;t.duration=native_shift_duration(post);record_event(ShiftEventKind::native_start,physics.reason,t,post,stamp);
                    }
                    if(t.started){
                        if(std::isfinite(a13)&&a13>0.f&&a13<=0.1f)t.sim_seconds+=a13;
                        const float gate=native_torque_multiplier(post);if(gate>=0.f){t.min_gate=std::min(t.min_gate,gate);if(gate==0.f)++t.cut_steps;}
                    }
                    if(t.started&&post.engaged==t.from&&post.wanted==t.to&&pre.engaged==t.from&&pre.wanted==t.to){
                        // Change no configuration, clutch, engaged gear or RPM.
                        // First observe at least three genuine native clock increments.
                        if(t.rate!=physics.requested_rate)t.rate=1.f;
                        const auto d=shift_timer_decide(pre,post,a13,t.rate);
                        if(d.matched){
                            ++physics.timing_matches;++t.matched;if(physics.timing_proof<3)++physics.timing_proof;
                            if(d.adjust&&physics.timer_writable&&!physics.timing_conflicts&&t.rate!=1.f){
                                ManualFrame verify{};
                                if(read_frame(g,revs,top,idle,stamp,verify)&&verify.engaged==post.engaged&&verify.wanted==post.wanted&&
                                   guarded_timer_cas(g,post.elapsed,d.next)){++physics.timing_writes;++t.adjusted;physics.shift_sample.elapsed=d.next;}
                                else {++physics.timing_conflicts;record_event(ShiftEventKind::timing_conflict,ManualResult::conflict,t,post,stamp);t.rate=1.f;}
                            }else if(physics.ref_timing&&t.to>t.from&&physics.timing_proof>=3&&physics.timer_writable&&!physics.timing_conflicts&&
                                     post.elapsed<d.duration&&clutch_supported&&std::isfinite(a7)&&
                                     ref_engage_ready(f.rpm,std::abs(a7)*9.5492965855f,f.ratios[t.from],f.ratios[t.to],f.redline)){
                                // The reference game would be pulling already: end the title\'s wait.
                                ManualFrame verify{};
                                if(read_frame(g,revs,top,idle,stamp,verify)&&verify.engaged==post.engaged&&verify.wanted==post.wanted&&
                                   guarded_timer_cas(g,post.elapsed,d.duration)){++physics.timing_writes;++physics.early_engages;++t.adjusted;physics.shift_sample.elapsed=d.duration;}
                                else {++physics.timing_conflicts;record_event(ShiftEventKind::timing_conflict,ManualResult::conflict,t,post,stamp);}
                            }
                        }
                    }
                    if(post.engaged==t.to&&post.wanted==t.to){
                        record_event(ShiftEventKind::complete,physics.reason,t,post,stamp);
                        physics.lock_pending=stamp;
                        if(t.to<t.from){physics.settle=t;physics.settle.peak_rpm=0.f;physics.settle.peak_shaft_rpm=-1.f;physics.settle_until=stamp+settle_ms;}
                        t={};
                    }
                    else if(post.engaged!=t.from||(post.wanted!=t.to&&post.wanted!=t.from)||stamp-t.requested>5000)abort_shift(ManualResult::shifting);
                }
            }
        }
        // Open clutch or dead engine: the drivetrain after this step drives no wheels.
        if(physics.active&&(engine_dead.load()||bite_engagement(live_pedal(GetTickCount64()))<=0.f)&&neutral.hold(g))++physics.neutral_steps;
    }__finally {
        if(swapped){
            if(InterlockedCompareExchange64(list,own_ratios,ours)==ours)++physics.gear_restores;
            else {++physics.conflicts;disarm(ManualResult::conflict);fatal=true;target_pointer.store(0,std::memory_order_release);}
        }
        if(changed){
            // No persistent raw limit changes: restore the exact pair before
            // returning to the drivetrain, including exceptional unwinding.
            if(uint64_t(InterlockedCompareExchange64(limits,LONG64(old_pair),LONG64(new_pair)))==new_pair)++physics.restores;
            else {++physics.conflicts;disarm(ManualResult::conflict);fatal=true;target_pointer.store(0,std::memory_order_release);}
        }
        const auto end=qpc();if(start&&before_stock>=start&&after_stock&&end>=after_stock){
            const auto spent=before_stock-start+end-after_stock; if(spent>physics.overhead_max)physics.overhead_max=spent;
        }
        ReleaseSRWLockExclusive(&lock);
    }
    return result;
}

bool writable_range(uintptr_t at,size_t size) noexcept {
    MEMORY_BASIC_INFORMATION m{};
    if(!VirtualQuery(reinterpret_cast<const void*>(at),&m,sizeof(m))||m.State!=MEM_COMMIT||(m.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return false;
    const auto b=reinterpret_cast<uintptr_t>(m.BaseAddress);const auto p=m.Protect&0xff;
    return at>=b&&at-b<=m.RegionSize&&size<=m.RegionSize-(at-b)&&(p==PAGE_READWRITE||p==PAGE_WRITECOPY||p==PAGE_EXECUTE_READWRITE||p==PAGE_EXECUTE_WRITECOPY);
}
bool timing_signatures(uintptr_t image) noexcept {
    constexpr unsigned char dt[]={0xc5,0x7a,0x10,0xb4,0x24,0,2,0,0};
    constexpr unsigned char clock[]={0xc5,0x8a,0x58,0xc0,0xc5,0xfa,0x11,0x00,0x39,0xf9};
    constexpr unsigned char threshold[]={0xc4,0xc1,0x78,0x2e,0x84,0x96,0x84,0,0,0};
    constexpr unsigned char commit[]={0xc5,0xf8,0x57,0xc0,0x89,0xcf,0x89,0x8e,0xc4,0,0,0};
    constexpr unsigned char gate[]={0x8b,0x41,0x50,0xc5,0xf8,0x28,0xc1,0x8d,0x50,0xff,0x83,0xfa,0x02};
    return bytes_match(image+0x5199d6f,dt,sizeof(dt))&&bytes_match(image+0x519a85c,clock,sizeof(clock))&&bytes_match(image+0x519a84c,threshold,sizeof(threshold))&&
        bytes_match(image+0x519ae57,commit,sizeof(commit))&&bytes_match(image+0x5199b70,gate,sizeof(gate));
}
bool clutch_signatures(uintptr_t image) noexcept {
    // Ghidra MCP: caller aggregates driven-wheel speed, multiplies by native
    // effective ratio, and passes XMM12 in stack argument seven.
    constexpr unsigned char product[]={0xc5,0x7a,0x59,0x64,0x24,0x7c};
    constexpr unsigned char stack_arg[]={0xc5,0x7a,0x11,0x64,0x24,0x30};
    constexpr unsigned char ratio[]={0xc5,0xfa,0x10,0x81,0x84,0,0,0};
    return timing_signatures(image)&&bytes_match(image+0x5198ab9,product,sizeof(product))&&
        bytes_match(image+0x5198b6a,stack_arg,sizeof(stack_arg))&&bytes_match(image+0x4ec73f6,ratio,sizeof(ratio));
}
bool swap_call(uintptr_t site,uint64_t expected,uint64_t replacement) noexcept {
    bool unclean=false;const bool swapped=swap_code_word(site,expected,replacement,unclean);
    if(unclean)fatal=true;
    return swapped;
}
bool install(uintptr_t image) noexcept {
    if(installed)return !fatal;
    if(fatal)return false;
    constexpr unsigned char caller[]={0xc5,0xfa,0x11,0x6c,0x24,0x20,0xc5,0xfa,0x11,0x64,0x24,0x38,0xe8,0x6b,0x0d,0x00,0x00,0x4c,0x8b,0x76,0x10};
    constexpr unsigned char wrapper[]={0x56,0x48,0x83,0xec,0x70,0xc5,0x78,0x29,0x4c,0x24,0x60};
    constexpr unsigned char clamp[]={0x8b,0x96,0xd8,0,0,0,0x8b,0x86,0xdc,0,0,0};
    const auto at=image+site_rva;
    if((relay&&callsite!=at)||(at&7)||!bytes_match(at-12,caller,sizeof(caller))||!bytes_match(image+original_rva,wrapper,sizeof(wrapper))||
       !bytes_match(image+0x519a547,clamp,sizeof(clamp))){hook_reason="callsite-signature-mismatch";fatal=true;return false;}
    callsite=at;timing_supported=timing_signatures(image);clutch_supported=clutch_signatures(image);
    if(!relay){
        stock=reinterpret_cast<GearboxStock>(image+original_rva);
        relay=near_relay(callsite);
        if(!relay){hook_reason="no-rel32-relay";fatal=true;return false;}
        const auto code=gearbox_relay(reinterpret_cast<uintptr_t>(&target_pointer),reinterpret_cast<uintptr_t>(&dispatch),reinterpret_cast<uintptr_t>(stock));
        std::memcpy(relay,code.data(),code.size());DWORD old{};
        const int64_t disp=int64_t(reinterpret_cast<uintptr_t>(relay))-int64_t(callsite+5);
        if(disp<INT32_MIN||disp>INT32_MAX||!VirtualProtect(relay,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),relay,code.size())){
            VirtualFree(relay,0,MEM_RELEASE);relay=nullptr;hook_reason="relay-protection-failed";fatal=true;return false;}
        HMODULE pinned{};
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&dispatch),&pinned)){
            VirtualFree(relay,0,MEM_RELEASE);relay=nullptr;hook_reason="generation-pin-failed";fatal=true;return false;}
        patched_word=gearbox_call_word(original_word,int32_t(disp));
        LARGE_INTEGER freq{};if(QueryPerformanceFrequency(&freq))qpc_frequency=uint64_t(freq.QuadPart);
    }
    if(!swap_call(callsite,original_word,patched_word)){hook_reason="callsite-race-or-protection";fatal=true;return false;}
    hook_reason=fatal?"installed-protection-failure":"installed";installed=true;return !fatal;
}
// Verified call to the engagement ramp, plus the two places that turn
// engagement into the grip limit and the slip torque.
bool install_clutch(uintptr_t image) noexcept {
    if(clutch_installed)return !fatal;
    if(fatal)return false;
    constexpr unsigned char before[]={0xc5,0x98,0x57,0xc0,0xc4,0xc1,0x7a,0x5f,0xc4,0xc5,0xfa,0x11,0x44,0x24,0x38};
    constexpr unsigned char ramp[]={0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0xc0,0x00,0x00,0x00};
    constexpr unsigned char reads_engagement[]={0xc5,0xfa,0x10,0x41,0x58};
    const auto at=image+clutch_site_rva;
    if((clutch_relay&&clutch_callsite!=at)||(at&7)||!bytes_match(at-sizeof(before),before,sizeof(before))||
       !bytes_match(at,&clutch_original_word,sizeof(clutch_original_word))||!bytes_match(image+clutch_original_rva,ramp,sizeof(ramp))||
       !bytes_match(image+0x5199be1,reads_engagement,sizeof(reads_engagement))||
       !bytes_match(image+0x519c7b1,reads_engagement,sizeof(reads_engagement)))return false;
    clutch_callsite=at;clutch_image.store(image);
    if(!clutch_relay){
        clutch_stock=reinterpret_cast<ClutchStock>(image+clutch_original_rva);
        clutch_relay=near_relay(at);
        if(!clutch_relay)return false;
        const auto code=gearbox_relay(reinterpret_cast<uintptr_t>(&target_pointer),reinterpret_cast<uintptr_t>(&clutch_dispatch),reinterpret_cast<uintptr_t>(clutch_stock));
        std::memcpy(clutch_relay,code.data(),code.size());DWORD old{};
        const int64_t disp=int64_t(reinterpret_cast<uintptr_t>(clutch_relay))-int64_t(at+5);
        HMODULE pinned{};
        if(disp<INT32_MIN||disp>INT32_MAX||!VirtualProtect(clutch_relay,4096,PAGE_EXECUTE_READ,&old)||
           !FlushInstructionCache(GetCurrentProcess(),clutch_relay,code.size())||
           !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&clutch_dispatch),&pinned)){
            VirtualFree(clutch_relay,0,MEM_RELEASE);clutch_relay=nullptr;return false;}
        clutch_patched_word=gearbox_call_word(clutch_original_word,int32_t(disp));
    }
    if(!swap_call(at,clutch_original_word,clutch_patched_word))return false;
    clutch_installed=true;return !fatal;
}
void unpatch_clutch() noexcept {
    pedal.drop();wheel_clutch.drop();neutral.release();
    if(clutch_installed){
        if(swap_call(clutch_callsite,clutch_patched_word,clutch_original_word)||
           bytes_match(clutch_callsite,&clutch_original_word,sizeof(clutch_original_word)))clutch_installed=false;
        else {fatal=true;hook_reason="clutch-unpatch-conflict-pass-through";}
    }
}
void unpatch() noexcept {
    unpatch_clutch();
    if(!installed)return;
    if(swap_call(callsite,patched_word,original_word)||bytes_match(callsite,&original_word,sizeof(original_word))){installed=false;hook_reason="unpatched";}
    else {fatal=true;hook_reason="unpatch-conflict-pass-through";}
}
bool opted() noexcept {return io::present(L"enable-diagnostics")&&io::present(L"enable-experimental-manual")&&!io::present(L"top-speed-cancel")&&!io::failed();}
bool writes_enabled() noexcept {return opted()&&io::present(L"enable-manual-writes");}
}
void ManualTransmission::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_status_)return;
        if(!TryAcquireSRWLockExclusive(&lock))return;
        const auto snapshot=physics;ReleaseSRWLockExclusive(&lock);
        next_status_=now+250;std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.manual.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason
           <<"\ninstalled="<<installed<<"\nfault="<<fatal.load()<<"\navailable="<<hud_.available<<"\nactive="<<snapshot.active<<"\narming="<<armed_<<"\ntest="<<snapshot.test
           <<"\nreason="<<manual_result_name(snapshot.reason)<<"\nsequence="<<last_sequence_<<"\nobserved_calls="<<snapshot.calls
           <<"\nwarm_calls="<<snapshot.warm<<"\nlimit_writes="<<snapshot.writes<<"\nlimit_restores="<<snapshot.restores
           <<"\nrestore_conflicts="<<snapshot.conflicts<<"\nhook_overhead_max_us="<<(qpc_frequency?double(snapshot.overhead_max)*1e6/double(qpc_frequency):0)
           <<"\nvehicle_lo="<<std::hex<<snapshot.identity.identity.handle.lo<<"\nvehicle_hi="<<snapshot.identity.identity.handle.hi<<"\ngearbox="<<snapshot.identity.gearbox<<"\ncallsite="<<callsite
           <<"\nrelay="<<reinterpret_cast<uintptr_t>(relay)<<std::dec<<"\nengaged="<<snapshot.engaged<<"\nwanted="<<snapshot.wanted
           <<"\ntarget="<<snapshot.target<<"\nfirst="<<snapshot.first<<"\nreverse="<<snapshot.reverse<<"\nmin="<<snapshot.min<<"\nmax="<<snapshot.max
           <<"\nrpm="<<snapshot.rpm<<"\nredline="<<snapshot.redline<<"\npredicted_rpm="<<snapshot.prediction<<"\nsettled="<<snapshot.settled<<"\ndrive_state="<<snapshot.drive_state<<"\ntorque_cut="<<snapshot.torque_cut
           <<"\ntiming_supported="<<timing_supported<<"\ntiming_sample_valid="<<snapshot.sample_valid<<"\ntiming_rate="<<snapshot.requested_rate
           <<"\nref_timing="<<snapshot.ref_timing<<"\nearly_engages="<<snapshot.early_engages<<"\nrpm_gate="<<snapshot.rpm_gate<<"\ntiming_proof="<<snapshot.timing_proof<<"\ntiming_matches="<<snapshot.timing_matches<<"\ntiming_writes="<<snapshot.timing_writes<<"\ntiming_conflicts="<<snapshot.timing_conflicts
           <<"\nshift_events="<<snapshot.event_id<<"\nshift_timer="<<snapshot.shift_sample.elapsed<<"\nshift_duration_common="<<snapshot.shift_sample.common
           <<"\nshift_duration_up="<<snapshot.shift_sample.up<<"\nshift_duration_down="<<snapshot.shift_sample.down<<"\nclutch_fraction="<<snapshot.shift_sample.coupling
           <<"\nclutch_target="<<snapshot.shift_sample.coupling_target<<"\nclutch_gate="<<(snapshot.sample_valid?native_torque_multiplier(snapshot.shift_sample):-1.f)
           <<"\nclutch_probe_supported="<<clutch_supported<<"\nclutch_probe_active="<<snapshot.clutch_probe
           <<"\nclutch_samples="<<snapshot.clutch_samples<<"\nclutch_invalid="<<snapshot.clutch_invalid
           <<"\nclutch_moving="<<snapshot.clutch_moving<<"\nclutch_coupled_candidates="<<snapshot.clutch_coupled
           <<"\ntoggle_presses="<<toggle_presses_<<"\non_ms="<<on_ms_<<"\nexit="<<exit_<<"\nengine_moves="<<engine_moves_<<"\nengine_proved="<<snapshot.engine_proved<<"\nneutral_steps="<<snapshot.neutral_steps
           <<"\nrev_caps="<<snapshot.rev_caps<<"\ntwo_step_rpm="<<two_step_rpm_target.load(std::memory_order_relaxed)<<"\ntwo_step_caps="<<snapshot.two_step_caps<<"\nauto_upshift_pct="<<auto_upshift_pct.load(std::memory_order_relaxed)<<"\nauto_upshifts="<<snapshot.auto_upshifts<<"\nthrottle="<<snapshot.throttle
           <<"\nroad="<<(road_mode_&&(armed_||snapshot.active))<<"\nroad_ended="<<road_.ended()<<"\nai_drive="<<ai_.active()<<"\ntraffic_off="<<traffic_frames_<<"\ntraffic_capped="<<traffic_.capped()<<"\nnearby_vehicles="<<(nearby_.listed<0?-1:nearby_.existing)<<"\nnearby_moving="<<(nearby_.listed<0?-1:nearby_.moving)
           <<"\nspeed_mps="<<snapshot.driver_speed<<"\nstep_down="<<snapshot.step_down
           <<"\npedal="<<live_pedal(now)<<"\nclutch_hook="<<clutch_installed<<"\npedal_steps="<<pedal_steps.load()<<"\nclutch_key="<<clutch_vk_<<"\nclutch_presses="<<clutch_presses_
           <<"\nstall_ready="<<stall_ready_<<"\nstalled="<<stalled_<<"\nstalls="<<stalls_<<"\nrestarts="<<restarts_<<"\nengine_off="<<engine_off_
           <<"\nengine_running="<<engine_running_<<"\nengine_reapplied="<<engine_reapplied_<<"\nwheel_rpm="<<seen_wheel_rpm.load()<<"\nidle_rpm="<<seen_idle_rpm.load()
           <<"\nredline_rad="<<view_.redline_rad<<"\nwheel_radius="<<view_.wheel_radius
           <<"\ndrive_rows="<<snapshot.drive_samples
           <<"\nlaunch_on="<<launch_apply.load()<<"\nlaunch_rows="<<snapshot.launch_samples<<"\nlaunch_steps="<<launch_steps.load()
           <<"\ngears_on="<<snapshot.gears_on<<"\ngear_swaps="<<snapshot.gear_swaps<<"\ngear_restores="<<snapshot.gear_restores
           <<"\ngear_file_ok="<<gear_file_ok_<<"\ngear_model="<<std::hex<<view_.model<<std::dec;
        // The car's own gearing, then the player's (empty when there is none).
        if(view_.available){
            const auto& c=view_.stock;out<<"\ngear_car_final="<<c.final_drive<<"\ngear_car=";
            for(int i=c.first;i<c.count;++i)out<<(i>c.first?";":"")<<c.ratios[i];
        }
        if(snapshot.gears_on){
            out<<"\ngear_final="<<snapshot.gears.final_drive<<"\ngear_ratios=";
            for(int i=0;i<snapshot.gears.gears;++i)out<<(i?";":"")<<snapshot.gears.ratio[i];
        }
        out<<'\n';
        if(!io::replace(dir_/"manual-status.txt",out.str()))target_pointer.store(0,std::memory_order_release);
        const bool trace_logs=io::present(L"enable-trace-logs");
        if(snapshot.event_id>last_event_){
            if(!trace_logs){last_event_=snapshot.event_id;}
            else {
            std::ostringstream events;events.imbue(std::locale::classic());
            if(!last_event_)events<<"id,tick_ms,event,reason,from,to,engaged,wanted,state,rate,native_duration_s,native_elapsed_s,simulation_s,wall_ms,request_ms,matched,adjusted,cut_steps,predicted_rpm,redline_rpm,gate,min_gate,clutch,clutch_target,engine_rpm,shaft_rpm,shaft_valid,cut,stationary,idle_rpm,speed_mps,from_ratio,to_ratio,peak_rpm,peak_shaft_rpm,pedal\n";
            const auto first=std::max(last_event_+1,snapshot.event_id>=event_capacity?snapshot.event_id-event_capacity+1:1);
            for(auto i=first;i<=snapshot.event_id;++i){const auto& e=snapshot.events[(i-1)%event_capacity];if(e.id!=i)continue;
                events<<e.id<<','<<e.tick<<','<<event_name(e.kind)<<','<<manual_result_name(e.reason)<<','<<e.from<<','<<e.to<<','<<e.engaged<<','<<e.wanted<<','<<e.state<<','<<e.rate<<','<<e.duration<<','<<e.timer<<','<<e.sim_seconds<<','<<e.elapsed_ms<<','<<e.request_ms<<','<<e.matched<<','<<e.adjusted<<','<<e.cut_steps<<','<<e.prediction<<','<<e.redline<<','<<e.gate<<','<<e.min_gate<<','<<e.clutch<<','<<e.clutch_target
                    <<','<<e.at.engine_rpm<<','<<e.at.shaft_rpm<<','<<e.at.shaft_valid<<','<<e.at.cut<<','<<e.at.stationary<<','<<e.at.idle_rpm<<','<<e.at.speed<<','<<e.at.from_ratio<<','<<e.at.to_ratio<<','<<e.peak_rpm<<','<<e.peak_shaft_rpm<<','<<e.at.pedal<<'\n';}
            if(io::append(dir_/("shift-events-"+token_+".csv"),events.str()))last_event_=snapshot.event_id;
            else target_pointer.store(0,std::memory_order_release);
            }
        }
        if(snapshot.drive_samples>last_drive_sample_){
            if(!trace_logs){last_drive_sample_=snapshot.drive_samples;}
            else {
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!last_drive_sample_)rows<<drive_header;
            const auto begin=std::max(last_drive_sample_+1,snapshot.drive_samples>=drive_capacity?snapshot.drive_samples-drive_capacity+1:1);
            for(uint64_t i=begin;i<=snapshot.drive_samples;++i)write_drive_row(rows,snapshot.drive_rows[(i-1)%drive_capacity]);
            if(io::append(dir_/("drive-"+token_+".csv"),rows.str()))last_drive_sample_=snapshot.drive_samples;
            else target_pointer.store(0,std::memory_order_release);
            }
        }
        if(snapshot.launch_samples>last_launch_sample_){
            if(!trace_logs){last_launch_sample_=snapshot.launch_samples;}
            else {
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!last_launch_sample_)rows<<"tick_ms,engine_rpm,wheel_rpm,engine_torque,full_slip_torque,stock_engagement,engagement\n";
            const auto begin=std::max(last_launch_sample_+1,snapshot.launch_samples>=launch_capacity?snapshot.launch_samples-launch_capacity+1:1);
            for(uint64_t i=begin;i<=snapshot.launch_samples;++i){const auto& r=snapshot.launch_rows[(i-1)%launch_capacity];
                rows<<r.tick<<','<<r.engine_rpm<<','<<r.wheel_rpm<<','<<r.torque<<','<<r.full<<','<<r.stock<<','<<r.written<<'\n';}
            if(io::append(dir_/("launch-"+token_+".csv"),rows.str()))last_launch_sample_=snapshot.launch_samples;
            }
        }
        if(snapshot.clutch_samples>last_clutch_sample_){
            if(!trace_logs&&!io::present(L"enable-clutch-probe")&&!io::present(L"enable-input-trace")){last_clutch_sample_=snapshot.clutch_samples;}
            else {
            std::ostringstream trace;trace.imbue(std::locale::classic());
            if(!last_clutch_sample_)trace<<"id,tick_ms,vehicle_lo,vehicle_hi,valid,ratio_matches,moving,coupled_candidate,speed_mps,dt,throttle,engine_rpm,redline_rpm,shaft_rad_s,shaft_rpm,engine_minus_shaft_rpm,lower_gear_rpm,engaged,wanted,state,ratio_scale,gear_ratio,effective_ratio,ramp,slip,capacity,coupling,target,gate,cut,post_engaged,post_wanted,post_state,post_coupling,post_target,post_gate,post_cut\n";
            const auto begin=std::max(last_clutch_sample_+1,snapshot.clutch_samples>=clutch_capacity?snapshot.clutch_samples-clutch_capacity+1:1);
            for(uint64_t i=begin;i<=snapshot.clutch_samples;++i){
                const auto& row=snapshot.clutch_rows[(i-1)%clutch_capacity];const auto& a=row.before;const auto& b=row.after;const auto& e=row.evidence;
                trace<<row.id<<','<<row.tick<<','<<std::hex<<row.lo<<','<<row.hi<<std::dec<<','<<e.valid<<','<<e.ratio_matches<<','<<e.moving<<','<<e.coupled_candidate
                     <<','<<a.speed<<','<<a.dt<<','<<a.throttle<<','<<a.rpm<<','<<a.redline<<','<<a.shaft_rad_s<<','<<e.shaft_rpm<<','<<e.difference<<','<<e.lower_gear_rpm
                     <<','<<a.engaged<<','<<a.wanted<<','<<a.state<<','<<a.ratio_scale<<','<<a.gear_ratio<<','<<a.effective_ratio<<','<<a.ramp<<','<<a.slip<<','<<a.capacity
                     <<','<<a.coupling<<','<<a.target<<','<<a.gate<<','<<a.cut<<','<<b.engaged<<','<<b.wanted<<','<<b.state<<','<<b.coupling<<','<<b.target<<','<<b.gate<<','<<b.cut<<'\n';
            }
            if(io::append(dir_/("clutch-trace-"+token_+".csv"),trace.str()))last_clutch_sample_=snapshot.clutch_samples;
            else target_pointer.store(0,std::memory_order_release);
            }
        }
    }catch(...){target_pointer.store(0,std::memory_order_release);}
}
bool ManualTransmission::clutch_probe_demand(bool requested) noexcept {
    if(!requested){clutch_probe_deadline_=0;clutch_probe_exhausted_=false;clutch_probe_identity_.reset();return false;}
    if(!clutch_probe_deadline_)clutch_probe_deadline_=GetTickCount64()+60000;
    if(GetTickCount64()>=clutch_probe_deadline_)clutch_probe_exhausted_=true;
    return !clutch_probe_exhausted_;
}
void ManualTransmission::wheel(const WheelGears& w) noexcept {
    const auto now=GetTickCount64();
    if(!w.connected){
        wheel_lever.store(no_lever);wheel_paddle.store(0);wheel_clutch.drop();wheel_gas_=0.f;two_step_rpm_target.store(0.f,std::memory_order_relaxed);
        auto_upshift_pct.store(98,std::memory_order_relaxed);
        return;
    }
    wheel_lever.store(w.h_pattern?w.lever:no_lever);wheel_needs_clutch.store(w.has_clutch);
    const bool ours=hud_.active&&!road_mode_;
    wheel_clutch.set_analog(ours?w.clutch:0.f,now);
    wheel_gas_=ours&&std::isfinite(w.gas)?std::clamp(w.gas,0.f,1.f):0.f;
    two_step_rpm_target.store(ours&&std::isfinite(w.two_step_rpm)&&w.two_step_rpm>0.f?w.two_step_rpm:0.f,std::memory_order_relaxed);
    auto_upshift_pct.store(w.auto_upshift_pct<=0?0:std::clamp(w.auto_upshift_pct,80,100),std::memory_order_relaxed);
    if(ours&&w.clutch>0.05f)pedal_used_=true;
    if(ours&&w.up!=w.down)wheel_paddle.store(w.up?1:-1);
}
bool ManualTransmission::in_reverse() const noexcept {return hud_.active&&live_reverse.load(std::memory_order_relaxed);}
bool ManualTransmission::in_neutral() const noexcept {return hud_.active&&lever_neutral.load(std::memory_order_relaxed);}
// Every script tick, ahead of the plugin's sampling throttle.
void ManualTransmission::frame() noexcept {
    const auto now=GetTickCount64();
    speed_now.store(target_pointer.load(std::memory_order_acquire)?read_speed(host_,driver_vehicle_):-1.f,std::memory_order_relaxed);
    // The clutch key is read here so that holding it has no lag.
    if(key_clutch_&&hud_.active){
        DWORD owner=0;GetWindowThreadProcessId(GetForegroundWindow(),&owner);
        const bool down=pad_clutch_||(owner==GetCurrentProcessId()&&(GetAsyncKeyState(clutch_vk_)&0x8000)!=0);
        if(down&&!key_down_)++clutch_presses_;
        key_down_=down;pedal.set(down?pedal_floored:0.f,now);
        if(down)pedal_used_=true;
    }else key_down_=false;
    stall_frame(now);
    if(road_mode_&&io::present(L"enable-manual-road-test")){
        traffic_check_.reset();
        if(traffic_ready_&&traffic_.hold(host_))++traffic_frames_;
        if(now>=nearby_due_){nearby_due_=now+1000;nearby_=nearby_vehicles(host_);}
    }else if(io::present(L"enable-traffic-check")){
        try {
            auto text=traffic_check_.tick(host_,traffic_,now);
            if(!text.empty())io::replace(dir_/"traffic-status.txt",std::move(text));
        }catch(...){traffic_.release(host_);}
    }else {traffic_.release(host_);traffic_check_.reset();}
}
// The stall rule (stall.hpp), judged from the last physics step. The game's own
// engine switch makes the revs and the sound die with it.
void ManualTransmission::stall_frame(uint64_t now) noexcept {
    if(!key_clutch_||!hud_.active||!stall_ready_)return;
    const float wheels=seen_wheel_rpm.load(),idle_rpm=seen_idle_rpm.load(),throttle=seen_throttle.load();
    DWORD owner=0;GetWindowThreadProcessId(GetForegroundWindow(),&owner);
    // The accelerator counts too, key or trigger, in case the game drops the
    // throttle of a dead engine.
    const bool accelerate=owner==GetCurrentProcessId()&&(GetAsyncKeyState('W')&0x8000)!=0;
    const float gas=accelerate?1.f:std::max({throttle,pad_gas_,wheel_gas_});
    const float engagement=lever_neutral.load()?0.f:bite_engagement(live_pedal(now));
    const StallInput in{pedal_used_,engagement,wheels,idle_rpm,gas};
    const auto event=stall_step(stalled_,in);
    if(event==StallEvent::stalled){
        ++stalls_;stall_vehicle_=driver_vehicle_;engine_off_=switch_engine(false);engine_checked_=now;
    }else if(event!=StallEvent::none){++restarts_;start_engine();}
    else if(stalled_&&now>=engine_checked_+500){
        // Should the game start it again by itself, it is switched off again.
        engine_checked_=now;engine_running_=engine_running(host_,stall_vehicle_);
        if(engine_running_==1&&switch_engine(false)){++engine_reapplied_;engine_off_=true;}
    }
    engine_dead.store(stalled_);hud_.stalled=stalled_;
    if(event==StallEvent::none)return;
    engine_running_=engine_running(host_,stall_vehicle_);
    if(!io::present(L"enable-trace-logs"))return;
    try {
        std::ostringstream row;row.imbue(std::locale::classic());
        if(stalls_==1&&!restarts_)row<<"tick_ms,event,wheel_rpm,idle_rpm,engagement,throttle,engine_running\n";
        row<<now<<','<<stall_event_name(event)<<','<<in.wheel_rpm<<','<<in.idle_rpm<<','<<in.engagement<<','<<in.throttle<<','<<engine_running_<<'\n';
        io::append(dir_/("stall-events-"+token_+".csv"),row.str());
    }catch(...){}
}
bool ManualTransmission::switch_engine(bool on) noexcept {
    vise::NativeCall c;
    // At once; while off, the game may not start it by itself.
    return stall_vehicle_.valid()&&c.push_handle(stall_vehicle_)&&c.push_bool(on)&&c.push_bool(true)&&c.push_bool(!on)&&
        host_.invoke_native(vise::natives::VEHICLE::SET_VEHICLE_ENGINE_ON,c)==VISE_OK;
}
// Every way out of manual comes through here: no car is left dead.
void ManualTransmission::start_engine() noexcept {
    if(engine_off_){switch_engine(true);engine_off_=false;}
    stalled_=false;engine_dead.store(false);hud_.stalled=false;
}
void ManualTransmission::idle(bool keep_gearbox) noexcept {
    if(armed_||hud_.active){exit_=why_;on_ms_=on_at_?GetTickCount64()-on_at_:0;}
    if(stalled_||engine_off_)start_engine();
    pedal_used_=false;seen_wheel_rpm.store(-1.f);launch_engine.store(0);
    why_="no-demand";
    // Manual ending for any reason hands a self-driven car back to its driver.
    ai_.release(host_);key_clutch_=false;
    if(road_mode_){traffic_.release(host_);road_.end();road_mode_=false;reported_idle_=false;}
    const bool available=writes_enabled()&&!fatal;
    // Ordinary idle path never queries natives, filesystem or component data.
    if(!keep_gearbox&&reported_idle_&&!installed&&!armed_&&!hud_.active&&hud_.available==available&&!view_.available)return;
    if(!keep_gearbox)auto_writes_ok.store(false,std::memory_order_relaxed);
    if(!keep_gearbox)target_pointer.store(0,std::memory_order_release);
    armed_=false;test_mode_=false;
    hud_={available,false,false};
    if(!TryAcquireSRWLockExclusive(&lock))return;
    physics.clutch_probe=false;physics.road=false;manual_target_=false;
    if(keep_gearbox){disarm(ManualResult::disabled);unpatch_clutch();ReleaseSRWLockExclusive(&lock);return;}
    physics.identity={};verified_target_.reset();physics.warm=0;physics.timing_proof=0;physics.timer_writable=false;physics.sample_valid=false;physics.requested_rate=1.f;physics.gears_on=false;disarm(ManualResult::disabled);unpatch();
    ReleaseSRWLockExclusive(&lock);view_={};reported_idle_=true;report(true);
}
void ManualTransmission::use_gears(const GearBook& book,const std::set<uint64_t>& close,bool file_ok) noexcept {
    try {
        book_=book;close_=close;gear_file_ok_=file_ok;view_.file_ok=file_ok;
        if(!view_.model)return;
        const bool box=close_.count(view_.model)!=0;
        // The box's ratios are worked out on the next look at the car.
        if(box!=view_.close){view_.close=box;view_.setup.reset();}
        if(box)return;
        const auto saved=book_.find(view_.model);
        if(saved!=book_.end())view_.setup=saved->second;else view_.setup.reset();
    }catch(...){gear_file_ok_=false;}
}
bool ManualTransmission::prepare_backend() {
    if(backend_.ready())return true;
    const auto now=GetTickCount64();
    if(image_state_.load(std::memory_order_acquire)==0){
        if(now<next_probe_){report();return false;}
        image_state_.store(1,std::memory_order_release);hook_reason="preparing-mapped-image";
        try {image_worker_=std::thread([this]{prepared_image_.store(TopSpeedBackend::locate_image(),std::memory_order_relaxed);image_state_.store(2,std::memory_order_release);});}
        catch(...){image_state_=0;throw;}
        report(true);return false;
    }
    if(image_state_.load(std::memory_order_acquire)!=2){report();return false;}
    if(image_worker_.joinable())image_worker_.join();
    if(!backend_.initialize_prepared(prepared_image_.load(std::memory_order_relaxed))){
        hook_reason=backend_.initialization_reason();armed_=false;hud_.arming=false;image_state_=0;next_probe_=now+2000;report(true);return false;
    }
    return true;
}
// Page protections of a gearbox not seen before.
bool ManualTransmission::check_target(const ManualTarget& identity) noexcept {
    if(verified_target_&&*verified_target_==identity)return true;
    if(!writable_range(identity.gearbox+0xd8,8)||!writable_range(identity.gearbox+ratio_list,8))return false;
    verified_timer_writable_=writable_range(identity.gearbox+0x70,4);
    verified_target_=identity;
    return true;
}
bool ManualTransmission::read_gearing(uintptr_t gearbox,GearStock& out) noexcept {return read_stock(gearbox,out);}
void ManualTransmission::refresh_gears(const VehicleReading& driver,const ManualTarget& identity) noexcept {
    GearView view{};
    view.model=driver.model;view.file_ok=gear_file_ok_;
    view.parked=driver.speed_mps>=0.f&&driver.speed_mps<=0.5f;
    view.available=read_stock(identity.gearbox,view.stock);
    view.redline_rad=read_redline(identity.engine);view.wheel_radius=identity.wheel_radius;
    view.close=close_.count(driver.model)!=0;
    if(view.close){
        GearSetup box{};
        if(view.available&&close_setup(view.stock,view.redline_rad,view.wheel_radius,box))view.setup=box;
    }else if(const auto saved=book_.find(driver.model);saved!=book_.end())view.setup=saved->second;
    physics.model=driver.model;
    if(page_open_||view.setup)watched_.insert(driver.model);
    physics.gears_on=view.available&&view.setup&&setup_fits(view.stock,*view.setup)&&writes_enabled()&&!fatal;
    if(physics.gears_on)physics.gears=*view.setup;
    view.applied=physics.gears_on&&installed;
    view_=view;
}
// The gear ratios without manual: the same verified gearbox and hook, with no
// gear limit, pedal or shift timing.
void ManualTransmission::keep_gears(const VehicleReading& driver) {
    if(!prepare_backend())return;
    const auto identity=backend_.observe_manual_target(driver.vehicle);
    if(!identity||!check_target(*identity)){why_="gearbox-unavailable";idle();hook_reason="driver-gearbox-unavailable";report(true);return;}
    if(page_open_)watched_.insert(driver.model);
    const bool want_auto=writes_enabled()&&!fatal&&auto_upshift_pct.load(std::memory_order_relaxed)>0;
    const bool watched=want_auto||book_.count(driver.model)||close_.count(driver.model)||watched_.count(driver.model);
    if(watched&&!installed&&!install(identity->image)){why_="hook-not-installed";idle();report(true);return;}
    auto_writes_ok.store(want_auto,std::memory_order_relaxed);
    reported_idle_=false;
    driver_vehicle_=driver.vehicle;
    trace_all.store(io::present(L"enable-input-trace"));
    if(!TryAcquireSRWLockExclusive(&lock))return;
    // Manual may not have been switched off yet if a step held the lock.
    if(physics.active)disarm(ManualResult::disabled);
    manual_target_=false;
    if(physics.identity!=*identity){
        target_pointer.store(0,std::memory_order_release);physics.identity=*identity;physics.warm=0;physics.timing_proof=0;physics.sample_valid=false;physics.settled=false;physics.engine_proof={};physics.gears_on=false;disarm(ManualResult::disabled);
    }
    physics.timer_writable=verified_timer_writable_;physics.ref_timing=false;
    physics.driver_speed=driver.speed_mps;
    physics.lease=GetTickCount64()+lease_ms;
    refresh_gears(driver,*identity);
    target_pointer.store(watched&&installed&&!fatal?identity->gearbox:0,std::memory_order_release);
    ReleaseSRWLockExclusive(&lock);
    report();
}
void ManualTransmission::tick(const std::optional<VehicleReading>& driver,bool foreground,unsigned keys,bool inhibited) noexcept {
    try {
        const auto now=GetTickCount64();const bool allow=writes_enabled();
        const bool test_marker=io::present(L"enable-manual-test"),probe_marker=io::present(L"enable-clutch-probe"),road_marker=io::present(L"enable-manual-road-test");
        const bool road=road_.allowed(road_marker,now);
        const bool test_probe=test_marker&&driver&&driver->speed_mps<=0.5f;
        const bool clutch_probe=clutch_probe_demand(probe_marker)&&!test_probe;
        const bool want_auto=auto_upshift_pct.load(std::memory_order_relaxed)>0;
        const bool gears=driver&&!inhibited&&!fatal&&allow&&(want_auto||page_open_||book_.count(driver->model)||close_.count(driver->model)||watched_.count(driver->model));
        auto_writes_ok.store(allow&&!inhibited&&!fatal&&want_auto,std::memory_order_relaxed);
        const auto stop=[&]{if(gears){idle(true);keep_gears(*driver);}else idle();};
        if(probe_marker&&test_marker){clutch_probe_exhausted_=true;why_="test-markers";stop();return;}
        if(road_marker&&(test_marker||probe_marker)){road_.end();why_="test-markers";stop();return;}
        // A session without its marker or time budget never turns into keyboard manual.
        if(road_mode_&&!road){why_="road-test-over";stop();return;}
        const bool toggle=(keys&1)!=0&&foreground&&!test_probe&&!clutch_probe;
        if(toggle){
            ++toggle_presses_;
        }
        // A running road test needs no keyboard, so it does not need focus.
        if(!opted()||fatal||inhibited||(!foreground&&!test_probe&&!clutch_probe&&!road_mode_)||!driver){
            if(clutch_probe_identity_)clutch_probe_exhausted_=true;
            why_=!opted()?"not-opted-in":fatal?"fault":inhibited?"inhibited":!driver?"not-driving":"focus-lost";stop();return;
        }
        if(clutch_probe&&(armed_||hud_.active)){clutch_probe_exhausted_=true;why_="clutch-probe";stop();return;}
        if(toggle&&(armed_||hud_.active)){why_="manual-key";stop();return;}
        if(toggle&&!allow){stop();return;}
        if(!test_probe&&!clutch_probe&&!toggle&&!armed_&&!hud_.active){stop();return;}
        reported_idle_=false;
        if(toggle&&allow){
            armed_=true;test_mode_=false;arm_deadline_=now+4000;hud_.arming=true;hud_.available=true;on_at_=now;
            pedal_used_=false;stall_ready_=engine_switch_available(host_);
            road_mode_=road;if(road_mode_){road_.start(now);traffic_ready_=TrafficOff::available(host_);traffic_frames_=0;}
            else {std::ifstream in(dir_/"clutch-key.txt");std::string name;std::getline(in,name);clutch_vk_=parse_clutch_key(name);}
        }
        if(!backend_.ready()&&armed_&&now>arm_deadline_){why_="arming-timed-out";idle();return;}
        if(!prepare_backend())return;
        const auto identity=backend_.observe_manual_target(driver->vehicle);
        if(!identity){why_="gearbox-unavailable";idle();hook_reason="driver-gearbox-unavailable";report(true);return;}
        if(clutch_probe){
            if(clutch_probe_identity_&&*clutch_probe_identity_!=*identity){clutch_probe_exhausted_=true;idle();return;}
            clutch_probe_identity_=*identity;
        }
        if(!check_target(*identity)){why_="limits-not-writable";idle();hook_reason="gearbox-limits-not-writable";report(true);return;}
        if(!installed&&!install(identity->image)){why_="hook-not-installed";idle();report(true);return;}
        if(clutch_probe&&!clutch_supported){clutch_probe_exhausted_=true;idle();report(true);return;}
        // File command snapshot was read on I/O worker. Parse only in explicit
        // parked validation, and consume only after lock acquisition.
        uint64_t seq{},lo{},hi{};unsigned command{};
        const bool road_commands=road_mode_&&hud_.active;
        const bool clutch_opted=io::present(L"enable-experimental-clutch");
        trace_all.store(io::present(L"enable-input-trace"));
        if(test_probe||road_commands){
            std::istringstream in(io::manual_request());std::string token,action,tail;
            if(in>>token>>seq>>action>>std::hex>>lo>>hi&&!(in>>tail)&&token==token_&&seq>last_sequence_&&
               lo==identity->identity.handle.lo&&hi==identity->identity.handle.hi){
                command=parse_test_command(action,road_commands);
            }
        }
        driver_vehicle_=driver->vehicle;
        if(!TryAcquireSRWLockExclusive(&lock))return;
        physics.timer_writable=verified_timer_writable_;
        if(physics.identity!=*identity){
            const bool had_identity=manual_target_&&physics.identity.gearbox!=0;
            target_pointer.store(0,std::memory_order_release);physics.identity=*identity;physics.warm=0;physics.timing_proof=0;physics.sample_valid=false;physics.settled=false;physics.engine_proof={};disarm(ManualResult::warmup);
            if(had_identity){armed_=false;test_mode_=false;exit_="different-car";}
        }
        manual_target_=true;
        if(physics.identity.engine!=identity->engine){physics.identity.engine=identity->engine;physics.engine_proof={};++engine_moves_;}
        // A lease expired or physics refused: never silently re-arm.
        if(!physics.active&&hud_.active){armed_=false;test_mode_=false;exit_=manual_result_name(physics.reason);}
        if(!allow&&(physics.active||armed_)){disarm(ManualResult::disabled);armed_=false;test_mode_=false;}
        if((physics.test||test_mode_)&&!test_probe){disarm(ManualResult::disabled);armed_=false;test_mode_=false;}
        if(command){
            last_sequence_=seq;
            if(command==command_disable){armed_=false;test_mode_=false;disarm(ManualResult::disabled);}
            if(command==command_enable&&allow&&!physics.active){armed_=true;test_mode_=true;arm_deadline_=GetTickCount64()+4000;physics.reason=ManualResult::warmup;}
        }
        const auto fresh=GetTickCount64();
        physics.clutch_probe=clutch_probe&&!physics.active&&!armed_;
        physics.driver_speed=driver->speed_mps;
        physics.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;physics.driver_stamp=fresh;
        if(armed_){
            if(fresh>arm_deadline_){armed_=false;disarm(ManualResult::expired);exit_="arming-timed-out";}
            else if(physics.warm>=3&&physics.settled){
                physics.active=true;physics.test=test_mode_;physics.test_deadline=fresh+test_duration_ms;
                physics.target=-1;physics.delta=0;physics.reason=ManualResult::warmup;physics.prediction=0;armed_=false;
            }
        }
        if(!allow||fatal){disarm(ManualResult::disabled);armed_=false;}
        if(physics.active){
            unsigned shift=command?command:(foreground&&!test_probe&&!road_mode_?keys:0u);
            if((shift==command_up||shift==command_down)&&!physics.delta)physics.delta=shift==command_up?1:-1;
        }
        const bool timing_opt=io::present(L"enable-experimental-shift-timing");
        const bool slow=io::present(L"shift-timing-slow"),fast=io::present(L"shift-timing-fast");
        physics.requested_rate=timing_opt&&slow!=fast?(slow?0.5f:1.5f):1.f;
        // The opt-in alone, with neither development rate, is the reference game\'s timing.
        physics.ref_timing=timing_opt&&!slow&&!fast;
        physics.lease=fresh+lease_ms;
        physics.road=road_mode_;
        const bool running=armed_||physics.active;
        // In a road test the runner commands the pedal. In ordinary manual
        // driving the clutch key does, sampled in frame().
        if(road_mode_){
            key_clutch_=false;
            if(physics.active&&clutch_opted&&!fatal){
                if(command==command_clutch_in||command==command_clutch_half){
                    if(install_clutch(identity->image)){
                        road_pedal_=command==command_clutch_in?pedal_floored:pedal_half;
                        pedal_deadline_=fresh+pedal_hold_ms;
                    }
                }else if(command==command_clutch_out||fresh>pedal_deadline_)road_pedal_=0.f;
                pedal.set(road_pedal_,fresh);
            }else {road_pedal_=0.f;pedal.drop();}
        }else {
            road_pedal_=0.f;
            key_clutch_=physics.active&&!test_mode_&&!test_probe&&clutch_opted&&!fatal&&install_clutch(identity->image);
            if(!key_clutch_)pedal.drop();
        }
        {
            // The reference's automatic clutch pulls away until the player first uses the pedal.
            const bool launch_opted=io::present(L"enable-experimental-ref-launch");
            const bool automatic=physics.active&&!test_mode_&&!test_probe&&!pedal_used_&&!fatal;
            if(automatic&&launch_opted&&!clutch_installed)(void)install_clutch(identity->image);
            launch_apply.store(launch_opted);
            launch_engine.store(automatic&&clutch_installed&&physics.engine_proved?physics.identity.engine:0,std::memory_order_release);
        }
        refresh_gears(*driver,*identity);
        target_pointer.store((test_probe||physics.clutch_probe||armed_||physics.active||(installed&&watched_.count(driver->model)))&&!fatal?identity->gearbox:0,std::memory_order_release);
        hud_={allow&&!fatal,physics.active,armed_,physics.engaged,physics.target,physics.first,physics.reverse,physics.rpm,physics.redline,physics.reason};
        hud_.stalled=stalled_;
        hud_.neutral=physics.active&&lever_neutral.load();hud_.refusals=physics.lever.refusals;
        hud_.missing=physics.lever.missing;hud_.gears=physics.gear_count;
        ReleaseSRWLockExclusive(&lock);
        // Natives run outside the lock, so no physics step passes unguarded.
        if(road_mode_){
            if(!running){ai_.release(host_);traffic_.release(host_);road_.end();road_mode_=false;}
            else if(command==command_drive_fast)ai_.drive(host_,driver->vehicle,27.f);
            else if(command==command_drive_slow)ai_.drive(host_,driver->vehicle,10.f);
            else if(command==command_coast)ai_.drive(host_,driver->vehicle,0.f);
        }
        report();
    }catch(...){why_="exception";idle();}
}
void ManualTransmission::shutdown() noexcept {
    auto_writes_ok.store(false,std::memory_order_relaxed);
    target_pointer.store(0,std::memory_order_release);armed_=false;
    // Pinning retains the late-return path. Never indefinitely block the host
    // if a stock physics call is suspended when the loader asks to unload.
    const auto stop=GetTickCount64()+100;
    while(!TryAcquireSRWLockExclusive(&lock)){
        if(GetTickCount64()>=stop){fatal=true;hook_reason="quiesce-timeout-pass-through";return;}Sleep(1);
    }
    physics.identity={};physics.gears_on=false;disarm(ManualResult::disabled);unpatch();ReleaseSRWLockExclusive(&lock);report(true);
}
}



#include "drivetrain_hook.hpp"
#include "call_patch.hpp"
#include "diagnostic_io.hpp"
#include "engine_probe.hpp"
#include <atomic>
#include <bit>
#include <intrin.h>
#include <locale>
#include <sstream>
#include <vector>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
// The title steps a car's drivetrain in two ways. A moving car goes through
// 0x14026f7a0 (preferred VAs): the first pass, the record solver and the second
// pass, all on the car's own engine data, so the whole step runs on the copies.
// A standing car goes through 0x145190540, which calls the same two passes
// (0x14519b420, 0x145198890) and solves in between itself, so there the passes
// are wrapped and the one inertia it asks for (0x145199750) is answered with
// the parts counted in.
constexpr uintptr_t step_rva=0x26f7a0,pass1_rva=0x519b420,pass2_rva=0x5198890,inertia_rva=0x5199750;
constexpr size_t site_count=8;
// The moving step's two callers, the standing step's passes, and the four
// callers of the inertia: the standing step's solve, the second pass, the first
// pass and the record solver.
constexpr std::array<uintptr_t,site_count> site_rva{0x5133c58,0x5eb423e,0x5190ac6,0x5190e2b,0x5190d9c,0x5198bc5,0x519b79b,0x24f9587};
constexpr std::array<uintptr_t,site_count> target_rva{step_rva,step_rva,pass1_rva,pass2_rva,inertia_rva,inertia_rva,inertia_rva,inertia_rva};
constexpr size_t standing_solve_site=4;
// The step takes its context. Pass 1: the context, two figures, a flag and five
// words on the stack. Pass 2: the context and four figures, the last its time.
using Step=void(*)(uintptr_t);
using Pass1=void(*)(uintptr_t,float,float,uint32_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);
using Pass2=void(*)(uintptr_t,float,float,float,float);
using Inertia=float(*)(uintptr_t);
constexpr uint64_t lease_ms=1000,max_rows=72000;
constexpr size_t ring_size=512,slot_count=8;

// Shared with the physics threads. A module owning a reachable stub is pinned
// until the process ends, so these outlive a hot reload.
std::atomic<Step> stock_step{};
std::atomic<Pass1> stock_pass1{};
std::atomic<Pass2> stock_pass2{};
std::atomic<Inertia> stock_inertia{};
std::atomic<uintptr_t> wanted_engine{},wanted_gearbox{};
std::atomic<uint64_t> wanted_until{},wanted_model{};
std::atomic<bool> changing{};
std::atomic<float> car_speed{};
// The build is written into the slot not in use and then switched to.
std::array<DrivetrainBuild,2> build_slot{};
std::atomic<int> build_in_use{-1};
// What the title reads in place of its own while a pass runs. One per pass, so
// a reader still holding an older one finds it whole.
struct Slot {
    alignas(16) std::array<uint8_t,engine_data_size> data{};
    alignas(16) std::array<uint8_t,gearbox_config_size> config{};
    RevRange rev{};
    float wheel{1.f};
};
std::array<Slot,slot_count> slots{};
std::atomic<uint32_t> next_slot{};
// Figures for the status file.
std::atomic<uint64_t> moving_steps{},standing_passes{},inertia_calls{},swaps{},conflicts{};
std::atomic<float> data_stock{},data_used{},friction_stock{},friction_used{},input_stock{},output_stock{},
    slip_stock{},slip_used{},grip_stock{},grip_used{},reflected_stock{},reflected_used{},limit_stock{},limit_used{};
struct Sample {
    uint64_t tick{},model{};
    float dt{},rpm{},throttle{},coupling{},speed{},reflected{},inertia{},limit_rpm{};
    int gear{};
    bool applied{};
};
SRWLOCK lock=SRWLOCK_INIT;
std::array<Sample,ring_size> ring{};
uint64_t head{},tail{};
// Script thread only.
std::array<uintptr_t,site_count> sites{},relays{},targets{};
std::array<bool,site_count> patched{};
void* relay_page{};
bool fatal{};
const char* hook_reason="not-installed";

const Slot* slot_of(uintptr_t data) noexcept {
    const auto base=reinterpret_cast<uintptr_t>(slots.data());
    if(data<base||data>=base+sizeof(slots))return nullptr;
    const Slot& slot=slots[(data-base)/sizeof(Slot)];
    return data==reinterpret_cast<uintptr_t>(slot.data.data())?&slot:nullptr;
}
// Whether this pass or call is on the player's car, and which its parts are.
bool player(uintptr_t context,uintptr_t& engine,uintptr_t& gearbox) noexcept {
    const auto wanted=wanted_engine.load(std::memory_order_acquire),wanted_box=wanted_gearbox.load(std::memory_order_relaxed);
    if(!wanted||!wanted_box||GetTickCount64()>wanted_until.load(std::memory_order_relaxed))return false;
    __try {
        const auto state=*reinterpret_cast<const uintptr_t*>(context+0x10);
        if(!state)return false;
        engine=*reinterpret_cast<const uintptr_t*>(state+0x2a0);
        gearbox=*reinterpret_cast<const uintptr_t*>(state+0x2a8);
        return engine==wanted&&gearbox==wanted_box;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
struct Swap {
    Slot* slot{};
    uintptr_t engine{},gearbox{},data{},config{};
    float stock_limit{},limit{};
};
bool exchange_pointer(uintptr_t at,uintptr_t from,uintptr_t to) noexcept {
    return InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(at),reinterpret_cast<void*>(to),reinterpret_cast<void*>(from))
        ==reinterpret_cast<void*>(from);
}
// The car's own figures, for the status file.
void note_figures(uintptr_t engine,uintptr_t data,uintptr_t config) noexcept {
    const auto f=[](uintptr_t at){return *reinterpret_cast<const float*>(at);};
    data_stock.store(f(data+data_inertia));friction_stock.store(f(data+data_friction));
    input_stock.store(f(config+config_input));output_stock.store(f(config+config_output));
    slip_stock.store(f(config+config_slip));grip_stock.store(f(config+config_grip));
    limit_stock.store(f(engine+0x70));
}
// Puts the car's engine and gearbox on copies with the parts' figures.
Swap enter(uintptr_t engine,uintptr_t gearbox) noexcept {
    Swap s{};
    const int at=build_in_use.load(std::memory_order_acquire);
    __try {
        const auto data=*reinterpret_cast<const uintptr_t*>(engine+0x10),config=*reinterpret_cast<const uintptr_t*>(gearbox+8);
        // Already a copy: a second pass on the same car at once.
        if(!data||!config||slot_of(data))return s;
        note_figures(engine,data,config);
        if(at<0||!changing.load(std::memory_order_relaxed))return s;
        const DrivetrainBuild build=build_slot[size_t(at)];
        Slot& slot=slots[next_slot.fetch_add(1,std::memory_order_relaxed)%slot_count];
        std::memcpy(slot.data.data(),reinterpret_cast<const void*>(data),engine_data_size);
        std::memcpy(slot.config.data(),reinterpret_cast<const void*>(config),gearbox_config_size);
        const float stock=*reinterpret_cast<const float*>(engine+0x70),limit=raised_limit(stock,build.rev_rpm);
        apply_engine_data(slot.data.data(),build,stock>0.f?limit/stock:1.f);
        apply_gearbox_config(slot.config.data(),build);
        data_used.store(copy_read(slot.data.data(),data_inertia));friction_used.store(copy_read(slot.data.data(),data_friction));
        slip_used.store(copy_read(slot.config.data(),config_slip));grip_used.store(copy_read(slot.config.data(),config_grip));
        limit_used.store(limit);
        slot.rev={curve_shift_rad(build.curve_rpm),limit-stock,stock};
        slot.wheel=build.wheel;
        const auto ours_data=reinterpret_cast<uintptr_t>(slot.data.data()),ours_config=reinterpret_cast<uintptr_t>(slot.config.data());
        if(!exchange_pointer(engine+0x10,data,ours_data))return s;
        if(!exchange_pointer(gearbox+8,config,ours_config)){exchange_pointer(engine+0x10,ours_data,data);return s;}
        if(limit!=stock)*reinterpret_cast<float*>(engine+0x70)=limit;
        s={&slot,engine,gearbox,data,config,stock,limit};
        swaps.fetch_add(1,std::memory_order_relaxed);
    }__except(EXCEPTION_EXECUTE_HANDLER){}
    return s;
}
// The title's own again. What it changed meanwhile stays.
void leave(const Swap& s) noexcept {
    if(!s.slot)return;
    __try {
        if(!exchange_pointer(s.engine+0x10,reinterpret_cast<uintptr_t>(s.slot->data.data()),s.data))conflicts.fetch_add(1);
        if(!exchange_pointer(s.gearbox+8,reinterpret_cast<uintptr_t>(s.slot->config.data()),s.config))conflicts.fetch_add(1);
        if(s.limit!=s.stock_limit&&InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(s.engine+0x70),
               std::bit_cast<LONG>(s.stock_limit),std::bit_cast<LONG>(s.limit))!=std::bit_cast<LONG>(s.limit))conflicts.fetch_add(1);
    }__except(EXCEPTION_EXECUTE_HANDLER){conflicts.fetch_add(1);}
}
// What the car's engine does at the end of a step, for the figures.
void record(uintptr_t engine,uintptr_t gearbox,float dt) noexcept {
    Sample r{};
    __try {
        const auto f=[](uintptr_t at){return *reinterpret_cast<const float*>(at);};
        r.throttle=f(engine+0x30);
        const float speed=f(engine+0x34),idle=f(engine+0x74);
        // Sitting still with the engine idling is not worth a row.
        if(!(r.throttle>0.02f||speed>idle*1.1f))return;
        r.rpm=speed*engine_rpm_per_rad;r.coupling=f(gearbox+0x58);r.gear=*reinterpret_cast<const int*>(gearbox+0xc4);
        const auto data=*reinterpret_cast<const uintptr_t*>(engine+0x10);
        r.applied=slot_of(data)!=nullptr;
        r.inertia=data?f(data+data_inertia):0.f;r.limit_rpm=f(engine+0x70)*engine_rpm_per_rad;
    }__except(EXCEPTION_EXECUTE_HANDLER){return;}
    r.tick=GetTickCount64();r.model=wanted_model.load(std::memory_order_relaxed);r.dt=dt;
    r.speed=car_speed.load(std::memory_order_relaxed);r.reflected=reflected_used.load(std::memory_order_relaxed);
    if(!TryAcquireSRWLockExclusive(&lock))return;
    if(head-tail<ring_size){ring[head%ring_size]=r;++head;}
    ReleaseSRWLockExclusive(&lock);
}
// In place of the title's calls, on a physics thread, for every car: anything
// that is not the player's leaves at once.
void step(uintptr_t context) {
    const auto original=stock_step.load(std::memory_order_acquire);
    uintptr_t engine{},gearbox{};
    if(!player(context,engine,gearbox)){original(context);return;}
    moving_steps.fetch_add(1,std::memory_order_relaxed);
    // The step's time, where the title takes it from for the second pass.
    float dt=0.f;
    __try {dt=*reinterpret_cast<const float*>(*reinterpret_cast<const uintptr_t*>(context+8)+0x48);}
    __except(EXCEPTION_EXECUTE_HANDLER){}
    const Swap swap=enter(engine,gearbox);
    __try {original(context);record(engine,gearbox,dt);}
    __finally {leave(swap);}
}
void pass1(uintptr_t context,float first,float other,uint32_t flag,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e) {
    const auto original=stock_pass1.load(std::memory_order_acquire);
    uintptr_t engine{},gearbox{};
    if(!player(context,engine,gearbox)){original(context,first,other,flag,a,b,c,d,e);return;}
    const Swap swap=enter(engine,gearbox);
    __try {original(context,first,other,flag,a,b,c,d,e);}
    __finally {leave(swap);}
}
// Pass 2's last figure is the step's time.
void pass2(uintptr_t context,float a,float b,float c,float dt) {
    const auto original=stock_pass2.load(std::memory_order_acquire);
    uintptr_t engine{},gearbox{};
    if(!player(context,engine,gearbox)){original(context,a,b,c,dt);return;}
    standing_passes.fetch_add(1,std::memory_order_relaxed);
    const Swap swap=enter(engine,gearbox);
    __try {original(context,a,b,c,dt);record(engine,gearbox,dt);}
    __finally {leave(swap);}
}
float inertia(uintptr_t context) {
    const auto original=stock_inertia.load(std::memory_order_acquire);
    const auto from=reinterpret_cast<uintptr_t>(_ReturnAddress());
    const float seen=original(context);
    uintptr_t engine{},gearbox{};
    if(!player(context,engine,gearbox))return seen;
    inertia_calls.fetch_add(1,std::memory_order_relaxed);
    float used=seen;
    __try {
        const auto data=*reinterpret_cast<const uintptr_t*>(engine+0x10);
        const float own_ratio=*reinterpret_cast<const int*>(gearbox+0xd4)>0?*reinterpret_cast<const float*>(gearbox+0x84):1.f;
        const float ratio=own_ratio==0.f?1.f:own_ratio;
        if(const Slot* slot=slot_of(data)){
            used=reflected_with_wheels(seen,copy_read(slot->config.data(),config_input),copy_read(slot->config.data(),config_output),
                                       ratio,slot->wheel);
        }else if(from==sites[standing_solve_site]+5&&changing.load(std::memory_order_relaxed)){
            const int at=build_in_use.load(std::memory_order_acquire);
            const auto config=*reinterpret_cast<const uintptr_t*>(gearbox+8);
            if(at>=0&&data&&config)
                used=reflected_unswapped(seen,*reinterpret_cast<const float*>(config+config_input),
                    *reinterpret_cast<const float*>(config+config_output),ratio,
                    *reinterpret_cast<const float*>(data+data_inertia),build_slot[size_t(at)]);
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){return seen;}
    reflected_stock.store(seen,std::memory_order_relaxed);reflected_used.store(used,std::memory_order_relaxed);
    return used;
}

bool installed() noexcept {return std::any_of(patched.begin(),patched.end(),[](bool p){return p;});}
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char moving[]={0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x40,0x01,0x00,0x00};
    constexpr unsigned char first[]={0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x48,0x01,0x00,0x00};
    constexpr unsigned char second[]={0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x78,0x01,0x00,0x00};
    constexpr unsigned char seen[]={0x56,0x57,0x48,0x83,0xec,0x68,0xc5,0x78,0x29,0x44,0x24,0x50};
    // What is around each call, in site_rva's order.
    constexpr unsigned char step_a_before[]={0x48,0x89,0xf9};
    constexpr unsigned char step_a_after[]={0x8b,0x46,0x6c,0x4c,0x89,0xf9};
    constexpr unsigned char step_b_before[]={0x4c,0x89,0xf1};
    constexpr unsigned char step_b_after[]={0x8b,0x46,0x6c,0x48,0x89,0xf9};
    constexpr unsigned char pass1_before[]={0xc5,0xf9,0x7e,0x44,0x24,0x28,0x41,0x83,0xe1,0x01};
    constexpr unsigned char pass1_after[]={0x48,0x8b,0x7c,0x24,0x70};
    constexpr unsigned char pass2_before[]={0xc5,0xfa,0x11,0x74,0x24,0x20};
    constexpr unsigned char pass2_after[]={0x48,0x8d,0x4c,0x24,0x78};
    constexpr unsigned char solve_before[]={0x48,0x8d,0x4c,0x24,0x78,0xc5,0xf8,0x28,0xf8};
    constexpr unsigned char solve_after[]={0x48,0x8b,0x8b,0x38,0xf2,0xff,0xff};
    constexpr unsigned char inertia_before[]={0x48,0x89,0xf1};
    constexpr unsigned char inertia_after[]={0x48,0x89,0xf9,0xc5,0xf8,0x28,0xc8};
    constexpr unsigned char record_before[]={0x48,0x89,0xd7,0xc5,0xf8,0x28,0xf8};
    constexpr unsigned char record_after[]={0x4c,0x8b,0x67,0x10};
    const auto at=[image](uintptr_t rva,const auto& bytes){return bytes_match(image+rva,bytes,sizeof(bytes));};
    const auto around=[&at](size_t i,const auto& before,const auto& after){
        return at(site_rva[i]-sizeof(before),before)&&at(site_rva[i]+5,after);
    };
    return at(step_rva,moving)&&at(pass1_rva,first)&&at(pass2_rva,second)&&at(inertia_rva,seen)&&
        around(0,step_a_before,step_a_after)&&around(1,step_b_before,step_b_after)&&around(2,pass1_before,pass1_after)&&
        around(3,pass2_before,pass2_after)&&around(4,solve_before,solve_after)&&around(5,inertia_before,inertia_after)&&
        around(6,inertia_before,inertia_after)&&around(7,record_before,record_after);
}
void uninstall() noexcept {
    wanted_until.store(0,std::memory_order_release);wanted_engine.store(0,std::memory_order_release);
    changing.store(false);build_in_use.store(-1,std::memory_order_release);
    bool any=false;
    for(size_t i=0;i<site_count;++i){
        if(!patched[i])continue;
        any=true;bool unclean=false;
        if(retarget_call(sites[i],relays[i],targets[i],unclean))patched[i]=false;
        else fatal=true;
        if(unclean)fatal=true;
    }
    if(fatal&&installed())hook_reason="unpatch-conflict-pass-through";
    else if(any&&!fatal)hook_reason="unpatched";
}
// The relay page: a jmp qword ptr [rip+0] and its address, for each site.
bool prepare(uintptr_t image) noexcept {
    if(!signatures(image)){hook_reason="callsite-signature-mismatch";return false;}
    void* page=near_relay(image+site_rva[0]);
    if(!page){hook_reason="no-rel32-relay";return false;}
    const auto to=[](auto* f){return reinterpret_cast<uint64_t>(f);};
    const std::array<uint64_t,site_count> hooks{to(&step),to(&step),to(&pass1),to(&pass2),to(&inertia),to(&inertia),to(&inertia),to(&inertia)};
    auto* code=static_cast<uint8_t*>(page);
    for(size_t i=0;i<site_count;++i){
        const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
        std::memcpy(code+i*16,jump.data(),jump.size());
        std::memcpy(code+i*16+jump.size(),&hooks[i],8);
    }
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,site_count*16)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&pass1),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="relay-setup-failed";return false;}
    relay_page=page;
    for(size_t i=0;i<site_count;++i){
        sites[i]=image+site_rva[i];targets[i]=image+target_rva[i];relays[i]=reinterpret_cast<uintptr_t>(code+i*16);
    }
    stock_step.store(reinterpret_cast<Step>(image+step_rva),std::memory_order_release);
    stock_pass1.store(reinterpret_cast<Pass1>(image+pass1_rva),std::memory_order_release);
    stock_pass2.store(reinterpret_cast<Pass2>(image+pass2_rva),std::memory_order_release);
    stock_inertia.store(reinterpret_cast<Inertia>(image+inertia_rva),std::memory_order_release);
    return true;
}
// All the calls or none.
bool install(uintptr_t image) noexcept {
    if(fatal){uninstall();return false;}
    if(!relay_page){
        if(!prepare(image)){fatal=true;return false;}
    }else if(sites[0]!=image+site_rva[0]){hook_reason="image-moved";fatal=true;uninstall();return false;}
    for(size_t i=0;i<site_count;++i){
        if(patched[i])continue;
        bool unclean=false;
        patched[i]=retarget_call(sites[i],targets[i],relays[i],unclean);
        if(!patched[i]||unclean){fatal=true;uninstall();hook_reason="callsite-race-or-protection";return false;}
    }
    hook_reason="installed";
    return true;
}
void publish_build(const DrivetrainBuild& build) noexcept {
    const int now=build_in_use.load(std::memory_order_relaxed);
    if(now>=0&&build_slot[size_t(now)]==build)return;
    const int next=now==0?1:0;
    build_slot[size_t(next)]=build;
    build_in_use.store(next,std::memory_order_release);
}
}

bool drivetrain_rev_range(uintptr_t engine,RevRange& out) noexcept {
    if(!engine||engine!=wanted_engine.load(std::memory_order_acquire))return false;
    __try {
        const Slot* slot=slot_of(*reinterpret_cast<const uintptr_t*>(engine+0x10));
        if(!slot)return false;
        out=slot->rev;return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
RevRange drivetrain_rev_in_use() noexcept {
    const int at=build_in_use.load(std::memory_order_acquire);
    if(at<0||!changing.load(std::memory_order_relaxed))return {};
    const DrivetrainBuild& build=build_slot[size_t(at)];
    return {curve_shift_rad(build.curve_rpm),raised_limit(1.f,build.rev_rpm)-1.f,0.f};
}
DrivetrainBuild DrivetrainHook::build_of(uint64_t model) const noexcept {
    const auto found=builds_.find(model);
    DrivetrainBuild build=found!=builds_.end()?found->second:DrivetrainBuild{};
    if(!revs_){build.rev_rpm=0;build.curve_rpm=0;}
    return build;
}
void DrivetrainHook::use(const std::map<uint64_t,DrivetrainBuild>& builds,bool file_ok) noexcept {
    try {
        builds_=builds;file_ok_=file_ok;view_.file_ok=file_ok;
        if(!view_.model||!installed())return;
        const DrivetrainBuild build=build_of(view_.model);
        publish_build(build);
        if(!changes_drivetrain(build))changing.store(false,std::memory_order_relaxed);
        view_.build=build;
    }catch(...){file_ok_=false;}
}
void DrivetrainHook::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,bool record_only,bool change,bool revs) noexcept {
    try {
        DrivetrainView view{};view.file_ok=file_ok_;record_=record_only;revs_=revs;
        std::optional<ManualTarget> car;
        if(driver&&backend){
            car=backend->observe_manual_target(driver->vehicle);
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            view.available=car&&car->engine;
            view.build=build_of(driver->model);
        }
        const bool apply=change&&changes_drivetrain(view.build);
        if(view.available&&(apply||record_only)&&install(car->image)){
            publish_build(view.build);
            changing.store(apply,std::memory_order_relaxed);
            if(!apply){data_used.store(0);friction_used.store(0);slip_used.store(0);grip_used.store(0);limit_used.store(0);}
            car_speed.store(driver->speed_mps,std::memory_order_relaxed);
            wanted_model.store(driver->model,std::memory_order_relaxed);
            wanted_gearbox.store(car->gearbox,std::memory_order_relaxed);
            wanted_until.store(GetTickCount64()+lease_ms,std::memory_order_relaxed);
            wanted_engine.store(car->engine,std::memory_order_release);
            view.applied=apply;
        }else uninstall();
        view.failed=fatal;
        view_=view;
        report();
    }catch(...){uninstall();}
}
void DrivetrainHook::idle() noexcept {
    if(!installed()&&!view_.available)return;
    uninstall();view_={};view_.file_ok=file_ok_;view_.failed=fatal;report(true);
}
void DrivetrainHook::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+250;
        std::vector<Sample> taken;
        AcquireSRWLockExclusive(&lock);
        for(;tail<head;++tail)taken.push_back(ring[tail%ring_size]);
        ReleaseSRWLockExclusive(&lock);
        if(io::present(L"enable-trace-logs")&&!taken.empty()&&rows_<max_rows){
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!header_)rows<<"tick_ms,model,applied,dt,rpm,throttle,gear,coupling,speed_mps,reflected,inertia,limit_rpm\n";
            for(const auto& s:taken)
                rows<<s.tick<<','<<std::hex<<s.model<<std::dec<<','<<int(s.applied)<<','<<s.dt<<','<<s.rpm<<','<<s.throttle<<','
                    <<s.gear<<','<<s.coupling<<','<<s.speed<<','<<s.reflected<<','<<s.inertia<<','<<s.limit_rpm<<'\n';
            if(io::append(dir_/("drivetrain-trace-"+token_+".csv"),rows.str())){header_=true;rows_+=taken.size();}
        }
        std::ostringstream out;out.imbue(std::locale::classic());
        const auto& b=view_.build;
        out<<"schema=motorsport.drivetrain.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason<<"\ninstalled=";
        for(const bool p:patched)out<<p;
        out<<"\nfault="<<fatal<<"\nfile_ok="<<file_ok_<<"\nsetups="<<builds_.size()<<"\nrecord="<<record_<<"\napplied="<<view_.applied
           <<"\nmodel="<<std::hex<<view_.model<<std::dec<<"\nparked="<<view_.parked
           <<"\nbuild=engine:"<<b.engine<<" friction:"<<b.friction<<" wheel:"<<b.wheel<<" shaft:"<<b.shaft<<" capacity:"<<b.capacity
           <<" rev_rpm:"<<b.rev_rpm<<" curve_rpm:"<<b.curve_rpm
           <<"\nmoving_steps="<<moving_steps.load()<<"\nstanding_steps="<<standing_passes.load()<<"\ninertia_calls="<<inertia_calls.load()<<"\nswaps="<<swaps.load()<<"\nconflicts="<<conflicts.load()
           <<"\nengine_inertia="<<data_stock.load()<<';'<<data_used.load()<<"\nfriction="<<friction_stock.load()<<';'<<friction_used.load()
           <<"\ninput_inertia="<<input_stock.load()<<"\noutput_inertia="<<output_stock.load()
           <<"\nclutch_slip="<<slip_stock.load()<<';'<<slip_used.load()<<"\nclutch_grip="<<grip_stock.load()<<';'<<grip_used.load()
           <<"\nreflected="<<reflected_stock.load()<<';'<<reflected_used.load()
           <<"\nlimit_rpm="<<limit_stock.load()*engine_rpm_per_rad<<';'<<limit_used.load()*engine_rpm_per_rad
           <<"\ntrace_rows="<<rows_<<'\n';
        (void)io::replace(dir_/"drivetrain-status.txt",out.str());
    }catch(...){}
}
}

#include "engine_hook.hpp"
#include "aids_hook.hpp"
#include "call_patch.hpp"
#include "diagnostic_io.hpp"
#include "drivetrain_hook.hpp"
#include "engine_audio.hpp"
#include "nitrous_probe.hpp"
#include <atomic>
#include <locale>
#include <sstream>
#include <vector>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
// The torque lookup and its three callers: the first drivetrain pass, the
// engine's torque step, and the throttle worked out for a wanted torque. A
// fourth call, to the torque step itself, gives the pedal and the step's time,
// which a turbo's boost builds by.
constexpr uintptr_t lookup_rva=0x519cf90,inner_rva=0x519cff0,step_rva=0x519c830;
constexpr size_t hooked=engine_sites+1;
constexpr std::array<uintptr_t,hooked> site_rva{0x519b8cf,0x519c8e0,0x519cde2,0x519b86b};
// The torque step: the engine, its state (throttle, speed, ...) and the time.
using TorqueStep=void(*)(uintptr_t engine,float* state,float seconds);
constexpr uint64_t lease_ms=1000,sample_ms=50,sweep_ms=3000;
constexpr uint64_t max_rows=36000;
constexpr size_t ring_size=128;

// Shared with the physics thread. A module owning a reachable stub is pinned
// until the process ends, so these outlive a hot reload.
std::atomic<TorqueLookup> stock{};
std::atomic<TorqueStep> stock_step{};
std::atomic<uintptr_t> wanted_engine{};
std::atomic<uint64_t> wanted_until{},wanted_model{};
std::atomic<bool> wanted_manual{},sweep_wanted{};
// The build is written into the slot not in use and then switched to.
std::array<EngineBuild,2> build_slot{};
std::atomic<int> build_in_use{-1};
// The player's boost state: how far spooled, the pressure and the pedal.
std::atomic<float> spool{},boost_bar{},pedal{};
// What is left in the tank while the reference's nitrous fires on it; below 0 it is not
// firing, and the title's own level stands.
std::atomic<float> burning{-1.f};
std::atomic<uintptr_t> burning_engine{};
struct SiteStats {std::atomic<uint64_t> calls{},manual{},changed{};std::atomic<float> speed{},boost{},torque{},used{};};
std::array<SiteStats,engine_sites> stats{};
SRWLOCK lock=SRWLOCK_INIT;
std::array<EngineSample,ring_size> ring{};
uint64_t head{},tail{};
std::array<uint64_t,engine_sites> last_sample{};
EngineCurve swept{};
EngineFigures swept_figures{};
uint64_t swept_serial{},swept_model{};
// Script thread only.
std::array<uintptr_t,hooked> sites{},relays{},targets{};
std::array<bool,hooked> patched{};
void* relay_page{};
bool fatal{};
const char* hook_reason="not-installed";

// Whether the title's nitrous is firing on this engine's car.
bool firing(uintptr_t engine) noexcept {
    __try {return *reinterpret_cast<const uint8_t*>(engine-nitrous::engine_in_component+nitrous::active_offset)!=0;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Before each of the player's torque steps: the reference's tank lasts its own time. The
// title empties its tank in a few seconds, so while it fires the level follows
// The reference's; refilling is left to the title.
void burn_nitrous(uintptr_t engine,int lasts,float seconds) noexcept {
    if(!lasts||!firing(engine)){burning.store(-1.f,std::memory_order_relaxed);return;}
    const uintptr_t tank=engine-nitrous::engine_in_component;
    __try {
        auto* level=reinterpret_cast<float*>(tank+nitrous::level_offset);
        float left=burning.load(std::memory_order_relaxed);
        if(left<0.f||burning_engine.load(std::memory_order_relaxed)!=engine)left=*level;
        left=nitrous_burn(left,*reinterpret_cast<const float*>(tank+nitrous::capacity_offset),lasts,seconds);
        *level=left;
        burning.store(left,std::memory_order_relaxed);burning_engine.store(engine,std::memory_order_relaxed);
    }__except(EXCEPTION_EXECUTE_HANDLER){burning.store(-1.f,std::memory_order_relaxed);}
}
// The fitted build on the player's engine; the title's figure when the engine
// cannot be read.
float fitted(uintptr_t engine,float speed,float torque) noexcept {
    const int slot=build_in_use.load(std::memory_order_acquire);
    if(slot<0||!std::isfinite(torque))return torque;
    __try {
        const float limit=*reinterpret_cast<const float*>(engine+0x70),idle=*reinterpret_cast<const float*>(engine+0x74);
        const EngineBuild& build=build_slot[size_t(slot)];
        float scale=torque_scale(build,speed,idle,limit,spool.load(std::memory_order_relaxed));
        if(build.nitrous_s&&firing(engine))scale*=nitrous_scale(*reinterpret_cast<const float*>(engine+nitrous::power_offset));
        return torque*scale;
    }__except(EXCEPTION_EXECUTE_HANDLER){return torque;}
}
void publish_build(const EngineBuild* build) noexcept {
    if(!build){build_in_use.store(-1,std::memory_order_release);return;}
    const int next=build_in_use.load(std::memory_order_relaxed)==0?1:0;
    build_slot[size_t(next)]=*build;
    build_in_use.store(next,std::memory_order_release);
}
// Before each of the player's torque steps: the boost follows the pedal.
void follow_pedal(uintptr_t engine,const float* state,float seconds) noexcept {
    if(!engine||engine!=wanted_engine.load(std::memory_order_acquire)||GetTickCount64()>wanted_until.load(std::memory_order_relaxed))return;
    __try {
        const float throttle=state[0],speed=state[1];
        pedal.store(throttle,std::memory_order_relaxed);
        const int slot=build_in_use.load(std::memory_order_acquire);
        burn_nitrous(engine,slot<0?0:build_slot[size_t(slot)].nitrous_s,seconds);
        const float now=slot<0?0.f:spool_step(build_slot[size_t(slot)].forced,spool.load(std::memory_order_relaxed),throttle,seconds);
        spool.store(now,std::memory_order_relaxed);
        boost_bar.store(slot<0?0.f:now*boost_at(build_slot[size_t(slot)].forced,speed*engine_rpm_per_rad),std::memory_order_relaxed);
    }__except(EXCEPTION_EXECUTE_HANDLER){}
}
void torque_step_call(uintptr_t engine,float* state,float seconds) {
    follow_pedal(engine,state,seconds);
    const auto step=stock_step.load(std::memory_order_acquire);
    if(!hearing_engine(engine)){step(engine,state,seconds);return;}
    const float asked=state[0],speed=state[1];
    step(engine,state,seconds);
    hear_engine_step(engine,speed*engine_rpm_per_rad,asked,asked>0.02f&&state[0]==0.f,
                     spool.load(std::memory_order_relaxed),boost_bar.load(std::memory_order_relaxed));
}
float idle_of(uintptr_t engine) noexcept {
    __try {return *reinterpret_cast<const float*>(engine+0x74);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0.f;}
}
// Runs on a physics thread, in place of one of the title's calls.
float observe(uint32_t site,uintptr_t engine,float speed,float boost) {
    const auto original=stock.load(std::memory_order_acquire);
    if(!engine||engine!=wanted_engine.load(std::memory_order_acquire)||
       GetTickCount64()>wanted_until.load(std::memory_order_relaxed))return original(engine,speed,boost);
    const auto now=GetTickCount64();
    // Parts that move the revs: the title's curve is read that much lower down.
    // The first pass asks for the peak's torque (site 0), which only moves.
    RevRange range{};
    const bool moved=drivetrain_rev_range(engine,range)&&range.curve>0.f;
    const float asked=moved&&site!=0?curve_speed(speed,range.curve,idle_of(engine)):speed;
    const float torque=original(engine,asked,boost);
    float used=fitted(engine,moved&&site==0?speed+range.curve:speed,torque);
    // The traction control takes its share of the torque step's figure only:
    // the pedal worked out for a wanted torque would otherwise make it up.
    if(site==1)used*=traction_share();
    const bool manual=wanted_manual.load(std::memory_order_relaxed);
    auto& s=stats[site];
    s.calls.fetch_add(1,std::memory_order_relaxed);
    if(manual)s.manual.fetch_add(1,std::memory_order_relaxed);
    if(used!=torque)s.changed.fetch_add(1,std::memory_order_relaxed);
    s.speed.store(asked,std::memory_order_relaxed);s.boost.store(boost,std::memory_order_relaxed);
    s.torque.store(torque,std::memory_order_relaxed);s.used.store(used,std::memory_order_relaxed);
    if(!TryAcquireSRWLockExclusive(&lock))return used;
    // The sweep calls the title's function alone, so the curve is the car's own.
    // While nitrous fires it would hold that too, so it waits.
    const bool boosted=firing(engine);
    // With the rev limit raised for this pass, the car's own curve still ends
    // at its own.
    if(!boosted&&sweep_wanted.load(std::memory_order_relaxed)&&sweep_curve(original,engine,swept,range.stock_limit)&&read_engine_figures(engine,swept_figures)){
        if(range.stock_limit>0.f)swept_figures.limit=range.stock_limit;
        swept_model=wanted_model.load(std::memory_order_relaxed);++swept_serial;
        sweep_wanted.store(false,std::memory_order_relaxed);
    }
    if(!boosted&&now-last_sample[site]>=sample_ms&&head-tail<ring_size){
        ring[head%ring_size]={now,wanted_model.load(std::memory_order_relaxed),site,asked,boost,torque,manual,used};
        ++head;last_sample[site]=now;
    }
    ReleaseSRWLockExclusive(&lock);
    return used;
}
float pass_call(uintptr_t engine,float speed,float boost) {return observe(0,engine,speed,boost);}
float step_call(uintptr_t engine,float speed,float boost) {return observe(1,engine,speed,boost);}
float throttle_call(uintptr_t engine,float speed,float boost) {return observe(2,engine,speed,boost);}

bool installed() noexcept {return std::any_of(patched.begin(),patched.end(),[](bool p){return p;});}
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char lookup[]={0x48,0x83,0xec,0x58,0xc5,0xf8,0x29,0x74,0x24,0x40,0xc5,0xfa,0x10,0x99,0xc4,0x00};
    constexpr unsigned char inner[]={0x56,0x57,0x48,0x81,0xec,0x98,0x00,0x00,0x00};
    // What loads the arguments before each call.
    constexpr unsigned char pass[]={0xc5,0xfa,0x10,0x8b,0x80,0x00,0x00,0x00,0x48,0x89,0xd9,0xe8};
    constexpr unsigned char step[]={0xc5,0xfa,0x10,0x56,0x14,0x48,0x89,0xf9,0xe8};
    constexpr unsigned char throttle[]={0xc5,0xfa,0x10,0x51,0x44,0x48,0x89,0xce,0xe8};
    constexpr unsigned char stepping[]={0x48,0x89,0xd9,0x4c,0x89,0xf2,0xc5,0x78,0x29,0xfa,0xe8};
    constexpr unsigned char step_function[]={0x56,0x57,0x53,0x48,0x81,0xec,0xb0,0x00,0x00,0x00};
    return bytes_match(image+site_rva[3]-10,stepping,sizeof(stepping))&&bytes_match(image+step_rva,step_function,sizeof(step_function))&&
        bytes_match(image+lookup_rva,lookup,sizeof(lookup))&&bytes_match(image+inner_rva,inner,sizeof(inner))&&
        bytes_match(image+site_rva[0]-11,pass,sizeof(pass))&&bytes_match(image+site_rva[1]-8,step,sizeof(step))&&
        bytes_match(image+site_rva[2]-8,throttle,sizeof(throttle));
}
void uninstall() noexcept {
    wanted_engine.store(0,std::memory_order_release);wanted_until.store(0,std::memory_order_relaxed);
    build_in_use.store(-1,std::memory_order_release);spool.store(0.f);boost_bar.store(0.f);burning.store(-1.f);
    bool any=false;
    for(size_t i=0;i<sites.size();++i){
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
    const std::array<uint64_t,hooked> hooks{reinterpret_cast<uint64_t>(&pass_call),reinterpret_cast<uint64_t>(&step_call),
                                            reinterpret_cast<uint64_t>(&throttle_call),reinterpret_cast<uint64_t>(&torque_step_call)};
    auto* code=static_cast<uint8_t*>(page);
    for(size_t i=0;i<hooks.size();++i){
        const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
        std::memcpy(code+i*16,jump.data(),jump.size());
        std::memcpy(code+i*16+jump.size(),&hooks[i],8);
    }
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,hooked*16)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&observe),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="relay-setup-failed";return false;}
    relay_page=page;
    for(size_t i=0;i<sites.size();++i){
        sites[i]=image+site_rva[i];relays[i]=reinterpret_cast<uintptr_t>(code+i*16);
        targets[i]=image+(i<engine_sites?lookup_rva:step_rva);
    }
    stock.store(reinterpret_cast<TorqueLookup>(image+lookup_rva),std::memory_order_release);
    stock_step.store(reinterpret_cast<TorqueStep>(image+step_rva),std::memory_order_release);
    return true;
}
// All four calls, or the torque step's alone.
bool install(uintptr_t image,bool all) noexcept {
    if(fatal){uninstall();return false;}
    if(!relay_page){
        if(!prepare(image)){fatal=true;return false;}
    }else if(sites[0]!=image+site_rva[0]){hook_reason="image-moved";fatal=true;uninstall();return false;}
    for(size_t i=0;i<sites.size();++i){
        const bool need=all||i==engine_sites;
        if(patched[i]==need)continue;
        bool unclean=false;
        const bool done=need?retarget_call(sites[i],targets[i],relays[i],unclean):retarget_call(sites[i],relays[i],targets[i],unclean);
        if(done)patched[i]=need;
        if(!done||unclean){fatal=true;uninstall();hook_reason="callsite-race-or-protection";return false;}
    }
    hook_reason=all?"installed":"installed-step-only";
    return true;
}
}

float EngineHook::boost_pressure() noexcept {return boost_bar.load(std::memory_order_relaxed);}
void EngineHook::use(const std::map<uint64_t,EngineBuild>& builds,bool file_ok) noexcept {
    try {
        builds_=builds;file_ok_=file_ok;view_.file_ok=file_ok;
        const auto found=builds_.find(model_);
        build_=found!=builds_.end()?found->second:EngineBuild{};
        curve_dirty_=true;
        if(installed())publish_build(change_&&changes_engine(build_)?&build_:nullptr);
    }catch(...){file_ok_=false;}
}
void EngineHook::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,bool manual,bool record,bool change,bool listen,
                      bool traction) noexcept {
    try {
        running_=true;manual_=manual;record_=record;change_=change;
        EngineView view{};view.file_ok=file_ok_;
        std::optional<ManualTarget> car;
        if(driver&&backend){
            car=backend->observe_manual_target(driver->vehicle);
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            view.available=car&&car->engine;
        }
        if(view.available){
            if(driver->model!=model_){
                model_=driver->model;checked_=0;worst_=0.f;curve_dirty_=true;
                for(auto& s:stats){s.calls.store(0);s.manual.store(0);s.changed.store(0);}
                next_sweep_=0;
                const auto found=builds_.find(model_);
                build_=found!=builds_.end()?found->second:EngineBuild{};
            }
            // The same car's engine object may move.
            if(car->engine!=engine_){engine_=car->engine;next_sweep_=0;}
        }
        const bool apply=change&&changes_engine(build_);
        if(view.available&&(record||apply||listen||traction)&&install(car->image,record||apply||traction)){
            const auto now=GetTickCount64();
            wanted_model.store(model_,std::memory_order_relaxed);
            wanted_manual.store(manual,std::memory_order_relaxed);
            if(const int slot=build_in_use.load();apply!=(slot>=0)||(apply&&!(build_slot[size_t(slot)]==build_)))
                publish_build(apply?&build_:nullptr);
            wanted_until.store(now+lease_ms,std::memory_order_relaxed);
            wanted_engine.store(engine_,std::memory_order_release);
            // Again from time to time: damage and modifications change it.
            if((record||apply)&&now>=next_sweep_){next_sweep_=now+sweep_ms;sweep_wanted.store(true,std::memory_order_relaxed);}
            view.applied=apply;
        }else {uninstall();engine_=0;}
        view.failed=fatal;
        drain();
        if(serial_&&curve_model_==view.model){
            view.stock_hp=kw_to_hp(curve_peaks(curve_).power_kw);
            const auto revs=drivetrain_rev_in_use();
            view.fitted_hp=kw_to_hp(curve_peaks(scaled_curve(curve_,build_,revs.curve,revs.limit)).power_kw);
        }
        float capacity{};
        view.tank=view.available&&car->engine>nitrous::engine_in_component&&
            TopSpeedBackend::copy(car->engine-nitrous::engine_in_component+nitrous::capacity_offset,&capacity,sizeof(capacity))&&capacity>0.f;
        view_=view;
        write_curve_file();
        report();
    }catch(...){uninstall();}
}
void EngineHook::idle() noexcept {
    if(!running_&&!installed())return;
    uninstall();engine_=0;running_=false;view_={};view_.file_ok=file_ok_;view_.failed=fatal;
    drain();report(true);
}
void EngineHook::drain() noexcept {
    try {
        std::vector<EngineSample> taken;
        uint64_t serial{},model{};EngineCurve curve{};EngineFigures figures{};
        AcquireSRWLockExclusive(&lock);
        for(;tail<head;++tail)taken.push_back(ring[tail%ring_size]);
        serial=swept_serial;
        if(serial!=serial_){curve=swept;figures=swept_figures;model=swept_model;}
        ReleaseSRWLockExclusive(&lock);
        if(serial!=serial_){
            if(!serial_||model!=curve_model_||!(curve==curve_))curve_dirty_=true;
            serial_=serial;curve_=curve;figures_=figures;curve_model_=model;
        }
        if(serial_)for(const auto& s:taken){
            if(s.model!=curve_model_)continue;
            if(const float off=curve_error(curve_,figures_,s);off>=0.f){++checked_;worst_=std::max(worst_,off);}
        }
        if(io::present(L"enable-trace-logs")&&record_&&!taken.empty()&&rows_<max_rows){
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!header_)rows<<engine_trace_header();
            for(const auto& s:taken)engine_trace_row(rows,s);
            if(io::append(dir_/("engine-trace-"+token_+".csv"),rows.str())){header_=true;rows_+=taken.size();}
        }
    }catch(...){}
}
void EngineHook::write_curve_file() noexcept {
    try {
        if(!curve_dirty_||!serial_||curve_model_!=model_)return;
        std::ostringstream out;out.imbue(std::locale::classic());
        const auto revs=drivetrain_rev_in_use();
        write_curve(out,curve_,scaled_curve(curve_,change_?build_:EngineBuild{},revs.curve,revs.limit));
        std::ostringstream name;name<<"engine-curve-"<<std::hex<<curve_model_<<".csv";
        if(io::replace(dir_/name.str(),out.str()))curve_dirty_=false;
    }catch(...){}
}
void EngineHook::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+250;
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.engine.v2\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason<<"\ninstalled=";
        for(const bool p:patched)out<<p;
        out<<"\nfault="<<fatal<<"\nengine_found="<<view_.available<<"\nmanual="<<manual_<<"\nrecord="<<record_<<"\nchange="<<change_
           <<"\nmodel="<<std::hex<<model_<<std::dec<<"\nbuilds="<<builds_.size()
           <<"\nbuild=low:"<<build_.torque.low<<" mid:"<<build_.torque.mid<<" high:"<<build_.torque.high<<" limiter:"<<build_.limiter
           <<"\nforced="<<(build_.forced.fitted?build_.forced.charger?"supercharger":"turbo":"none")
           <<" low:"<<build_.forced.torque.low<<" mid:"<<build_.forced.torque.mid<<" high:"<<build_.forced.torque.high<<" boost:"<<build_.forced.boost
           <<"\nspool="<<spool.load()<<"\nboost_bar="<<boost_bar.load()<<"\npedal="<<pedal.load()
           <<"\nnitrous_s="<<build_.nitrous_s<<"\nadditive="<<build_.additive<<"\ntank="<<view_.tank<<"\nburning="<<burning.load()<<'\n';
        for(int i=0;i<engine_sites;++i){
            const auto& s=stats[size_t(i)];
            out<<engine_site_names[size_t(i)]<<"=calls:"<<s.calls.load()<<" in_manual:"<<s.manual.load()<<" changed:"<<s.changed.load()
               <<" rpm:"<<s.speed.load()*engine_rpm_per_rad<<" boost:"<<s.boost.load()<<" torque_nm:"<<s.torque.load()<<" used_nm:"<<s.used.load()<<'\n';
        }
        const auto revs=drivetrain_rev_in_use();
        const auto peaks=curve_peaks(curve_),fit=curve_peaks(scaled_curve(curve_,change_?build_:EngineBuild{},revs.curve,revs.limit));
        out<<"curve_model="<<std::hex<<curve_model_<<std::dec<<"\ncurve_sweeps="<<serial_
           <<"\nidle_rpm="<<curve_.idle*engine_rpm_per_rad<<"\nlimit_rpm="<<curve_.limit*engine_rpm_per_rad
           <<"\npeak_torque_nm="<<peaks.torque_nm<<"\npeak_torque_rpm="<<peaks.torque_rpm
           <<"\npeak_power_hp="<<kw_to_hp(peaks.power_kw)<<"\npeak_power_kw="<<peaks.power_kw<<"\npeak_power_rpm="<<peaks.power_rpm
           <<"\nfitted_torque_nm="<<fit.torque_nm<<"\nfitted_power_hp="<<kw_to_hp(fit.power_kw)
           <<"\ncut="<<figures_.cut<<"\npower_mod="<<figures_.power_mod<<"\nadded_nm="<<figures_.added<<"\nreduce="<<figures_.reduce_a<<';'<<figures_.reduce_b
           <<"\ndamage="<<figures_.damage<<"\ngain="<<figures_.gain_off<<';'<<figures_.gain_full<<"\nfriction="<<figures_.friction
           <<"\ncurve_scale="<<figures_.scale<<"\nboost_rate="<<figures_.boost_rate
           <<"\ncalls_checked="<<checked_<<"\nworst_off_curve="<<worst_<<"\ntrace_rows="<<rows_<<'\n';
        (void)io::replace(dir_/"engine-status.txt",out.str());
    }catch(...){}
}
}

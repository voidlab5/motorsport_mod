#include "tyre_hook.hpp"
#include "aids_hook.hpp"
#include "tyre_step.hpp"
#include "call_patch.hpp"
#include "diagnostic_io.hpp"
#include <algorithm>
#include <atomic>
#include <intrin.h>
#include <locale>
#include <sstream>
#include <vector>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
// The title's grip routine (0x144ea9e50) and its only two calls: from the
// wheel solver's tyre force (0x144ea9610) and from the second drivetrain pass
// (0x145199430).
constexpr uintptr_t grip_rva=0x4ea9e50;
constexpr std::array<uintptr_t,2> site_rva{0x4ea9757,0x51994d4};
// The tyre (rcx), load over resting load (xmm1), two flags (r8b, r9b), three
// more figures, the surface's two factors, and where to put the two peak and
// the two sliding figures.
using Grip=void(*)(uintptr_t tyre,float load,uint32_t flag_a,uint32_t flag_b,float steer,float pedal,float slide_override,
                   const float* surface,float* peak,float* slide);
constexpr uint64_t lease_ms=1000,sample_ms=100;
constexpr uint64_t max_rows=36000;
constexpr size_t ring_size=64;

// Shared with the physics threads. A module owning a reachable stub is pinned
// until the process ends, so these outlive a hot reload.
std::atomic<Grip> stock{};
std::array<std::atomic<uintptr_t>,max_tyres> wanted_tyres{};
std::atomic<uint32_t> wanted_grades{};
std::atomic<uint64_t> wanted_until{};
struct AxleStats {
    // `solver` is the share of `calls` that came from the wheel solver; the
    // rest came from the second drivetrain pass.
    std::atomic<uint64_t> calls{},solver{},replaced{};
    std::atomic<float> load{},factor{},own_a{},own_b{},peak_a{},peak_b{},slide_a{},slide_b{};
};
std::array<AxleStats,2> stats{};
SRWLOCK lock=SRWLOCK_INIT;
std::array<TyreSample,ring_size> ring{};
uint64_t head{},tail{};
std::array<uint64_t,2> last_sample{};
// Set by the script thread before either call is patched. One entry per call
// site; the rest below is the script thread's alone.
std::array<uintptr_t,2> sites{},relays{};
std::array<bool,2> patched{};
uintptr_t target{};
void* relay_page{};
bool fatal{};
const char* hook_reason="not-installed";

// In place of the title's call. Runs on a physics thread, for every wheel of
// every car, so anything that is not the player's leaves at once.
void grip(uintptr_t tyre,float load,uint32_t flag_a,uint32_t flag_b,float steer,float pedal,float slide_override,
          const float* surface,float* peak,float* slide) {
    const auto original=stock.load(std::memory_order_acquire);
    original(tyre,load,flag_a,flag_b,steer,pedal,slide_override,surface,peak,slide);
    const int axle=tyre_axle(wanted_tyres,tyre);
    if(axle<0)return;
    const auto now=GetTickCount64();
    if(now>wanted_until.load(std::memory_order_relaxed))return;
    const auto setup=unpack_tyres(wanted_grades.load(std::memory_order_acquire));
    const int wanted=axle?setup.rear:setup.front;
    TyreApplied done{};
    if(!tyre_apply(tyre,wanted,peak,slide,done))return;
    // A worn tyre gives that much less, on its grade or the car's own.
    if(const float worn=tyre_wear_grip(tyre);worn<1.f){
        for(int i=0;i<2;++i){peak[i]*=worn;slide[i]*=worn;}
        done.peak_a=peak[0];done.peak_b=peak[1];done.slide_a=slide[0];done.slide_b=slide[1];
    }
    const bool solver=reinterpret_cast<uintptr_t>(_ReturnAddress())==sites[0]+5;
    auto& s=stats[size_t(axle)];
    s.calls.fetch_add(1,std::memory_order_relaxed);
    if(solver)s.solver.fetch_add(1,std::memory_order_relaxed);
    if(done.replaced)s.replaced.fetch_add(1,std::memory_order_relaxed);
    s.load.store(load,std::memory_order_relaxed);s.factor.store(done.factor,std::memory_order_relaxed);
    s.own_a.store(done.own_a,std::memory_order_relaxed);s.own_b.store(done.own_b,std::memory_order_relaxed);
    s.peak_a.store(done.peak_a,std::memory_order_relaxed);s.peak_b.store(done.peak_b,std::memory_order_relaxed);
    s.slide_a.store(done.slide_a,std::memory_order_relaxed);s.slide_b.store(done.slide_b,std::memory_order_relaxed);
    if(!TryAcquireSRWLockExclusive(&lock))return;
    if(now-last_sample[size_t(axle)]>=sample_ms&&head-tail<ring_size){
        ring[head%ring_size]={now,axle,wanted,solver,load,done};
        ++head;last_sample[size_t(axle)]=now;
    }
    ReleaseSRWLockExclusive(&lock);
}
bool installed() noexcept {return patched[0]||patched[1];}
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char solver_before[]={0xc5,0xfa,0x11,0x44,0x24,0x30,0xc5,0x7a,0x11,0x44,0x24,0x20,0xe8};
    constexpr unsigned char solver_after[]={0xc4,0xc1,0x7a,0x10,0x8f,0x9c,0x00,0x00,0x00};
    constexpr unsigned char pass_before[]={0xc5,0xfa,0x11,0x54,0x24,0x28,0xc5,0xfa,0x11,0x5c,0x24,0x20,0xe8};
    constexpr unsigned char pass_after[]={0xc5,0xf8,0x28,0x74,0x24,0x60};
    constexpr unsigned char function[]={0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x68,0xc5,0x78,0x29,0x4c,0x24,0x50,0xc5,0x78};
    // Where the routine takes the figures a grade stands in for, and where it
    // writes the two pairs.
    constexpr unsigned char data[]={0x48,0x8b,0x79,0x08,0x48,0x8b,0x51,0x10};
    constexpr unsigned char axis[]={0xc5,0xfb,0x10,0x5f,0x18,0xc5,0xfb,0x10,0x66,0x28};
    constexpr unsigned char swap[]={0xc5,0xd8,0x59,0xdb,0xc5,0xe0,0xc6,0xdb,0xe1};
    constexpr unsigned char factors[]={0xc5,0xb2,0x59,0x4e,0x20,0xc5,0xfa,0x59,0x86,0x00,0x01,0x00,0x00};
    constexpr unsigned char pairs[]={0xc5,0xf8,0x13,0x0a,0xc5,0xf8,0x13,0x01};
    const auto at=[image](uintptr_t rva,const auto& bytes){return bytes_match(image+rva,bytes,sizeof(bytes));};
    return at(site_rva[0]-12,solver_before)&&at(site_rva[0]+5,solver_after)&&
        at(site_rva[1]-12,pass_before)&&at(site_rva[1]+5,pass_after)&&at(grip_rva,function)&&
        at(grip_rva+0x31,data)&&at(grip_rva+0x110,axis)&&at(grip_rva+0x12d,swap)&&at(grip_rva+0x153,factors)&&
        at(grip_rva+0x180,pairs);
}
void uninstall() noexcept {
    wanted_until.store(0,std::memory_order_release);
    for(auto& slot:wanted_tyres)slot.store(0,std::memory_order_relaxed);
    bool any=false;
    for(size_t i=0;i<sites.size();++i){
        if(!patched[i])continue;
        any=true;bool unclean=false;
        if(retarget_call(sites[i],relays[i],target,unclean))patched[i]=false;
        else fatal=true;
        if(unclean)fatal=true;
    }
    if(fatal&&installed())hook_reason="unpatch-conflict-pass-through";
    else if(any&&!fatal)hook_reason="unpatched";
}
// The relay page: a jmp qword ptr [rip+0] and its address.
bool prepare(uintptr_t image) noexcept {
    if(!signatures(image)){hook_reason="callsite-signature-mismatch";return false;}
    void* page=near_relay(image+site_rva[0]);
    if(!page){hook_reason="no-rel32-relay";return false;}
    const auto hook=reinterpret_cast<uint64_t>(&grip);
    auto* code=static_cast<uint8_t*>(page);
    const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
    std::memcpy(code,jump.data(),jump.size());
    std::memcpy(code+jump.size(),&hook,8);
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,32)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&grip),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="relay-setup-failed";return false;}
    relay_page=page;target=image+grip_rva;
    for(size_t i=0;i<sites.size();++i){sites[i]=image+site_rva[i];relays[i]=reinterpret_cast<uintptr_t>(code);}
    stock.store(reinterpret_cast<Grip>(target),std::memory_order_release);
    return true;
}
// Both calls or neither: the two passes must see the same grip.
bool install(uintptr_t image) noexcept {
    if(fatal){uninstall();return false;}
    if(!relay_page){
        if(!prepare(image)){fatal=true;return false;}
    }else if(sites[0]!=image+site_rva[0]){hook_reason="image-moved";fatal=true;uninstall();return false;}
    for(size_t i=0;i<sites.size();++i){
        if(patched[i])continue;
        bool unclean=false;
        patched[i]=retarget_call(sites[i],target,relays[i],unclean);
        if(!patched[i]||unclean){fatal=true;uninstall();hook_reason="callsite-race-or-protection";return false;}
    }
    hook_reason="installed";
    return true;
}
void publish(const TyreSet& set,const TyreSetup& setup) noexcept {
    for(size_t i=0;i<wanted_tyres.size();++i)
        wanted_tyres[i].store(int(i)<set.count&&set.tyre[i]?set.tyre[i]|uintptr_t(set.front[i]?1:0):0,std::memory_order_relaxed);
    wanted_grades.store(pack_tyres(setup),std::memory_order_release);
    wanted_until.store(GetTickCount64()+lease_ms,std::memory_order_release);
}
}

bool Tyres::wants_tick() const noexcept {
    return std::any_of(book_.begin(),book_.end(),[](const auto& entry){return any_grade(entry.second);});
}
void Tyres::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,bool wear) noexcept {
    try {
        TyreView view{};view.file_ok=file_ok_;
        std::optional<TyreSet> set;
        if(driver&&backend){
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            set=backend->observe_tyres(driver->vehicle);
            if(set){view.available=true;view.own_front=set->own_front;view.own_rear=set->own_rear;view.long_front=set->long_front;view.long_rear=set->long_rear;view.brake_force=set->brake_force;}
            if(const auto saved=book_.find(driver->model);saved!=book_.end())view.setup=saved->second;
        }
        if(view.available&&(any_grade(view.setup)||wear)&&install(set->image)){
            publish(*set,view.setup);
            view.applied=true;
        }else uninstall();
        view.failed=fatal;
        view_=view;wheels_=set?set->count:0;
        report();
    }catch(...){uninstall();}
}
void Tyres::idle() noexcept {
    if(!installed()&&!view_.available)return;
    uninstall();view_={};view_.file_ok=file_ok_;view_.failed=fatal;wheels_=0;report(true);
}
void Tyres::use(const TyreBook& book,bool file_ok) noexcept {
    try {
        book_=book;file_ok_=file_ok;view_.file_ok=file_ok;
        if(!view_.model)return;
        const auto saved=book_.find(view_.model);
        view_.setup=saved!=book_.end()?saved->second:TyreSetup{};
        if(!any_grade(view_.setup))view_.applied=false;
        if(installed())wanted_grades.store(pack_tyres(view_.setup),std::memory_order_release);
    }catch(...){file_ok_=false;}
}
void Tyres::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+250;
        std::vector<TyreSample> taken;
        AcquireSRWLockExclusive(&lock);
        for(;tail<head;++tail)taken.push_back(ring[tail%ring_size]);
        ReleaseSRWLockExclusive(&lock);
        if(io::present(L"enable-trace-logs")&&!taken.empty()&&rows_<max_rows){
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!header_)rows<<tyre_trace_header();
            for(const auto& s:taken)tyre_trace_row(rows,s);
            if(io::append(dir_/("tyre-trace-"+token_+".csv"),rows.str())){header_=true;rows_+=taken.size();}
        }
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.tyres.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason
           <<"\ninstalled="<<patched[0]<<';'<<patched[1]<<"\nfault="<<fatal<<"\nfile_ok="<<file_ok_<<"\nsetups="<<book_.size()
           <<"\nmodel="<<std::hex<<view_.model<<std::dec<<"\nparked="<<view_.parked<<"\nwheels="<<wheels_
           <<"\nown_cornering="<<view_.own_front<<';'<<view_.own_rear<<"\nown_longitudinal="<<view_.long_front<<';'<<view_.long_rear<<"\nbrake_force="<<view_.brake_force<<'\n';
        for(int axle=0;axle<2;++axle){
            const int grade=axle?view_.setup.rear:view_.setup.front;
            const auto& s=stats[size_t(axle)];
            out<<(axle?"rear":"front")<<"=grade:"<<grade<<" level:"<<tyre_grade_table[size_t(grade)].level
               <<" calls:"<<s.calls.load()<<" solver:"<<s.solver.load()<<" replaced:"<<s.replaced.load()<<" load:"<<s.load.load()<<" factor:"<<s.factor.load()
               <<" own:"<<s.own_a.load()<<'/'<<s.own_b.load()<<" peak:"<<s.peak_a.load()<<'/'<<s.peak_b.load()
               <<" slide:"<<s.slide_a.load()<<'/'<<s.slide_b.load()<<'\n';
        }
        out<<"trace_rows="<<rows_<<'\n';
        (void)io::replace(dir_/"tyre-status.txt",out.str());
    }catch(...){}
}
}

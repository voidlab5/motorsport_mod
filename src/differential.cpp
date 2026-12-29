#include "differential_hook.hpp"
#include "call_patch.hpp"
#include "differential_step.hpp"
#include "diagnostic_io.hpp"
#include <algorithm>
#include <atomic>
#include <locale>
#include <sstream>
#include <vector>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
// The title's per-axle torque limit (0x1452d81c0) and the two calls to it that
// matter for one axle: from its coupling (0x1452d7d10) and from its check of a
// locked axle (0x1404e2a60). And the gear direction reader it shares with the
// wheel solver (0x144ec73e0).
constexpr uintptr_t limit_rva=0x52d81c0,direction_rva=0x4ec73e0;
constexpr std::array<uintptr_t,2> site_rva{0x52d7d86,0x4e2a8e};
// ctx (rcx), the torque reaching the axle as the wheels see it (xmm1), the axle
// (r8d: 0 front, 1 rear, 2 centre) and where to put the limit (r9).
using Limit=void(*)(uintptr_t ctx,float drive,uint32_t axle,float* out);
constexpr uint64_t lease_ms=1000,sample_ms=100;
constexpr uint64_t max_rows=36000;
constexpr size_t ring_size=64;

// Shared with the physics thread. A module owning a reachable stub is pinned
// until the process ends, so these outlive a hot reload.
std::atomic<Limit> stock{};
std::atomic<uintptr_t> wanted_gearbox{};
std::atomic<uint64_t> wanted_setup{},wanted_until{};
struct AxleStats {std::atomic<uint64_t> calls{},replaced{},released{};std::atomic<float> drive{},own{},used{};};
std::array<AxleStats,2> stats{};
SRWLOCK lock=SRWLOCK_INIT;
std::array<DiffSample,ring_size> ring{};
uint64_t head{},tail{};
std::array<uint64_t,2> last_sample{};
// Script thread only. One entry per call site.
std::array<uintptr_t,2> sites{},relays{};
std::array<bool,2> patched{};
uintptr_t target{};
void* relay_page{};
bool fatal{};
const char* hook_reason="not-installed";

// In place of the title's call. Runs on a physics thread.
void limit(uintptr_t ctx,float drive,uint32_t axle,float* out) {
    const auto original=stock.load(std::memory_order_acquire);
    original(ctx,drive,axle,out);
    if(axle>1)return;
    const auto gearbox=wanted_gearbox.load(std::memory_order_acquire);
    const auto now=GetTickCount64();
    if(!gearbox||now>wanted_until.load(std::memory_order_relaxed))return;
    DiffApplied done{};
    if(!diff_apply(ctx,gearbox,unpack_setup(wanted_setup.load(std::memory_order_acquire)),drive,axle,out,done))return;
    auto& s=stats[axle];
    s.calls.fetch_add(1,std::memory_order_relaxed);
    if(done.custom)s.replaced.fetch_add(1,std::memory_order_relaxed);
    s.drive.store(done.torque,std::memory_order_relaxed);s.own.store(done.own,std::memory_order_relaxed);s.used.store(done.used,std::memory_order_relaxed);
    if(!TryAcquireSRWLockExclusive(&lock))return;
    if(now-last_sample[axle]>=sample_ms&&head-tail<ring_size){
        auto& slot=ring[head%ring_size];slot={};
        slot.tick=now;slot.axle=axle;slot.direction=done.call.direction;slot.input=done.torque;slot.native=done.own;slot.used=done.used;
        if(diff_axle_read(done.call.state,axle,slot)){++head;last_sample[axle]=now;}
    }
    ReleaseSRWLockExclusive(&lock);
}
// In place of the call in the title's check of a locked axle.
void release(uintptr_t ctx,float drive,uint32_t axle,float* out) {
    const auto original=stock.load(std::memory_order_acquire);
    original(ctx,drive,axle,out);
    if(axle>1)return;
    const auto gearbox=wanted_gearbox.load(std::memory_order_acquire);
    if(!gearbox||GetTickCount64()>wanted_until.load(std::memory_order_relaxed))return;
    if(diff_release(ctx,gearbox,unpack_setup(wanted_setup.load(std::memory_order_acquire)),axle,out))
        stats[axle].released.fetch_add(1,std::memory_order_relaxed);
}
bool installed() noexcept {return patched[0]||patched[1];}
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char before_call[]={0xc5,0xfa,0x10,0x0e,0x4c,0x8d,0x4c,0x24,0x2c,0xe8};
    constexpr unsigned char function[]={0x56,0x57,0x53,0x48,0x83,0xec,0x70,0xc5,0xf8,0x29,0x7c,0x24,0x60,0xc5,0xf8,0x29};
    constexpr unsigned char direction[]={0x48,0x85,0xc9,0x74,0x11,0x83,0xb9,0xd4,0x00,0x00,0x00,0x00,0x7e,0x08,0xc5,0xfa,0x10,0x81,0x84,0x00,0x00,0x00};
    // The locked axle's check: its call, then the comparison and the unlock.
    constexpr unsigned char before_release[]={0x41,0x89,0xd0,0xc5,0xfa,0x10,0x0f,0xe8};
    constexpr unsigned char unlock[]={0xc5,0xf8,0x54,0xe3,0xc5,0xf8,0x2e,0xe2,0x77,0x0a,0xc5,0xf0,0x54,0xdb,0xc5,0xf8,0x2e,0xda,0x76,0x04,0xc6,0x47,0x30,0x00};
    return bytes_match(image+site_rva[0]-9,before_call,sizeof(before_call))&&bytes_match(image+limit_rva,function,sizeof(function))&&
        bytes_match(image+direction_rva+8,direction,sizeof(direction))&&
        bytes_match(image+site_rva[1]-7,before_release,sizeof(before_release))&&bytes_match(image+site_rva[1]+28,unlock,sizeof(unlock));
}
void uninstall() noexcept {
    wanted_gearbox.store(0,std::memory_order_release);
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
// The relay page: a jmp qword ptr [rip+0] and its address, for each hook.
bool prepare(uintptr_t image) noexcept {
    if(!signatures(image)){hook_reason="callsite-signature-mismatch";return false;}
    void* page=near_relay(image+site_rva[0]);
    if(!page){hook_reason="no-rel32-relay";return false;}
    const std::array<uint64_t,2> hooks{reinterpret_cast<uint64_t>(&limit),reinterpret_cast<uint64_t>(&release)};
    auto* code=static_cast<uint8_t*>(page);
    for(size_t i=0;i<hooks.size();++i){
        const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
        std::memcpy(code+i*16,jump.data(),jump.size());
        std::memcpy(code+i*16+jump.size(),&hooks[i],8);
    }
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,32)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&limit),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="relay-setup-failed";return false;}
    relay_page=page;target=image+limit_rva;
    for(size_t i=0;i<sites.size();++i){sites[i]=image+site_rva[i];relays[i]=reinterpret_cast<uintptr_t>(code+i*16);}
    stock.store(reinterpret_cast<Limit>(target),std::memory_order_release);
    return true;
}
// Both calls or neither.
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
}

bool Differential::wants_tick() const noexcept {
    return std::any_of(book_.begin(),book_.end(),[](const auto& entry){return any_custom(entry.second);});
}
void Differential::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend) noexcept {
    try {
        DiffView view{};view.file_ok=file_ok_;
        std::optional<ManualTarget> gears;
        if(driver&&backend){
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            gears=backend->observe_manual_target(driver->vehicle);
            const auto driven=backend->observe_driven(driver->vehicle);
            if(gears&&driven){view.available=true;view.front_driven=driven->front;view.rear_driven=driven->rear;}
            if(const auto saved=book_.find(driver->model);saved!=book_.end())view.setup=saved->second;
        }
        if(view.available&&any_custom(view.setup)&&install(gears->image)){
            wanted_setup.store(pack_setup(view.setup),std::memory_order_release);
            wanted_until.store(GetTickCount64()+lease_ms,std::memory_order_relaxed);
            wanted_gearbox.store(gears->gearbox,std::memory_order_release);
            view.applied=true;
        }else uninstall();
        view.failed=fatal;
        view_=view;
        report();
    }catch(...){uninstall();}
}
void Differential::idle() noexcept {
    if(!installed()&&!view_.available)return;
    uninstall();view_={};view_.file_ok=file_ok_;view_.failed=fatal;report(true);
}
void Differential::use(const DiffBook& book,bool file_ok) noexcept {
    try {
        book_=book;file_ok_=file_ok;view_.file_ok=file_ok;
        if(!view_.model)return;
        const auto saved=book_.find(view_.model);
        view_.setup=saved!=book_.end()?saved->second:DiffSetup{};
        if(!any_custom(view_.setup))view_.applied=false;
        if(installed())wanted_setup.store(pack_setup(view_.setup),std::memory_order_release);
    }catch(...){file_ok_=false;}
}
void Differential::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+250;
        std::vector<DiffSample> taken;
        AcquireSRWLockExclusive(&lock);
        for(;tail<head;++tail)taken.push_back(ring[tail%ring_size]);
        ReleaseSRWLockExclusive(&lock);
        if(io::present(L"enable-trace-logs")&&!taken.empty()&&rows_<max_rows){
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!header_)rows<<diff_trace_header();
            for(const auto& s:taken)diff_trace_row(rows,s);
            if(io::append(dir_/("diff-trace-"+token_+".csv"),rows.str())){header_=true;rows_+=taken.size();}
        }
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.diff.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason
           <<"\ninstalled="<<patched[0]<<';'<<patched[1]<<"\nfault="<<fatal<<"\nfile_ok="<<file_ok_<<"\nsetups="<<book_.size()
           <<"\nmodel="<<std::hex<<view_.model<<std::dec<<"\nparked="<<view_.parked<<"\ndriven="<<view_.front_driven<<';'<<view_.rear_driven<<'\n';
        for(int axle=0;axle<2;++axle){
            const auto& a=axle?view_.setup.rear:view_.setup.front;
            const auto& s=stats[size_t(axle)];
            out<<(axle?"rear":"front")<<"=custom:"<<a.custom<<" initial:"<<a.initial<<" accel:"<<a.accel<<" brake:"<<a.brake
               <<" calls:"<<s.calls.load()<<" replaced:"<<s.replaced.load()<<" released:"<<s.released.load()<<" drive_nm:"<<s.drive.load()<<" own_nm:"<<s.own.load()<<" used_nm:"<<s.used.load()<<'\n';
        }
        out<<"trace_rows="<<rows_<<'\n';
        (void)io::replace(dir_/"diff-status.txt",out.str());
    }catch(...){}
}
}

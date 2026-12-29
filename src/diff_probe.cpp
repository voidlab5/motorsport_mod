#include "diff_probe_hook.hpp"
#include "call_patch.hpp"
#include "diagnostic_io.hpp"
#include <atomic>
#include <locale>
#include <sstream>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
// The two calls to the per-wheel loop: in the physics step 0x14026f7a0 (path 0)
// and in the second step 0x145190540 (path 1).
constexpr uintptr_t loop_rva=0x5192470;
constexpr std::array<uintptr_t,2> site_rva{0x26fb13,0x5190b39};
constexpr size_t ring_size=32;

// As in manual_transmission.cpp: the physics step never waits on the lock,
// and a module owning a reachable stub is pinned until the process ends.
SRWLOCK lock=SRWLOCK_INIT;
std::array<ProbeSample,ring_size> ring{};
uint64_t head{},tail{};
std::array<ProbeSampler,2> samplers{};
std::atomic<uintptr_t> wanted_wheel{},wanted_component{},wanted_gearbox{};
std::atomic<uint64_t> wanted_model{};
std::atomic<float> car_speed{};
struct PathCounts { std::atomic<uint64_t> calls{},wheel{},component{},gearbox{}; };
std::array<PathCounts,2> counts{};
std::atomic<uint64_t> read_failures{},dropped{};
struct Site { uintptr_t at{};void* stub{};uint64_t original{},patched{};bool installed{}; };
std::array<Site,2> sites{};
std::atomic<bool> fatal{};
const char* hook_reason="not-installed";

// Runs on a physics thread, inside the stub. Reads only.
void observe(uintptr_t ctx,uintptr_t entry_stack,uint32_t path) {
    if(path>1)return;
    auto& count=counts[path];
    const auto call=count.calls.fetch_add(1,std::memory_order_relaxed)+1;
    const ProbeTarget car{0,wanted_component.load(std::memory_order_acquire),wanted_wheel.load(std::memory_order_acquire),
                          wanted_gearbox.load(std::memory_order_acquire)};
    uintptr_t vehicle{},state{};float dt{};
    __try {
        vehicle=probe_at<uintptr_t>(ctx+8);state=probe_at<uintptr_t>(ctx+0x10);dt=probe_at<float>(entry_stack+probe_dt_at);
    }__except(EXCEPTION_EXECUTE_HANDLER){return;}
    const int match=probe_match(vehicle,state,car);
    if(!match)return;
    if(match&probe_match_wheel)count.wheel.fetch_add(1,std::memory_order_relaxed);
    if(match&probe_match_component)count.component.fetch_add(1,std::memory_order_relaxed);
    if(match&probe_match_gearbox)count.gearbox.fetch_add(1,std::memory_order_relaxed);
    if(!TryAcquireSRWLockExclusive(&lock))return;
    const auto now=GetTickCount64();
    const auto model=wanted_model.load(std::memory_order_relaxed);
    const float speed=car_speed.load(std::memory_order_relaxed);
    // The second step may work on a copy of the car, so the sampler knows the
    // car by what was asked for, not by where this step holds it.
    const auto key=car.gearbox?car.gearbox:car.first_wheel;
    if(head-tail>=ring_size)dropped.fetch_add(1,std::memory_order_relaxed);
    else if(samplers[path].due(now,key,model,speed)){
        auto& slot=ring[head%ring_size];slot={};
        if(probe_read(vehicle,state,dt,slot)){
            slot.id=head+1;slot.tick=now;slot.calls=call;slot.model=model;slot.speed=speed;slot.path=int(path);slot.match=match;++head;
        }else read_failures.fetch_add(1,std::memory_order_relaxed);
    }
    ReleaseSRWLockExclusive(&lock);
}
// Each call site as shipped, the loop it calls, and the first pass's use of the
// record share and torque offsets the probe relies on.
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char before_full[]={0x28,0xc5,0x7a,0x11,0x4c,0x24,0x20,0xc5,0xfa,0x11,0x44,0x24,0x40,0xe8};
    constexpr unsigned char before_second[]={0x30,0xc5,0xfa,0x11,0x6c,0x24,0x28,0xc5,0xfa,0x11,0x7c,0x24,0x20,0xe8};
    constexpr unsigned char loop[]={0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x58,0x01,0x00,0x00};
    constexpr unsigned char share[]={0xc5,0xfa,0x10,0x94,0x0f,0xd8,0x06,0x00,0x00};
    constexpr unsigned char torque[]={0xc4,0xe2,0x79,0xa9,0x94,0x0f,0xfc,0x06,0x00,0x00,0xc5,0xfa,0x11,0x94,0x0f,0xfc,0x06,0x00,0x00};
    uint8_t first=0xe9;
    const bool loop_ok=bytes_match(image+loop_rva,loop,sizeof(loop))||
        (bytes_match(image+loop_rva,&first,1)&&bytes_match(image+loop_rva+12,loop+12,sizeof(loop)-12));
    return bytes_match(image+site_rva[0]-13,before_full,sizeof(before_full))&&
        bytes_match(image+site_rva[1]-13,before_second,sizeof(before_second))&&loop_ok&&
        bytes_match(image+0x519b9e1,share,sizeof(share))&&bytes_match(image+0x519b9f0,torque,sizeof(torque));
}
bool swap(uintptr_t word_at,uint64_t expected,uint64_t replacement) noexcept {
    bool unclean=false;const bool swapped=swap_code_word(word_at,expected,replacement,unclean);
    if(unclean)fatal=true;
    return swapped;
}
// Builds the stub for one call site. Nothing in the title is changed yet.
bool prepare(Site& site,uintptr_t at,uint32_t path,uintptr_t loop) noexcept {
    if(!call_patchable(at))return false;
    uint64_t word{};
    __try {word=*reinterpret_cast<const uint64_t*>(call_word_at(at));}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    if(at+5+int64_t(call_offset(word,at))!=loop)return false;
    void* page=near_relay(at);
    if(!page)return false;
    const auto code=probe_relay(reinterpret_cast<uintptr_t>(&observe),path,loop);
    std::memcpy(page,code.data(),code.size());DWORD old{};
    const int64_t displacement=int64_t(reinterpret_cast<uintptr_t>(page))-int64_t(at+5);
    if(displacement<INT32_MIN||displacement>INT32_MAX||!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||
       !FlushInstructionCache(GetCurrentProcess(),page,code.size())){VirtualFree(page,0,MEM_RELEASE);return false;}
    site={at,page,word,call_word(word,at,int32_t(displacement)),false};
    return true;
}
void uninstall() noexcept {
    wanted_wheel.store(0,std::memory_order_release);wanted_component.store(0,std::memory_order_release);
    wanted_gearbox.store(0,std::memory_order_release);
    bool any=false,conflict=false;
    for(auto& site:sites){
        if(!site.installed)continue;
        any=true;
        if(swap(call_word_at(site.at),site.patched,site.original)||
           bytes_match(call_word_at(site.at),&site.original,sizeof(site.original)))site.installed=false;
        else conflict=true;
    }
    if(conflict){fatal=true;hook_reason="unpatch-conflict-pass-through";}
    else if(any)hook_reason="unpatched";
}
bool installed() noexcept {return sites[0].installed||sites[1].installed;}
void install(uintptr_t image) noexcept {
    if(installed()||fatal)return;
    if(!sites[0].stub){
        if(!signatures(image)){hook_reason="callsite-signature-mismatch";fatal=true;return;}
        for(uint32_t path=0;path<2;++path)
            if(!prepare(sites[path],image+site_rva[path],path,image+loop_rva)){hook_reason="stub-setup-failed";fatal=true;return;}
        HMODULE pinned{};
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&observe),&pinned)){
            hook_reason="generation-pin-failed";fatal=true;return;}
    }else if(sites[0].at!=image+site_rva[0]){hook_reason="image-moved";fatal=true;return;}
    for(auto& site:sites){
        if(!swap(call_word_at(site.at),site.original,site.patched)){uninstall();hook_reason="callsite-race-or-protection";fatal=true;return;}
        site.installed=true;
    }
    hook_reason=fatal?"installed-protection-failure":"installed";
}
}

void DiffProbe::tick(const ProbeTarget& target,float speed,uint64_t model) noexcept {
    try {
        running_=true;reported_=false;
        car_speed.store(speed,std::memory_order_relaxed);wanted_model.store(model,std::memory_order_relaxed);
        wanted_component.store(target.component,std::memory_order_release);wanted_wheel.store(target.first_wheel,std::memory_order_release);
        wanted_gearbox.store(target.gearbox,std::memory_order_release);
        AcquireSRWLockShared(&lock);const bool complete=samplers[0].complete()||samplers[1].complete();ReleaseSRWLockShared(&lock);
        if(complete||fatal){uninstall();if(complete)hook_reason="complete";}
        else if(target.image)install(target.image);
        drain();
        report();
    }catch(...){uninstall();}
}
void DiffProbe::stop() noexcept {
    if(!running_&&reported_)return;
    try {
        uninstall();
        if(running_){drain();report(true);}
    }catch(...){}
    running_=false;reported_=true;
}
void DiffProbe::drain() {
    std::vector<ProbeSample> taken;
    AcquireSRWLockExclusive(&lock);
    for(;tail<head;++tail)taken.push_back(ring[tail%ring_size]);
    ReleaseSRWLockExclusive(&lock);
    if(taken.empty())return;
    std::ostringstream rows;rows.imbue(std::locale::classic());
    if(!header_)rows<<probe_header();
    for(const auto& s:taken){
        probe_format(rows,s);
        std::ostringstream line;line.imbue(std::locale::classic());
        line<<"path="<<s.path<<" wheels="<<s.wheels<<" records="<<s.records<<" drive="<<s.drive_select<<" flag="<<(((s.handling_flags>>26)&1u)|unsigned(s.byte75!=0))<<" shares=";
        for(int i=0;i<s.records;++i)line<<(i?";":"")<<s.record[i].share;
        line<<" groups=";
        for(int i=0;i<s.records;++i)line<<(i?";":"")<<s.record[i].group;
        bool known=false;
        for(auto& [model,text]:layouts_)if(model==s.model){text=line.str();known=true;break;}
        if(!known&&layouts_.size()<32)layouts_.emplace_back(s.model,line.str());
    }
    if(io::append(dir_/("diff-probe-"+token_+".csv"),rows.str()))header_=true;
    else uninstall();
}
void DiffProbe::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+1000;
        AcquireSRWLockShared(&lock);const auto kept0=samplers[0].kept(),kept1=samplers[1].kept();ReleaseSRWLockShared(&lock);
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.diffprobe.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason<<"\ninstalled="<<installed()
           <<"\nfault="<<fatal.load()<<"\ndriving="<<(wanted_gearbox.load()!=0||wanted_wheel.load()!=0)
           <<"\ndropped="<<dropped.load()<<"\nread_failures="<<read_failures.load()<<'\n';
        for(int path=0;path<2;++path){
            const auto& c=counts[size_t(path)];
            out<<"path"<<path<<"=calls:"<<c.calls.load()<<" wheel:"<<c.wheel.load()<<" component:"<<c.component.load()<<" gearbox:"<<c.gearbox.load()
               <<" samples:"<<(path?kept1:kept0)<<'\n';
        }
        out<<"cars="<<layouts_.size()<<'\n';
        for(const auto& [model,text]:layouts_)out<<"car_"<<std::hex<<model<<std::dec<<'='<<text<<'\n';
        io::replace(dir_/"diff-probe-status.txt",out.str());
    }catch(...){}
}
}

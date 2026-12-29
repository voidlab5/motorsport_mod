#include "suspension_hook.hpp"
#include "suspension_step.hpp"
#include <cstring>
#include "call_patch.hpp"
#include "diagnostic_io.hpp"
#include <atomic>
#include <locale>
#include <sstream>
#include <vector>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
// The suspension step, called from both physics steps (0x14026f7a0 and
// 0x145190540), and the three calls inside it.
constexpr uintptr_t step_rva=0x5193320,spring_rva=0x5193d10,damper_rva=0x5193dd0,roll_rva=0x5193f70;
enum Site : size_t { moving_step, standing_step, spring_call, damper_call, roll_call, site_count };
constexpr std::array<uintptr_t,site_count> site_rva{0x26fa10,0x5190b45,0x519354f,0x5193578,0x519369e};
using Step=void(*)(uintptr_t context,float dt);
using Spring=float(*)(uintptr_t strut,float compression,float speed,float up,float mass,float gravity);
using Damper=float(*)(uintptr_t strut,float compression,float speed,float spring,float mass,float gravity);
using Roll=void(*)(float stiffness,float* force_a,float* force_b);
constexpr uint64_t lease_ms=1000,sample_ms=100;
constexpr uint64_t max_rows=36000;
constexpr size_t ring_size=64;

// Shared with the physics threads. A module owning a reachable stub is pinned
// until the process ends, so these outlive a hot reload.
std::atomic<Step> stock_step{};
std::atomic<Spring> stock_spring{};
std::atomic<Damper> stock_damper{};
std::atomic<Roll> stock_roll{};
std::array<std::atomic<uintptr_t>,max_struts> wanted_wheels{};
std::array<std::atomic<uint64_t>,2> wanted_axles{};
std::atomic<uint64_t> wanted_until{};
struct AxleStats {
    std::atomic<uint64_t> springs{},dampers{},rolls{};
    // `bar` is the title's own anti-roll stiffness (0 is a car without one),
    // `used` what it is given, `lean` the difference between the two struts.
    std::atomic<float> compression{},load{},travel{},own_spring{},spring{},own_damper{},damper{},bar{},used{},lean{},toe{};
};
std::array<AxleStats,2> stats{};
SRWLOCK lock=SRWLOCK_INIT;
std::array<SuspensionSample,ring_size> ring{};
uint64_t head{},tail{};
std::array<uint64_t,2> last_sample{};
// The player's struts while their car's step runs on this thread.
struct Running {
    StrutSet struts{};
    float compression{},load{},own_spring{},spring{};
    // Each strut's compression and each axle's spring rate (N/m), for the
    // anti-roll call that comes after all the springs.
    std::array<float,max_struts> compressions{};
    std::array<float,2> rate{};
};
thread_local Running running{};
// Set by the script thread before any call is patched.
std::array<uintptr_t,site_count> sites{},relays{},targets{};
std::array<bool,site_count> patched{};
void* relay_page{};
bool fatal{};
const char* hook_reason="not-installed";

// In place of the title's suspension step. Runs on a physics thread for every
// car, so anything that is not the player's goes straight on.
void suspension_step(uintptr_t context,float dt) {
    const auto original=stock_step.load(std::memory_order_acquire);
    running.struts.count=0;
    running.rate={};
    if(GetTickCount64()<=wanted_until.load(std::memory_order_acquire)&&gather_struts(context,wanted_wheels,running.struts)){
        running.struts.setup={unpack_strut_axle(wanted_axles[0].load(std::memory_order_relaxed)),
                              unpack_strut_axle(wanted_axles[1].load(std::memory_order_relaxed))};
        std::array<float,2> toe{};
        if(stepped_toe(context,toe))for(size_t axle=0;axle<2;++axle)stats[axle].toe.store(toe[axle],std::memory_order_relaxed);
    }
    original(context,dt);
    running.struts.count=0;
}
float spring_force(uintptr_t strut,float compression,float speed,float up,float mass,float gravity) {
    const auto original=stock_spring.load(std::memory_order_acquire);
    const float own=original(strut,compression,speed,up,mass,gravity);
    const int axle=running.struts.count?running.struts.axle_of(strut):-1;
    if(axle<0)return own;
    const auto& a=running.struts.setup[size_t(axle)];
    float load{},travel{};
    if(!strut_load(strut,mass,gravity,load,travel))return own;
    float out=own;
    if(a.height||a.spring!=100){
        const float raised=a.height?original(strut,tuned_compression(compression,a.height),speed,up,mass,gravity):own;
        out=tuned_spring(raised,load,float(a.spring)/100.f);
    }
    running.compression=compression;running.load=load;running.own_spring=own;running.spring=out;
    running.compressions[size_t(running.struts.index_of(strut))]=compression;
    running.rate[size_t(axle)]=load/travel*float(a.spring)/100.f;
    auto& s=stats[size_t(axle)];
    s.springs.fetch_add(1,std::memory_order_relaxed);
    s.compression.store(compression,std::memory_order_relaxed);s.load.store(load,std::memory_order_relaxed);
    s.travel.store(travel,std::memory_order_relaxed);s.own_spring.store(own,std::memory_order_relaxed);
    s.spring.store(out,std::memory_order_relaxed);
    return out;
}
float damper_force(uintptr_t strut,float compression,float speed,float spring,float mass,float gravity) {
    const float own=stock_damper.load(std::memory_order_acquire)(strut,compression,speed,spring,mass,gravity);
    const int axle=running.struts.count?running.struts.axle_of(strut):-1;
    if(axle<0)return own;
    const float out=tuned_damper(own,speed,spring,axle==0,running.struts.setup[size_t(axle)]);
    auto& s=stats[size_t(axle)];
    s.dampers.fetch_add(1,std::memory_order_relaxed);
    s.own_damper.store(own,std::memory_order_relaxed);s.damper.store(out,std::memory_order_relaxed);
    const auto now=GetTickCount64();
    if(TryAcquireSRWLockExclusive(&lock)){
        if(now-last_sample[size_t(axle)]>=sample_ms&&head-tail<ring_size){
            ring[head%ring_size]={now,axle,running.compression,speed,running.load,running.own_spring,running.spring,own,out,
                                  s.lean.load(std::memory_order_relaxed)};
            ++head;last_sample[size_t(axle)]=now;
        }
        ReleaseSRWLockExclusive(&lock);
    }
    return out;
}
void anti_roll(float stiffness,float* force_a,float* force_b) {
    const int a=running.struts.count?running.struts.index_of_force(reinterpret_cast<uintptr_t>(force_a)):-1;
    if(a>=0){
        const int axle=running.struts.struts[size_t(a)].axle;
        const int b=running.struts.index_of_force(reinterpret_cast<uintptr_t>(force_b));
        auto& s=stats[size_t(axle)];
        s.bar.store(stiffness,std::memory_order_relaxed);
        stiffness=tuned_roll(stiffness,running.rate[size_t(axle)],axle==0,running.struts.setup[size_t(axle)].roll);
        s.used.store(stiffness,std::memory_order_relaxed);
        if(b>=0)s.lean.store((running.compressions[size_t(a)]-running.compressions[size_t(b)])*1000.f,std::memory_order_relaxed);
        s.rolls.fetch_add(1,std::memory_order_relaxed);
    }
    stock_roll.load(std::memory_order_acquire)(stiffness,force_a,force_b);
}

bool installed() noexcept {for(const bool p:patched)if(p)return true;return false;}
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char moving_before[]={0x48,0x89,0xf1,0xc5,0xf8,0x28,0xce,0xc4,0x41,0x3a,0x5f,0xc1,0xe8};
    constexpr unsigned char moving_after[]={0x48,0x8b,0x46,0x10,0x48,0x83,0xb8,0xa0};
    constexpr unsigned char standing_before[]={0x48,0x89,0xf9,0xc5,0xf8,0x28,0xce,0xe8};
    constexpr unsigned char standing_after[]={0x48,0x89,0xf9,0xc5,0xf8,0x28,0xce,0xe8};
    constexpr unsigned char spring_before[]={0xc5,0xfb,0x7c,0xd8,0xe8};
    constexpr unsigned char spring_after[]={0x48,0x89,0xf9,0xc5,0x78,0x29,0xc9};
    constexpr unsigned char damper_before[]={0xc5,0x7a,0x11,0x74,0x24,0x20,0xe8};
    constexpr unsigned char damper_after[]={0x4c,0x8b,0x4c,0x24,0x40,0xc5,0xfa,0x11};
    constexpr unsigned char roll_before[]={0xc5,0xfa,0x10,0x80,0xac,0x00,0x00,0x00,0xe8};
    constexpr unsigned char roll_after[]={0x4c,0x8b,0x4c,0x24,0x40,0x4d,0x8b,0x79};
    constexpr unsigned char step_fn[]={0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x58,0x01,0x00,0x00};
    constexpr unsigned char spring_fn[]={0x56,0x48,0x83,0xec,0x50,0xc5,0x78,0x29,0x44,0x24,0x40};
    constexpr unsigned char damper_fn[]={0x56,0x57,0x48,0x81,0xec,0x88,0x00,0x00,0x00};
    constexpr unsigned char roll_fn[]={0xc5,0xe8,0x57,0xd2,0xc5,0xf8,0x2e,0xc2,0x77,0x01,0xc3};
    // Where the step reads a wheel's strut, the wheels and the strut count.
    constexpr unsigned char strut_map[]={0x45,0x8b,0x84,0x97,0x98,0x03,0x00,0x00};
    constexpr unsigned char wheels[]={0x4d,0x8b,0x84,0xd7,0xe8,0x02,0x00,0x00};
    constexpr unsigned char count[]={0x49,0x63,0x47,0x60};
    const auto at=[image](uintptr_t rva,const auto& bytes){return bytes_match(image+rva,bytes,sizeof(bytes));};
    return at(site_rva[moving_step]-12,moving_before)&&at(site_rva[moving_step]+5,moving_after)&&
        at(site_rva[standing_step]-7,standing_before)&&at(site_rva[standing_step]+5,standing_after)&&
        at(site_rva[spring_call]-4,spring_before)&&at(site_rva[spring_call]+5,spring_after)&&
        at(site_rva[damper_call]-6,damper_before)&&at(site_rva[damper_call]+5,damper_after)&&
        at(site_rva[roll_call]-8,roll_before)&&at(site_rva[roll_call]+5,roll_after)&&
        at(step_rva,step_fn)&&at(spring_rva,spring_fn)&&at(damper_rva,damper_fn)&&at(roll_rva,roll_fn)&&
        at(0x5193638,strut_map)&&at(0x5193645,wheels)&&at(0x51936ac,count);
}
void uninstall() noexcept {
    wanted_until.store(0,std::memory_order_release);
    for(auto& slot:wanted_wheels)slot.store(0,std::memory_order_relaxed);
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
// The relay page: for each hook a jmp qword ptr [rip+0] and its address.
bool prepare(uintptr_t image) noexcept {
    if(!signatures(image)){hook_reason="callsite-signature-mismatch";return false;}
    void* page=near_relay(image+site_rva[spring_call]);
    if(!page){hook_reason="no-rel32-relay";return false;}
    auto* code=static_cast<uint8_t*>(page);
    const std::array<uint64_t,4> hooks{reinterpret_cast<uint64_t>(&suspension_step),reinterpret_cast<uint64_t>(&spring_force),
        reinterpret_cast<uint64_t>(&damper_force),reinterpret_cast<uint64_t>(&anti_roll)};
    const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
    for(size_t i=0;i<hooks.size();++i){
        std::memcpy(code+i*16,jump.data(),jump.size());
        std::memcpy(code+i*16+jump.size(),&hooks[i],8);
    }
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,64)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&suspension_step),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="relay-setup-failed";return false;}
    relay_page=page;
    targets={image+step_rva,image+step_rva,image+spring_rva,image+damper_rva,image+roll_rva};
    constexpr std::array<size_t,site_count> stub{0,0,1,2,3};
    for(size_t i=0;i<sites.size();++i){sites[i]=image+site_rva[i];relays[i]=reinterpret_cast<uintptr_t>(code+stub[i]*16);}
    stock_step.store(reinterpret_cast<Step>(image+step_rva),std::memory_order_release);
    stock_spring.store(reinterpret_cast<Spring>(image+spring_rva),std::memory_order_release);
    stock_damper.store(reinterpret_cast<Damper>(image+damper_rva),std::memory_order_release);
    stock_roll.store(reinterpret_cast<Roll>(image+roll_rva),std::memory_order_release);
    return true;
}
// All five calls or none.
bool install(uintptr_t image) noexcept {
    if(fatal){uninstall();return false;}
    if(!relay_page){
        if(!prepare(image)){fatal=true;return false;}
    }else if(sites[0]!=image+site_rva[0]){hook_reason="image-moved";fatal=true;uninstall();return false;}
    for(size_t i=0;i<sites.size();++i){
        if(patched[i])continue;
        bool unclean=false;
        patched[i]=retarget_call(sites[i],targets[i],relays[i],unclean);
        if(!patched[i]||unclean){fatal=true;uninstall();hook_reason="callsite-race-or-protection";return false;}
    }
    hook_reason="installed";
    return true;
}
void publish(const BrakeSet& set,const SuspensionSetup& setup) noexcept {
    for(size_t i=0;i<wanted_wheels.size();++i)
        wanted_wheels[i].store(int(i)<set.count?set.wheel[i].wheel:0,std::memory_order_relaxed);
    wanted_axles[0].store(pack_strut_axle(setup.front),std::memory_order_relaxed);
    wanted_axles[1].store(pack_strut_axle(setup.rear),std::memory_order_relaxed);
    wanted_until.store(GetTickCount64()+lease_ms,std::memory_order_release);
}
// The wheels' toe and lock are written from the script thread.
struct WheelMemory {
    bool read(uintptr_t at,void* out,size_t size) const noexcept {return TopSpeedBackend::copy(at,out,size);}
    bool write(uintptr_t at,const void* from,size_t size) const noexcept {
        __try {std::memcpy(reinterpret_cast<void*>(at),from,size);return true;}
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
};
AlignmentSetup alignment_of(const SuspensionSetup& s) noexcept {return {s.front.toe,s.rear.toe,s.lock};}
float rate_of(int axle) noexcept {
    const auto& s=stats[size_t(axle)];
    return spring_rate_kgf_mm(s.load.load(std::memory_order_relaxed),s.travel.load(std::memory_order_relaxed));
}
}

void Suspension::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,bool align) noexcept {
    try {
        SuspensionView view{};view.file_ok=file_ok_;
        std::optional<BrakeSet> set;
        if(driver&&backend){
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            // The same list of wheels the brakes go by.
            set=backend->observe_brakes(driver->vehicle);
            view.available=set.has_value();
            if(const auto saved=book_.find(driver->model);saved!=book_.end())view.setup=saved->second;
        }
        // The rates seen belong to one car.
        if(view.model!=view_.model)for(auto& s:stats){s.load.store(0.f);s.travel.store(0.f);s.bar.store(0.f);s.used.store(0.f);s.lean.store(0.f);s.rolls.store(0);}
        view.alignment=align;
        if(view.available&&view.setup.custom&&install(set->image)){
            publish(*set,view.setup);
            view.applied=true;
            view.own_front_rate=rate_of(0);view.own_rear_rate=rate_of(1);
            // Only once the step has been seen for both axles.
            view.no_bar=stats[0].rolls.load()>0&&stats[1].rolls.load()>0&&stats[0].bar.load()==0.f&&stats[1].bar.load()==0.f;
        }else uninstall();
        // The wheels are read for every car driven, and written only where the
        // setup asks and the marker allows.
        WheelMemory memory;
        const auto wheels=view.available?backend->observe_wheels(driver->vehicle):std::nullopt;
        const auto wanted=view.applied?alignment_of(view.setup):AlignmentSetup{};
        if(wheels&&alignment_.apply(memory,wheels->component,wanted,align&&changes_alignment(wanted)))
            view.own_lock_degrees=alignment_.own_front_degrees();
        else alignment_.restore(memory);
        view.failed=fatal;
        view_=view;
        report();
    }catch(...){idle();}
}
void Suspension::idle() noexcept {
    const bool held=alignment_.holding();
    WheelMemory memory;alignment_.restore(memory);
    if(!held&&!installed()&&!view_.available)return;
    uninstall();view_={};view_.file_ok=file_ok_;view_.failed=fatal;report(true);
}
void Suspension::use(const SuspensionBook& book,bool file_ok) noexcept {
    try {
        book_=book;file_ok_=file_ok;view_.file_ok=file_ok;
        if(!view_.model)return;
        const auto saved=book_.find(view_.model);
        view_.setup=saved!=book_.end()?saved->second:SuspensionSetup{};
        if(!view_.setup.custom)view_.applied=false;
        if(installed()){
            wanted_axles[0].store(pack_strut_axle(view_.setup.front),std::memory_order_relaxed);
            wanted_axles[1].store(pack_strut_axle(view_.setup.rear),std::memory_order_relaxed);
        }
    }catch(...){file_ok_=false;}
}
void Suspension::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+250;
        std::vector<SuspensionSample> taken;
        AcquireSRWLockExclusive(&lock);
        for(;tail<head;++tail)taken.push_back(ring[tail%ring_size]);
        ReleaseSRWLockExclusive(&lock);
        if(io::present(L"enable-trace-logs")&&!taken.empty()&&rows_<max_rows){
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!header_)rows<<suspension_trace_header();
            for(const auto& s:taken)suspension_trace_row(rows,s);
            if(io::append(dir_/("suspension-trace-"+token_+".csv"),rows.str())){header_=true;rows_+=taken.size();}
        }
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.suspension.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason<<"\ninstalled=";
        for(const bool p:patched)out<<p;
        out<<"\nfault="<<fatal<<"\nfile_ok="<<file_ok_<<"\nsetups="<<book_.size()
           <<"\nmodel="<<std::hex<<view_.model<<std::dec<<"\nparked="<<view_.parked<<"\ncustom="<<view_.setup.custom<<'\n';
        for(int axle=0;axle<2;++axle){
            const auto& a=axle?view_.setup.rear:view_.setup.front;
            const auto& s=stats[size_t(axle)];
            out<<(axle?"rear":"front")<<"=height:"<<a.height<<" spring:"<<a.spring<<" compression:"<<a.compression
               <<" extension:"<<a.extension<<" damping:"<<a.damp_compression<<'/'<<a.damp_extension<<" roll:"<<a.roll<<" springs:"<<s.springs.load()<<" dampers:"<<s.dampers.load()
               <<" rolls:"<<s.rolls.load()<<" bar:"<<s.bar.load()<<'/'<<s.used.load()<<" lean_mm:"<<s.lean.load()<<" rate_kgf_mm:"<<rate_of(axle)<<" travel:"<<s.travel.load()
               <<" at:"<<s.compression.load()<<" standing:"<<s.load.load()<<" force:"<<s.own_spring.load()<<'/'<<s.spring.load()
               <<" damper:"<<s.own_damper.load()<<'/'<<s.damper.load()<<" toe_stepped:"<<s.toe.load()<<'\n';
        }
        out<<"trace_rows="<<rows_<<"\nalignment="<<view_.alignment<<" holding="<<alignment_.holding()<<" writes="<<alignment_.writes()
           <<" lock="<<view_.setup.lock<<" toe="<<view_.setup.front.toe<<'/'<<view_.setup.rear.toe<<'\n';
        for(int i=0;view_.available&&i<alignment_.count();++i){
            const auto& w=alignment_.wheel(i);
            out<<"wheel="<<i<<" side:"<<w.side<<" ahead:"<<w.ahead<<" steered:"<<w.steered<<" lock:"<<w.lock
               <<" own_ratio:"<<w.own_ratio<<" ratio:"<<w.ratio<<" own_toe:"<<w.own_toe<<" toe:"<<w.toe<<" angle:"<<w.angle
               <<" heading:"<<w.heading<<" id:"<<w.id<<" flags:"<<std::hex<<w.flags<<std::dec<<'\n';
        }
        (void)io::replace(dir_/"suspension-status.txt",out.str());
    }catch(...){}
}
}

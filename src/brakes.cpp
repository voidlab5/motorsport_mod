#include "brake_hook.hpp"
#include "aids_hook.hpp"
#include "brake_step.hpp"
#include "call_patch.hpp"
#include "diagnostic_io.hpp"
#include <atomic>
#include <locale>
#include <sstream>
#include <vector>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
// Both calls are in the title's per wheel brake step, 0x145192470: the brake
// force (0x145192da0) and the anti-lock (0x1402c57a0).
constexpr uintptr_t force_rva=0x5192da0,abs_rva=0x2c57a0;
constexpr std::array<uintptr_t,2> site_rva{0x519270f,0x5192abd};
// The wheel (rcx), the pedal (xmm1) and two more figures of the step.
using Force=float(*)(uintptr_t wheel,float pedal,float other,float extra);
// The wheel's anti-lock state (rcx), a strength (xmm1), the slip (xmm2), the
// slip to hold (xmm3), then the torque and the step's length on the stack.
using AntiLock=void(*)(uintptr_t state,float strength,float slip,float target,float torque,float dt);
constexpr uint64_t lease_ms=1000,sample_ms=100;
constexpr uint64_t max_rows=36000;
constexpr size_t ring_size=64;

// Shared with the physics threads. A module owning a reachable stub is pinned
// until the process ends, so these outlive a hot reload.
std::atomic<Force> stock_force{};
std::atomic<AntiLock> stock_abs{};
std::array<std::atomic<uintptr_t>,max_brake_wheels> wanted_wheels{},wanted_drives{};
std::atomic<uint32_t> wanted_setup{};
std::array<std::atomic<float>,2> wanted_force{};
std::atomic<uint64_t> wanted_until{};
struct AxleStats {
    std::atomic<uint64_t> calls{},replaced{},abs_calls{};
    std::atomic<float> pedal{},own{},used{},slip{},own_target{},used_target{};
};
std::array<AxleStats,2> stats{};
SRWLOCK lock=SRWLOCK_INIT;
std::array<BrakeSample,ring_size> ring{};
uint64_t head{},tail{};
std::array<uint64_t,2> last_sample{};
// Set by the script thread before either call is patched.
std::array<uintptr_t,2> sites{},relays{},targets{};
std::array<bool,2> patched{};
void* relay_page{};
bool fatal{};
const char* hook_reason="not-installed";

// In place of the title's brake force. Runs on a physics thread, for every
// wheel of every car, so anything that is not the player's leaves at once.
float brake_force(uintptr_t wheel,float pedal,float other,float extra) {
    const float own=stock_force.load(std::memory_order_acquire)(wheel,pedal,other,extra);
    const int axle=brake_axle(wanted_wheels,wheel);
    if(axle<0)return own;
    const auto now=GetTickCount64();
    if(now>wanted_until.load(std::memory_order_relaxed))return own;
    const auto setup=unpack_brakes(wanted_setup.load(std::memory_order_acquire));
    WheelBrakeTraits traits{};
    if(!wheel_brake_traits(wheel,traits)||!traits.pedal)return own;
    // The stability management brakes single wheels, with or without the pedal.
    const float added=stability_force(wheel);
    if(!setup.ref)return own+added;
    const int balance=axle?setup.rear:setup.front;
    auto& s=stats[size_t(axle)];
    s.calls.fetch_add(1,std::memory_order_relaxed);
    float used{};
    const bool abs=traits.abs&&!setup.abs_off;
    if(!ref_wheel_brake(pedal,wanted_force[size_t(axle)].load(std::memory_order_relaxed),balance,abs,used))return own+added;
    s.replaced.fetch_add(1,std::memory_order_relaxed);
    s.pedal.store(pedal,std::memory_order_relaxed);s.own.store(own,std::memory_order_relaxed);s.used.store(used,std::memory_order_relaxed);
    if(TryAcquireSRWLockExclusive(&lock)){
        if(now-last_sample[size_t(axle)]>=sample_ms&&head-tail<ring_size){
            ring[head%ring_size]={now,axle,balance,abs,pedal,own,used};
            ++head;last_sample[size_t(axle)]=now;
        }
        ReleaseSRWLockExclusive(&lock);
    }
    return used+added;
}
// In place of the title's anti-lock step, with the reference's slip for the axle.
void anti_lock(uintptr_t state,float strength,float slip,float target,float torque,float dt) {
    const int axle=brake_axle(wanted_drives,state);
    if(axle>=0&&GetTickCount64()<=wanted_until.load(std::memory_order_relaxed)){
        const auto setup=unpack_brakes(wanted_setup.load(std::memory_order_acquire));
        if(setup.ref){
            auto& s=stats[size_t(axle)];
            s.abs_calls.fetch_add(1,std::memory_order_relaxed);
            s.slip.store(slip,std::memory_order_relaxed);s.own_target.store(target,std::memory_order_relaxed);
            target=setup.abs_off?abs_off_target:ref_abs_target(target,axle?setup.rear:setup.front,axle==0);
            s.used_target.store(target,std::memory_order_relaxed);
        }
    }
    stock_abs.load(std::memory_order_acquire)(state,strength,slip,target,torque,dt);
}
bool installed() noexcept {return patched[0]||patched[1];}
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char force_before[]={0x4c,0x89,0xf1,0xc5,0xf8,0x28,0xcf,0xc5,0x78,0x29,0xfa,0xc5,0x78,0x29,0xcb,0xe8};
    constexpr unsigned char force_after[]={0xc5,0xfa,0x59,0x44,0x24,0x4c};
    constexpr unsigned char abs_before[]={0xc5,0xfa,0x11,0x4c,0x24,0x28,0xc5,0x78,0x29,0xf1,0xe8};
    constexpr unsigned char abs_after[]={0xe9,0xd4,0xfe,0xff,0xff};
    constexpr unsigned char force_fn[]={0x41,0x57,0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xec,0x80,0x00,0x00,0x00};
    constexpr unsigned char abs_fn[]={0x48,0x83,0xec,0x28,0xc5,0xf8,0x29,0x7c,0x24,0x10,0xc5,0xf8,0x29,0x34,0x24};
    // The wheel's state word, the handling's brake force and the wheel's
    // fore-aft position, where the force routine reads them.
    constexpr unsigned char state[]={0x48,0x8b,0x81,0x90,0x11,0x00,0x00};
    constexpr unsigned char force[]={0xc5,0xfa,0x10,0x82,0xb4,0x00,0x00,0x00};
    constexpr unsigned char position[]={0xc5,0xfa,0x10,0x89,0xb4,0x11,0x00,0x00};
    // The anti-lock option bit the step tests before calling it.
    constexpr unsigned char option[]={0x41,0x81,0xe5,0x00,0x00,0x10,0x00};
    const auto at=[image](uintptr_t rva,const auto& bytes){return bytes_match(image+rva,bytes,sizeof(bytes));};
    return at(site_rva[0]-15,force_before)&&at(site_rva[0]+5,force_after)&&
        at(site_rva[1]-10,abs_before)&&at(site_rva[1]+5,abs_after)&&at(force_rva,force_fn)&&at(abs_rva,abs_fn)&&
        at(force_rva+0x32,state)&&at(force_rva+0x53,force)&&at(force_rva+0x7b,position)&&at(0x5192986,option);
}
void uninstall() noexcept {
    wanted_until.store(0,std::memory_order_release);
    for(auto& slot:wanted_wheels)slot.store(0,std::memory_order_relaxed);
    for(auto& slot:wanted_drives)slot.store(0,std::memory_order_relaxed);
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
    void* page=near_relay(image+site_rva[0]);
    if(!page){hook_reason="no-rel32-relay";return false;}
    auto* code=static_cast<uint8_t*>(page);
    const std::array<uint64_t,2> hooks{reinterpret_cast<uint64_t>(&brake_force),reinterpret_cast<uint64_t>(&anti_lock)};
    const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
    for(size_t i=0;i<hooks.size();++i){
        std::memcpy(code+i*16,jump.data(),jump.size());
        std::memcpy(code+i*16+jump.size(),&hooks[i],8);
    }
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,32)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&brake_force),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="relay-setup-failed";return false;}
    relay_page=page;
    targets={image+force_rva,image+abs_rva};
    for(size_t i=0;i<sites.size();++i){sites[i]=image+site_rva[i];relays[i]=reinterpret_cast<uintptr_t>(code+i*16);}
    stock_force.store(reinterpret_cast<Force>(targets[0]),std::memory_order_release);
    stock_abs.store(reinterpret_cast<AntiLock>(targets[1]),std::memory_order_release);
    return true;
}
// Both calls or neither: the reference's force goes with the reference's anti-lock slip.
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
void publish(const BrakeSet& set,const BrakeSetup& setup,float front,float rear) noexcept {
    for(size_t i=0;i<wanted_wheels.size();++i){
        const bool used=int(i)<set.count;
        const auto& w=set.wheel[i];
        const uintptr_t front_bit=w.front?1:0;
        wanted_wheels[i].store(used&&w.wheel?w.wheel|front_bit:0,std::memory_order_relaxed);
        wanted_drives[i].store(used&&w.drive?w.drive|front_bit:0,std::memory_order_relaxed);
    }
    wanted_force[0].store(front,std::memory_order_relaxed);wanted_force[1].store(rear,std::memory_order_relaxed);
    wanted_setup.store(pack_brakes(setup),std::memory_order_release);
    wanted_until.store(GetTickCount64()+lease_ms,std::memory_order_release);
}
// The reference's force for each axle: the grip of its tyres, the grade's if one is on
// (braking gets 95% of the grade), and the weight it carries.
std::array<float,2> axle_forces(const BrakeSet& set,const TyreSetup& grades) noexcept {
    std::array<float,2> grip{};std::array<int,2> wheels{},read{};
    for(int i=0;i<set.count;++i){
        const size_t axle=set.wheel[size_t(i)].front?0:1;
        ++wheels[axle];
        if(set.wheel[size_t(i)].grip>0.f){grip[axle]+=set.wheel[size_t(i)].grip;++read[axle];}
    }
    std::array<float,2> out{};
    for(size_t axle=0;axle<2;++axle){
        const int grade=axle?grades.rear:grades.front;
        const float mu=grade?grade_cornering(grade)*grade_longitudinal_share(grade):read[axle]?grip[axle]/float(read[axle]):0.f;
        out[axle]=ref_brake_force(axle==0,mu,set.rear_share,wheels[axle]);
    }
    return out;
}
}

void Brakes::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,const TyreSetup& grades,bool stability) noexcept {
    try {
        BrakeView view{};view.file_ok=file_ok_;
        std::optional<BrakeSet> set;std::array<float,2> force{};
        if(driver&&backend){
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            set=backend->observe_brakes(driver->vehicle);
            if(set){
                force=axle_forces(*set,grades);
                view.available=force[0]>0.f&&force[1]>0.f;
                view.wheels=set->count;view.own_force=set->own_force;
                view.front_force=force[0];view.rear_force=force[1];
                for(int i=0;i<set->count;++i)if(set->wheel[size_t(i)].abs)++view.abs_wheels;
            }
            if(const auto saved=book_.find(driver->model);saved!=book_.end())view.setup=saved->second;
        }
        if(set&&(stability||(view.available&&view.setup.ref))&&install(set->image)){
            publish(*set,view.available?view.setup:BrakeSetup{},force[0],force[1]);
            view.applied=view.available&&view.setup.ref;
        }else uninstall();
        view.failed=fatal;
        view_=view;
        report();
    }catch(...){uninstall();}
}
void Brakes::idle() noexcept {
    if(!installed()&&!view_.available)return;
    uninstall();view_={};view_.file_ok=file_ok_;view_.failed=fatal;report(true);
}
void Brakes::use(const BrakeBook& book,bool file_ok) noexcept {
    try {
        book_=book;file_ok_=file_ok;view_.file_ok=file_ok;
        if(!view_.model)return;
        const auto saved=book_.find(view_.model);
        view_.setup=saved!=book_.end()?saved->second:BrakeSetup{};
        if(!view_.setup.ref)view_.applied=false;
        if(installed())wanted_setup.store(pack_brakes(view_.setup),std::memory_order_release);
    }catch(...){file_ok_=false;}
}
void Brakes::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+250;
        std::vector<BrakeSample> taken;
        AcquireSRWLockExclusive(&lock);
        for(;tail<head;++tail)taken.push_back(ring[tail%ring_size]);
        ReleaseSRWLockExclusive(&lock);
        if(io::present(L"enable-trace-logs")&&!taken.empty()&&rows_<max_rows){
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!header_)rows<<brake_trace_header();
            for(const auto& s:taken)brake_trace_row(rows,s);
            if(io::append(dir_/("brake-trace-"+token_+".csv"),rows.str())){header_=true;rows_+=taken.size();}
        }
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.brakes.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason
           <<"\ninstalled="<<patched[0]<<';'<<patched[1]<<"\nfault="<<fatal<<"\nfile_ok="<<file_ok_<<"\nsetups="<<book_.size()
           <<"\nmodel="<<std::hex<<view_.model<<std::dec<<"\nparked="<<view_.parked<<"\nwheels="<<view_.wheels
           <<"\nabs_wheels="<<view_.abs_wheels<<"\nown_force="<<view_.own_force
           <<"\nref_force="<<view_.front_force<<';'<<view_.rear_force<<"\nref="<<view_.setup.ref<<"\nabs="<<!view_.setup.abs_off<<'\n';
        for(int axle=0;axle<2;++axle){
            const auto& s=stats[size_t(axle)];
            out<<(axle?"rear":"front")<<"=balance:"<<(axle?view_.setup.rear:view_.setup.front)
               <<" calls:"<<s.calls.load()<<" replaced:"<<s.replaced.load()<<" pedal:"<<s.pedal.load()
               <<" own:"<<s.own.load()<<" used:"<<s.used.load()<<" abs_calls:"<<s.abs_calls.load()<<" slip:"<<s.slip.load()
               <<" target:"<<s.own_target.load()<<'/'<<s.used_target.load()<<'\n';
        }
        out<<"trace_rows="<<rows_<<'\n';
        (void)io::replace(dir_/"brake-status.txt",out.str());
    }catch(...){}
}
}

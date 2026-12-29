#include "aero_hook.hpp"
#include "aero_step.hpp"
#include "call_patch.hpp"
#include "diagnostic_io.hpp"
#include <atomic>
#include <locale>
#include <sstream>
#include <vector>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
// The title's downforce routine (0x1424f9a00, called by the moving step
// 0x14026f7a0) and its one call that applies the force and torque it worked
// out (0x145193bd0).
constexpr uintptr_t routine_rva=0x24f9a00,apply_rva=0x5193bd0,site_rva=0x24f9eb0;
using Apply=void(*)(uintptr_t context,const float* force,const float* torque,float dt);
constexpr uint64_t lease_ms=1000,sample_ms=100,max_rows=36000;
constexpr size_t ring_size=64;

struct Sample {
    uint64_t tick{};
    float speed{},mass{},title_down{},title_pitch{},front{},rear{},drag{},pitch{},front_load{},rear_load{};
};
// Shared with the physics threads. A module owning a reachable stub is pinned
// until the process ends, so these outlive a hot reload.
std::atomic<Apply> stock{};
// The player's first wheel, which names the car in the step.
std::atomic<uintptr_t> wanted_wheel{};
std::atomic<uint32_t> wanted_build{};
std::atomic<bool> wanted_change{};
std::atomic<uint64_t> wanted_until{};
std::atomic<uint64_t> calls{},changed{},unreadable{};
SRWLOCK lock=SRWLOCK_INIT;
std::array<Sample,ring_size> ring{};
uint64_t head{},tail{},last_sample{};
Sample latest{};
// Set by the script thread before the call is patched.
uintptr_t site{},relay{},target{};
bool patched{},fatal{};
void* relay_page{};
const char* hook_reason="not-installed";

bool safe_read(uintptr_t at,void* out,size_t size) noexcept {
    __try {std::memcpy(out,reinterpret_cast<const void*>(at),size);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// In place of the title's call. Runs on a physics thread, for every moving car,
// so anything that is not the player's leaves at once.
void apply(uintptr_t context,const float* force,const float* torque,float dt) {
    const auto original=stock.load(std::memory_order_acquire);
    uintptr_t vehicle{},wheel{};
    const auto wanted=wanted_wheel.load(std::memory_order_acquire);
    if(!wanted||!safe_read(context+step_vehicle,&vehicle,sizeof(vehicle))||
       !safe_read(vehicle+vehicle_wheels,&wheel,sizeof(wheel))||wheel!=wanted)return original(context,force,torque,dt);
    const auto now=GetTickCount64();
    if(now>wanted_until.load(std::memory_order_relaxed))return original(context,force,torque,dt);
    AeroCar car{};
    float title_force[4]{},title_torque[4]{};
    if(!read_aero_car(safe_read,context,car)||!safe_read(reinterpret_cast<uintptr_t>(force),title_force,sizeof(title_force))||
       !safe_read(reinterpret_cast<uintptr_t>(torque),title_torque,sizeof(title_torque))){
        unreadable.fetch_add(1,std::memory_order_relaxed);
        return original(context,force,torque,dt);
    }
    calls.fetch_add(1,std::memory_order_relaxed);
    const auto build=unpack_aero(wanted_build.load(std::memory_order_acquire));
    const auto added=aero_added(car,build);
    if(TryAcquireSRWLockExclusive(&lock)){
        const Vec3 right=cross(car.forward,car.up);
        latest={now,car.speed,car.mass,-dot({title_force[0],title_force[1],title_force[2]},car.up),
                dot({title_torque[0],title_torque[1],title_torque[2]},right),added.parts.front,added.parts.rear,added.parts.drag,
                dot(added.torque,right),car.front_load,car.rear_load};
        if(now-last_sample>=sample_ms&&head-tail<ring_size){ring[head%ring_size]=latest;++head;last_sample=now;}
        ReleaseSRWLockExclusive(&lock);
    }
    if(!wanted_change.load(std::memory_order_acquire)||!changes_aero(build)||!finite3(added.force)||!finite3(added.torque))
        return original(context,force,torque,dt);
    changed.fetch_add(1,std::memory_order_relaxed);
    alignas(16) float f[4]{title_force[0]+added.force.x,title_force[1]+added.force.y,title_force[2]+added.force.z,title_force[3]};
    alignas(16) float t[4]{title_torque[0]+added.torque.x,title_torque[1]+added.torque.y,title_torque[2]+added.torque.z,title_torque[3]};
    original(context,f,t,dt);
}
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char routine[]={0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0xd8,0x00,0x00,0x00};
    // The call's arguments being made, and what follows it.
    constexpr unsigned char before[]={0xc5,0xfa,0x10,0x58,0x48,0xc5,0xf8,0x29,0x22,0xc5,0xf0,0x58,0xc2,0xc4,0xc1,0x78,0x29,0x00};
    constexpr unsigned char after[]={0xc5,0xf8,0x28,0x74,0x24,0x40};
    constexpr unsigned char function[]={0x48,0x83,0xec,0x48,0xc4,0xe2,0x79,0x18,0xc3,0xc5,0xf8,0x59,0x0a,0x48,0x8d,0x54,0x24,0x30};
    // Where the routine takes the state's velocity and axes, and the
    // suspension the strut's place and the centre of mass.
    constexpr unsigned char state[]={0x48,0x8b,0x49,0x10,0xc5,0x78,0x28,0x89,0x30,0x02,0x00,0x00,0xc5,0x78,0x28,0xa9,0x00,0x02,0x00,0x00};
    constexpr unsigned char places_base[]={0xbe,0x30,0x20,0x00,0x00};
    constexpr unsigned char place[]={0xc4,0xc1,0x78,0x28,0x84,0x37,0x40,0x08,0x00,0x00};
    constexpr unsigned char centre[]={0xc5,0xf8,0x5c,0x83,0x50,0x02,0x00,0x00};
    constexpr unsigned char load[]={0xc4,0xc1,0x7a,0x11,0x85,0xdc,0x00,0x00,0x00};
    constexpr unsigned char wheels[]={0x4c,0x63,0x40,0x64,0x49,0x83,0xf8,0x02};
    const auto at=[image](uintptr_t rva,const auto& bytes){return bytes_match(image+rva,bytes,sizeof(bytes));};
    return at(routine_rva,routine)&&at(site_rva-sizeof(before),before)&&at(site_rva+5,after)&&at(apply_rva,function)&&
        at(0x24f9c4f,state)&&at(0x519374a,places_base)&&at(0x51938a4,place)&&at(0x51938d0,centre)&&at(0x519385a,load)&&
        at(0x24f9c04,wheels);
}
void uninstall() noexcept {
    wanted_until.store(0,std::memory_order_release);
    wanted_wheel.store(0,std::memory_order_release);
    if(!patched)return;
    bool unclean=false;
    if(retarget_call(site,relay,target,unclean)){patched=false;hook_reason="unpatched";}
    else fatal=true;
    if(unclean)fatal=true;
    if(fatal&&patched)hook_reason="unpatch-conflict-pass-through";
}
// The relay page: a jmp qword ptr [rip+0] and its address.
bool prepare(uintptr_t image) noexcept {
    if(!signatures(image)){hook_reason="callsite-signature-mismatch";return false;}
    void* page=near_relay(image+site_rva);
    if(!page){hook_reason="no-rel32-relay";return false;}
    const auto hook=reinterpret_cast<uint64_t>(&apply);
    auto* code=static_cast<uint8_t*>(page);
    const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
    std::memcpy(code,jump.data(),jump.size());
    std::memcpy(code+jump.size(),&hook,8);
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,32)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&apply),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="relay-setup-failed";return false;}
    relay_page=page;target=image+apply_rva;site=image+site_rva;relay=reinterpret_cast<uintptr_t>(code);
    stock.store(reinterpret_cast<Apply>(target),std::memory_order_release);
    return true;
}
bool install(uintptr_t image) noexcept {
    if(fatal){uninstall();return false;}
    if(!relay_page){
        if(!prepare(image)){fatal=true;return false;}
    }else if(site!=image+site_rva){hook_reason="image-moved";fatal=true;uninstall();return false;}
    if(patched)return true;
    bool unclean=false;
    patched=retarget_call(site,target,relay,unclean);
    if(!patched||unclean){fatal=true;uninstall();hook_reason="callsite-race-or-protection";return false;}
    hook_reason="installed";
    return true;
}
}

void Aero::use(const AeroBook& book,bool file_ok) noexcept {
    try {
        book_=book;file_ok_=file_ok;view_.file_ok=file_ok;
        if(!view_.model)return;
        const auto at=book_.find(view_.model);
        if(patched)wanted_build.store(at!=book_.end()?pack_aero(at->second):0u,std::memory_order_release);
        if(at==book_.end())view_.applied=false;
    }catch(...){book_.clear();file_ok_=false;}
}
void Aero::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,bool record,bool change) noexcept {
    try {
        AeroView view{};view.file_ok=file_ok_;
        AeroBuild build{};std::optional<WheelSet> wheels;
        if(driver&&backend){
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            wheels=backend->observe_wheels(driver->vehicle);
            view.available=wheels.has_value();
            if(const auto at=book_.find(driver->model);at!=book_.end())build=at->second;
        }
        change_=change;
        if(wheels&&(record||(change&&changes_aero(build)))&&install(wheels->image)){
            wanted_build.store(pack_aero(build),std::memory_order_release);
            wanted_change.store(change,std::memory_order_release);
            wanted_until.store(GetTickCount64()+lease_ms,std::memory_order_release);
            wanted_wheel.store(wheels->first_wheel,std::memory_order_release);
            view.applied=change&&changes_aero(build);
        }else uninstall();
        view.failed=fatal;
        view_=view;
        report();
    }catch(...){uninstall();}
}
void Aero::idle() noexcept {
    if(!patched&&!view_.available)return;
    uninstall();view_={};view_.file_ok=file_ok_;view_.failed=fatal;report(true);
}
void Aero::report(bool force) noexcept {
    try {
        const auto now=GetTickCount64();if(!force&&now<next_report_)return;next_report_=now+250;
        std::vector<Sample> taken;Sample last{};
        AcquireSRWLockExclusive(&lock);
        for(;tail<head;++tail)taken.push_back(ring[tail%ring_size]);
        last=latest;
        ReleaseSRWLockExclusive(&lock);
        if(io::present(L"enable-trace-logs")&&!taken.empty()&&rows_<max_rows){
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!header_)rows<<"tick_ms,speed_mps,mass_kg,title_down_n,title_pitch_nm,front_n,rear_n,drag_n,pitch_nm,front_load_n,rear_load_n,changing\n";
            for(const auto& s:taken)rows<<s.tick<<','<<s.speed<<','<<s.mass<<','<<s.title_down<<','<<s.title_pitch<<','<<s.front<<','<<s.rear
                <<','<<s.drag<<','<<s.pitch<<','<<s.front_load<<','<<s.rear_load<<','<<change_<<'\n';
            if(io::append(dir_/("aero-trace-"+token_+".csv"),rows.str())){header_=true;rows_+=taken.size();}
        }
        const auto at=book_.find(view_.model);
        const AeroBuild build=at!=book_.end()?at->second:AeroBuild{};
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.aero.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason
           <<"\ninstalled="<<patched<<"\nfault="<<fatal<<"\nfile_ok="<<file_ok_<<"\nsetups="<<book_.size()
           <<"\nmodel="<<std::hex<<view_.model<<std::dec<<"\nparked="<<view_.parked
           <<"\nbuild=front:"<<build.front<<" rear:"<<build.rear<<"\nchange="<<change_
           <<"\ncalls="<<calls.load()<<"\nchanged="<<changed.load()<<"\nunreadable="<<unreadable.load()
           <<"\nlast=speed:"<<last.speed<<" mass:"<<last.mass<<" title_down:"<<last.title_down<<" front:"<<last.front<<" rear:"<<last.rear
           <<" drag:"<<last.drag<<" loads:"<<last.front_load<<'/'<<last.rear_load<<"\ntrace_rows="<<rows_<<'\n';
        (void)io::replace(dir_/"aero-status.txt",out.str());
    }catch(...){}
}
}

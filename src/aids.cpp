#include "aids_hook.hpp"
#include "call_patch.hpp"
#include "diagnostic_io.hpp"
#include "diff_probe.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <fstream>
#include <locale>
#include <sstream>
#include <vector>

namespace motorsport {
namespace {
namespace io=diagnostic_io;
// The per-wheel brake step 0x145192470 and its two calls, from the physics step
// 0x14026f7a0 and the second step 0x145190540, as in diff_probe.cpp.
constexpr uintptr_t loop_rva=0x5192470;
constexpr std::array<uintptr_t,2> site_rva{0x26fb13,0x5190b39};
// In the step: the velocity and the car's forward vector, in the world.
constexpr uintptr_t state_velocity=0x200,state_forward=0x230;
// On a wheel: its place, steering angle, tyre, its slip across (the tangent of
// the slip angle) and along, and drive.
constexpr uintptr_t wheel_x=0x1200,wheel_y=0x1204,wheel_ahead=0x11b4,wheel_angle=0x12bc,wheel_tyre=0xae0,
    wheel_across=0xb60,wheel_slip=0xb64,wheel_drive=0x1188,drive_share=0x8,drive_speed=0x14;
// The engine in the step's state, its speed (rad/s) and torque (N.m).
constexpr uintptr_t state_engine=0x2a0,engine_speed=0x34,engine_torque=0x3c,engine_limit=0x70,engine_idle=0x74,engine_runs=0xec,
    engine_cut=0x94,engine_sputtering=0x95;
constexpr uint64_t lease_ms=1000,fresh_ms=100,sample_ms=100,max_rows=36000;
constexpr int max_wheels=16;
constexpr size_t ring_size=64;

// Shared with the physics threads, which must outlive a hot reload.
std::atomic<uintptr_t> wanted_wheel{};
std::atomic<uint32_t> wanted_setup{};
std::atomic<uint64_t> wanted_until{};
std::atomic<float> share{1.f},force{0.f};
std::atomic<uintptr_t> braked{};
// Stage 9: per-wheel combined brake additions (ASM + opt-in brake-TCS + opt-in
// engine compression braking), single owner queried via stability_force(wheel).
std::array<std::atomic<uintptr_t>,max_wheels> wheel_braked{};
std::array<std::atomic<float>,max_wheels> wheel_brake_add{};
std::atomic<int> wanted_brake_tcs{},wanted_engine_brake{};
std::atomic<float> live_throttle{};
std::atomic<bool> live_clutch_open{};
std::atomic<uint64_t> brake_tcs_hits{},engine_brake_hits{};
std::atomic<uint64_t> stepped_at{};
std::atomic<uint64_t> calls{},cuts{},brakings{};
std::atomic<float> last_spin{},last_yaw{},last_asked{},last_speed{},last_steer{},last_power{};
// Tyre wear, kept by the physics step: new tyres when the wheels or the grades
// change or wear is off. Published for the grip routine by tyre.
std::atomic<uint32_t> wanted_grades{};
std::array<std::atomic<uintptr_t>,max_wheels> worn_tyre{};
std::array<std::atomic<float>,max_wheels> worn_factor{};
std::atomic<float> front_worn{},rear_worn{};
struct Wear {std::array<uintptr_t,max_wheels> wheel{};std::array<float,max_wheels> worn{};uint32_t grades{};};
Wear wear{};
SRWLOCK wear_lock=SRWLOCK_INIT;
// Litres burnt since the game started; the script thread takes them from the
// car's tank.
std::atomic<float> burnt{};
// What the title's engine does on its own, for the status and trace: the tank
// component's flags, and on the engine its cut, the low-fuel sputtering and the
// steps cut so far. The mod leaves an empty tank to the title.
std::atomic<uint32_t> tank_flags{};
std::atomic<float> last_rad_s{},last_torque{};
std::atomic<int> last_running{-1},last_sputtering{};
std::atomic<uint64_t> title_cuts{};
// The heading of each path's last step of the player's car, for the turning
// rate. One car, one step at a time, but on any physics thread.
std::array<std::atomic<float>,2> heading_angle{};
std::array<std::atomic<uint64_t>,2> heading_at{};
struct Sample {uint64_t tick{};float speed{},yaw{},steer{},spin{},share{},force{};int front{},right{};
               float rad_s{},torque{};int running{},cut{},sputtering{};uint32_t flags{};};
SRWLOCK lock=SRWLOCK_INIT;
std::array<Sample,ring_size> ring{};
uint64_t head{},tail{},last_sample{};
// Script thread only.
struct Site {uintptr_t at{};void* stub{};uint64_t original{},patched{};bool installed{};};
std::array<Site,2> sites{};
bool fatal{};
const char* hook_reason="not-installed";

struct Read {
    uintptr_t wheel{};
    float x{},y{},angle{},across{},slip{},share{},speed{};
    bool front{};
};
struct Motor {float rad_s{},torque{},idle_rad{},limit_rad{};int running{-1},cut{},sputtering{};};
// The player's car at one step. False when it is another car or cannot be read.
bool read_car(uintptr_t ctx,uintptr_t first,std::array<Read,max_wheels>& wheels,int& count,
              std::array<float,3>& velocity,std::array<float,3>& forward,Motor& motor) noexcept {
    __try {
        const auto vehicle=probe_at<uintptr_t>(ctx+8),state=probe_at<uintptr_t>(ctx+0x10);
        if(!vehicle||!state||!first||probe_at<uintptr_t>(vehicle+0x2e8)!=first)return false;
        count=probe_at<int>(vehicle+100);
        if(count<2||count>max_wheels)return false;
        for(int i=0;i<3;++i){velocity[size_t(i)]=probe_at<float>(state+state_velocity+uintptr_t(i)*4);
                             forward[size_t(i)]=probe_at<float>(state+state_forward+uintptr_t(i)*4);}
        for(int i=0;i<count;++i){
            Read& w=wheels[size_t(i)];
            w.wheel=probe_at<uintptr_t>(vehicle+0x2e8+uintptr_t(i)*8);
            if(!w.wheel)return false;
            w.front=probe_at<float>(w.wheel+wheel_ahead)>=0.f;
            w.x=probe_at<float>(w.wheel+wheel_x);w.y=probe_at<float>(w.wheel+wheel_y);
            w.angle=probe_at<float>(w.wheel+wheel_angle);w.slip=probe_at<float>(w.wheel+wheel_slip);
            w.across=probe_at<float>(w.wheel+wheel_across);
            const auto drive=probe_at<uintptr_t>(w.wheel+wheel_drive);
            w.share=drive?probe_at<float>(drive+drive_share):0.f;
            w.speed=drive?probe_at<float>(drive+drive_speed):0.f;
        }
        const auto engine=probe_at<uintptr_t>(state+state_engine);
        if(engine)motor={probe_at<float>(engine+engine_speed),probe_at<float>(engine+engine_torque),
                         probe_at<float>(engine+engine_idle),probe_at<float>(engine+engine_limit),
                         probe_at<uint8_t>(engine+engine_runs),
                         probe_at<uint8_t>(engine+engine_cut),probe_at<uint8_t>(engine+engine_sputtering)};
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Each tyre's wear from how far it slid this step.
void wear_tyres(const AidSetup& setup,const std::array<Read,max_wheels>& wheels,int count,float speed,float seconds) noexcept {
    if(!TryAcquireSRWLockExclusive(&wear_lock))return;
    const uint32_t grades=wanted_grades.load(std::memory_order_acquire);
    bool same=wear.grades==grades;
    for(int i=0;i<count&&same;++i)same=wear.wheel[size_t(i)]==wheels[size_t(i)].wheel;
    if(!same||!setup.wear){
        wear={};wear.grades=grades;
        for(int i=0;i<count;++i)wear.wheel[size_t(i)]=wheels[size_t(i)].wheel;
    }
    float front=0.f,rear=0.f;
    for(int i=0;i<max_wheels;++i){
        if(i<count&&setup.wear){
            const Read& w=wheels[size_t(i)];
            const int grade=int(w.front?grades&255u:(grades>>8)&255u);
            float& worn=wear.worn[size_t(i)];
            worn=worn_after(worn,slid_metres(w.slip,w.across,speed,seconds),grade,setup.wear);
            worn_factor[size_t(i)].store(worn_grip(worn),std::memory_order_relaxed);
            worn_tyre[size_t(i)].store(w.wheel+wheel_tyre,std::memory_order_release);
            float& most=w.front?front:rear;most=std::max(most,worn);
        }else worn_tyre[size_t(i)].store(0,std::memory_order_release);
    }
    front_worn.store(front,std::memory_order_relaxed);rear_worn.store(rear,std::memory_order_relaxed);
    ReleaseSRWLockExclusive(&wear_lock);
}
// Runs on a physics thread, before the brake step of every car.
void observe(uintptr_t ctx,uintptr_t entry_stack,uint32_t path) {
    if(path>1||GetTickCount64()>wanted_until.load(std::memory_order_acquire))return;
    std::array<Read,max_wheels> wheels{};int count=0;std::array<float,3> velocity{},forward{};Motor motor{};
    if(!read_car(ctx,wanted_wheel.load(std::memory_order_acquire),wheels,count,velocity,forward,motor))return;
    const float power=motor.torque*motor.rad_s;
    last_rad_s.store(motor.rad_s,std::memory_order_relaxed);last_torque.store(motor.torque,std::memory_order_relaxed);
    last_running.store(motor.running,std::memory_order_relaxed);
    last_sputtering.store(motor.sputtering,std::memory_order_relaxed);
    if(motor.cut)title_cuts.fetch_add(1,std::memory_order_relaxed);
    float seconds{};
    __try {seconds=probe_at<float>(entry_stack+probe_dt_at);}__except(EXCEPTION_EXECUTE_HANDLER){return;}
    const auto now=GetTickCount64();
    const auto setup=unpack_aids(wanted_setup.load(std::memory_order_acquire));
    calls.fetch_add(1,std::memory_order_relaxed);
    Motion m{};
    m.speed=velocity[0]*forward[0]+velocity[1]*forward[1]+velocity[2]*forward[2];
    float front_y{},rear_y{},spin{};int fronts{},rears{};
    for(int i=0;i<count;++i){
        const Read& w=wheels[size_t(i)];
        if(w.front){front_y+=w.y;m.steer+=w.angle;++fronts;}else{rear_y+=w.y;++rears;}
        // A driven wheel spinning the way it turns.
        if(w.share>0.f&&std::isfinite(w.slip)&&w.speed!=0.f)spin=std::max(spin,w.slip*(w.speed>0.f?1.f:-1.f));
    }
    if(!fronts||!rears)return;
    m.steer/=float(fronts);
    m.wheelbase=front_y/float(fronts)-rear_y/float(rears);
    const float heading=std::atan2(forward[1],forward[0]);
    const uint64_t at=heading_at[path].exchange(now,std::memory_order_acq_rel);
    const float before=heading_angle[path].exchange(heading,std::memory_order_acq_rel);
    if(at&&now-at<=fresh_ms&&seconds>0.001f&&seconds<0.1f){
        float turned=heading-before;
        while(turned>3.14159265f)turned-=6.2831853f;
        while(turned<-3.14159265f)turned+=6.2831853f;
        m.yaw_rate=turned/seconds;
    }else m.speed=0.f;
    const float ground=velocity[0]*forward[0]+velocity[1]*forward[1]+velocity[2]*forward[2];
    wear_tyres(setup,wheels,count,ground,seconds);
    last_power.store(std::isfinite(power)?power:0.f,std::memory_order_relaxed);
    if(const float litres=fuel_litres(power,seconds,setup.fuel);litres>0.f)burnt.fetch_add(litres,std::memory_order_relaxed);
    const float next=tcs_step(share.load(std::memory_order_relaxed),setup.tcs,spin,m.speed,seconds);
    share.store(next,std::memory_order_relaxed);
    if(next<0.99f)cuts.fetch_add(1,std::memory_order_relaxed);
    const auto brake=stability_brake(setup,m);
    uintptr_t wheel=0;
    if(brake.force>0.f)
        for(int i=0;i<count;++i){
            const Read& w=wheels[size_t(i)];
            if(w.front==brake.front&&(w.x>0.f)==brake.right){wheel=w.wheel;break;}
        }
    force.store(wheel?brake.force:0.f,std::memory_order_relaxed);
    braked.store(wheel,std::memory_order_release);
    if(wheel)brakings.fetch_add(1,std::memory_order_relaxed);
    // Stage 9: per-wheel brake additions (ASM + brake-TCS + compression braking).
    const int btcs=wanted_brake_tcs.load(std::memory_order_relaxed);
    const int ebrk=wanted_engine_brake.load(std::memory_order_relaxed);
    const float eng_b=motor.running==1?compression_brake_force(
        motor.rad_s,motor.idle_rad,motor.limit_rad,ground,
        live_throttle.load(std::memory_order_relaxed),
        live_clutch_open.load(std::memory_order_relaxed),ebrk):0.f;
    bool btcs_acted=false,ebrk_acted=false;
    for(int i=0;i<max_wheels;++i){
        if(i<count){
            const Read& w=wheels[size_t(i)];
            float add=(w.wheel==wheel)?brake.force:0.f;
            if(w.share>0.f){
                if(btcs>0&&std::isfinite(w.slip)&&w.speed!=0.f){
                    const float ws=w.slip*(w.speed>0.f?1.f:-1.f);
                    const float bt=brake_tcs_force(btcs,ws,ground);
                    if(bt>0.f){add+=bt;btcs_acted=true;}
                }
                if(eng_b>0.f){add+=eng_b;ebrk_acted=true;}
            }
            wheel_brake_add[size_t(i)].store(std::min(add,0.5f),std::memory_order_relaxed);
            wheel_braked[size_t(i)].store(add>0.f?w.wheel:0,std::memory_order_release);
        }else{
            wheel_brake_add[size_t(i)].store(0.f,std::memory_order_relaxed);
            wheel_braked[size_t(i)].store(0,std::memory_order_release);
        }
    }
    if(btcs_acted)brake_tcs_hits.fetch_add(1,std::memory_order_relaxed);
    if(ebrk_acted)engine_brake_hits.fetch_add(1,std::memory_order_relaxed);
    stepped_at.store(now,std::memory_order_release);
    last_spin.store(spin,std::memory_order_relaxed);last_yaw.store(m.yaw_rate,std::memory_order_relaxed);
    last_speed.store(m.speed,std::memory_order_relaxed);last_steer.store(m.steer,std::memory_order_relaxed);
    last_asked.store(m.speed>asm_min_speed&&m.wheelbase>0.5f?m.speed*std::tan(m.steer)/m.wheelbase:0.f,std::memory_order_relaxed);
    if(TryAcquireSRWLockExclusive(&lock)){
        if(now-last_sample>=sample_ms&&head-tail<ring_size){
            ring[head%ring_size]={now,m.speed,m.yaw_rate,m.steer,spin,next,wheel?brake.force:0.f,brake.front,brake.right,
                                  motor.rad_s,motor.torque,motor.running,motor.cut,motor.sputtering,tank_flags.load(std::memory_order_relaxed)};
            ++head;last_sample=now;
        }
        ReleaseSRWLockExclusive(&lock);
    }
}
bool installed_any() noexcept {return sites[0].installed||sites[1].installed;}
bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char before_full[]={0x28,0xc5,0x7a,0x11,0x4c,0x24,0x20,0xc5,0xfa,0x11,0x44,0x24,0x40,0xe8};
    constexpr unsigned char before_second[]={0x30,0xc5,0xfa,0x11,0x6c,0x24,0x28,0xc5,0xfa,0x11,0x7c,0x24,0x20,0xe8};
    constexpr unsigned char loop[]={0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x58,0x01,0x00,0x00};
    // Accept either untouched prologue or another mod's 12-byte E9 entry hook (e.g. Villain-FPV).
    uint8_t first{};
    const bool loop_ok=bytes_match(image+loop_rva,loop,sizeof(loop))||
        (bytes_match(image+loop_rva,&(first=0xe9),1)&&bytes_match(image+loop_rva+12,loop+12,sizeof(loop)-12));
    return bytes_match(image+site_rva[0]-13,before_full,sizeof(before_full))&&
        bytes_match(image+site_rva[1]-13,before_second,sizeof(before_second))&&loop_ok;
}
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
    wanted_until.store(0,std::memory_order_release);wanted_wheel.store(0,std::memory_order_release);
    for(auto& t:worn_tyre)t.store(0,std::memory_order_release);
    for(auto& a:heading_at)a.store(0,std::memory_order_release);
    braked.store(0,std::memory_order_release);force.store(0.f);share.store(1.f);
    for(auto& wb:wheel_braked)wb.store(0,std::memory_order_release);
    for(auto& wf:wheel_brake_add)wf.store(0.f,std::memory_order_relaxed);
    bool any=false,conflict=false;
    for(auto& site:sites){
        if(!site.installed)continue;
        any=true;bool unclean=false;
        if(swap_code_word(call_word_at(site.at),site.patched,site.original,unclean)||
           bytes_match(call_word_at(site.at),&site.original,sizeof(site.original)))site.installed=false;
        else conflict=true;
        if(unclean)fatal=true;
    }
    if(conflict){fatal=true;hook_reason="unpatch-conflict-pass-through";}
    else if(any&&!fatal)hook_reason="unpatched";
}
bool install(uintptr_t image) noexcept {
    if(fatal){uninstall();return false;}
    if(installed_any())return sites[0].installed&&sites[1].installed&&sites[0].at==image+site_rva[0];
    if(!sites[0].stub){
        if(!signatures(image)){hook_reason="callsite-signature-mismatch";fatal=true;return false;}
        for(uint32_t path=0;path<2;++path)
            if(!prepare(sites[path],image+site_rva[path],path,image+loop_rva)){hook_reason="stub-setup-failed";fatal=true;return false;}
        HMODULE pinned{};
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                               reinterpret_cast<LPCWSTR>(&observe),&pinned)){hook_reason="module-pin-failed";fatal=true;return false;}
    }else if(sites[0].at!=image+site_rva[0]){hook_reason="image-moved";fatal=true;return false;}
    for(auto& site:sites){
        bool unclean=false;
        site.installed=swap_code_word(call_word_at(site.at),site.original,site.patched,unclean);
        if(!site.installed||unclean){fatal=true;uninstall();hook_reason="callsite-race-or-protection";return false;}
    }
    hook_reason="installed";
    return true;
}
// The tank component's tanks: capacity and level of each.
struct Tanks {int count{};uintptr_t array{};std::array<float,max_tanks> capacity{},level{};};
bool read_tanks(uintptr_t component,Tanks& out) noexcept {
    uint32_t count{};
    if(!component||!TopSpeedBackend::copy(component+0xc4,&count,sizeof(count))||count<1||count>uint32_t(max_tanks)||
       !TopSpeedBackend::copy(component+0xc8,&out.array,sizeof(out.array))||!out.array)return false;
    for(uint32_t i=0;i<count;++i){
        std::array<float,2> pair{};
        if(!TopSpeedBackend::copy(out.array+uintptr_t(i)*tank_stride,pair.data(),sizeof(pair))||
           !(pair[0]>0.f&&pair[0]<5000.f)||!(pair[1]>=0.f&&pair[1]<=pair[0]+0.5f))return false;
        out.capacity[i]=pair[0];out.level[i]=pair[1];
    }
    out.count=int(count);return true;
}
bool write_level(const Tanks& tanks,int i,float level) noexcept {
    __try {
        const uintptr_t tank=tanks.array+uintptr_t(i)*tank_stride;
        *reinterpret_cast<float*>(tank+4)=level;
        // The title's own setter notes whether the level rose.
        *reinterpret_cast<uint8_t*>(tank+0x11)=0;
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}

float tyre_wear_grip(uintptr_t tyre) noexcept {
    if(!tyre||GetTickCount64()>wanted_until.load(std::memory_order_relaxed))return 1.f;
    for(size_t i=0;i<worn_tyre.size();++i)
        if(worn_tyre[i].load(std::memory_order_acquire)==tyre)return worn_factor[i].load(std::memory_order_relaxed);
    return 1.f;
}
float traction_share() noexcept {
    const auto now=GetTickCount64();
    if(now-stepped_at.load(std::memory_order_acquire)>fresh_ms||now>wanted_until.load(std::memory_order_relaxed))return 1.f;
    return share.load(std::memory_order_relaxed);
}
float stability_force(uintptr_t wheel) noexcept {
    const auto now=GetTickCount64();
    if(!wheel||now-stepped_at.load(std::memory_order_acquire)>fresh_ms||
       now>wanted_until.load(std::memory_order_relaxed))return 0.f;
    for(size_t i=0;i<wheel_braked.size();++i){
        if(wheel_braked[i].load(std::memory_order_acquire)==wheel)
            return wheel_brake_add[i].load(std::memory_order_relaxed);
    }
    return 0.f;
}

void DrivingAids::set_drivetrain_extras(int brake_tcs,int engine_brake,float throttle,bool clutch_open) noexcept {
    extra_brake_tcs_=std::clamp(brake_tcs,0,aid_max);
    extra_engine_brake_=std::clamp(engine_brake,0,100);
    wanted_brake_tcs.store(extra_brake_tcs_,std::memory_order_relaxed);
    wanted_engine_brake.store(extra_engine_brake_,std::memory_order_relaxed);
    live_throttle.store(std::isfinite(throttle)?std::clamp(throttle,0.f,1.f):0.f,std::memory_order_relaxed);
    live_clutch_open.store(clutch_open,std::memory_order_relaxed);
}

void DrivingAids::activity(uint64_t& cut,uint64_t& braked_now) noexcept {
    cut=cuts.load(std::memory_order_relaxed);braked_now=brakings.load(std::memory_order_relaxed);
}
void DrivingAids::use(const std::map<uint64_t,AidSetup>& book,bool file_ok) noexcept {
    try {
        book_=book;file_ok_=file_ok;view_.file_ok=file_ok;
        if(!view_.model)return;
        const auto saved=book_.find(view_.model);
        view_.setup=saved!=book_.end()?saved->second:AidSetup{};
        wanted_setup.store(pack_aids(view_.setup),std::memory_order_release);
    }catch(...){file_ok_=false;}
}
bool DrivingAids::fuel_level(uintptr_t component,float& litres,float& size) noexcept {
    Tanks tanks{};
    if(!read_tanks(component,tanks))return false;
    litres=0.f;size=0.f;
    for(int i=0;i<tanks.count;++i){litres+=tanks.level[size_t(i)];size+=tanks.capacity[size_t(i)];}
    return true;
}
// Takes what was burnt from the car's tanks, the first first, while fuel use is
// on; turned off, the tanks are filled back to what they held before.
void DrivingAids::fuel(uintptr_t component,bool on,float level) noexcept {
    uint32_t flags{};
    tank_flags.store(component&&TopSpeedBackend::copy(component+0x10,&flags,sizeof(flags))?flags:0,std::memory_order_relaxed);
    Tanks tanks{};
    const float total=burnt.load(std::memory_order_relaxed);
    const float spent=std::max(0.f,total-taken_);
    taken_=total;
    view_fuel_=0.f;view_tank_=0.f;used_litres_=0.f;
    if(!read_tanks(component,tanks))return;
    auto held=std::find_if(held_.begin(),held_.end(),[component](const Held& h){return h.component==component;});
    if(on&&held==held_.end()){
        held=std::find_if(held_.begin(),held_.end(),[](const Held& h){return !h.component;});
        if(held==held_.end())held=held_.begin();
        *held={component,tanks.count,tanks.level};
    }
    if(!on&&held!=held_.end()){
        for(int i=0;i<tanks.count&&i<held->count;++i)
            if(tanks.level[size_t(i)]<held->level[size_t(i)]&&write_level(tanks,i,held->level[size_t(i)]))tanks.level[size_t(i)]=held->level[size_t(i)];
        *held={};held=held_.end();
    }
    float left=on?spent:0.f;
    // For a check of a low or empty tank (marker enable-test-fuel): held at
    // that share of what it takes.
    if(on&&level>=0.f){
        left=0.f;
        for(int i=0;i<tanks.count;++i){
            const float held_at=tanks.capacity[size_t(i)]*std::min(level,1.f);
            if(write_level(tanks,i,held_at))tanks.level[size_t(i)]=held_at;
        }
    }
    for(int i=0;i<tanks.count&&left>0.f;++i){
        const float take=std::min(left,tanks.level[size_t(i)]);
        if(take>0.f&&write_level(tanks,i,tanks.level[size_t(i)]-take)){tanks.level[size_t(i)]-=take;left-=take;}
        else if(take>0.f)break;
    }
    for(int i=0;i<tanks.count;++i){view_fuel_+=tanks.level[size_t(i)];view_tank_+=tanks.capacity[size_t(i)];}
    if(held!=held_.end())
        for(int i=0;i<tanks.count&&i<held->count;++i)used_litres_+=std::max(0.f,held->level[size_t(i)]-tanks.level[size_t(i)]);
}
// The share in enable-test-fuel, -1 without the marker or a share in it.
float DrivingAids::test_fuel(bool marked) noexcept {
    if(!marked)return -1.f;
    try {std::ifstream in(dir_/L"enable-test-fuel");in.imbue(std::locale::classic());float share_{};
         return in>>share_&&share_>=0.f&&share_<=1.f?share_:-1.f;}catch(...){return -1.f;}
}
void DrivingAids::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,const TyreSetup& grades,bool test) noexcept {
    try {
        AidView view{};view.file_ok=file_ok_;
        wanted_grades.store(pack_tyres(grades),std::memory_order_release);
        std::optional<WheelSet> wheels;
        if(driver&&backend){
            view.model=driver->model;
            view.parked=driver->speed_mps>=0.f&&driver->speed_mps<=0.5f;
            wheels=backend->observe_wheels(driver->vehicle);
            view.available=wheels.has_value();
            if(const auto saved=book_.find(driver->model);saved!=book_.end())view.setup=saved->second;
            const auto tank=backend->observe_fuel(driver->vehicle);
            fuel(tank?*tank:0,view.setup.fuel>0,test_fuel(test));
            view.fuel_litres=view_fuel_;view.tank_litres=view_tank_;
        }
        if(view.available&&(any_aid(view.setup)||extra_brake_tcs_>0||extra_engine_brake_>0)&&install(wheels->image)){
            wanted_setup.store(pack_aids(view.setup),std::memory_order_release);
            wanted_wheel.store(wheels->first_wheel,std::memory_order_release);
            wanted_until.store(GetTickCount64()+lease_ms,std::memory_order_release);
            installed_=true;
        }else {uninstall();installed_=false;}
        view.front_wear=front_worn.load(std::memory_order_relaxed);view.rear_wear=rear_worn.load(std::memory_order_relaxed);
        view.failed=fatal;
        view_=view;
        report();
    }catch(...){idle();}
}
void DrivingAids::idle() noexcept {
    if(!installed_any()&&!view_.available)return;
    uninstall();installed_=false;view_={};view_.file_ok=file_ok_;view_.failed=fatal;report(true);
}
void DrivingAids::report(bool force_now) noexcept {
    try {
        const auto now=GetTickCount64();if(!force_now&&now<next_report_)return;next_report_=now+250;
        std::vector<Sample> taken;
        AcquireSRWLockExclusive(&lock);
        for(;tail<head;++tail)taken.push_back(ring[tail%ring_size]);
        ReleaseSRWLockExclusive(&lock);
        if(io::present(L"enable-trace-logs")&&!taken.empty()&&rows_<max_rows){
            std::ostringstream rows;rows.imbue(std::locale::classic());
            if(!header_)rows<<"tick_ms,speed_mps,yaw_rad_s,steer_rad,spin,torque_share,brake_force,brake_front,brake_right,engine_rad_s,engine_torque,engine_running,engine_cut,sputtering,component_flags\n";
            for(const auto& s:taken)rows<<s.tick<<','<<s.speed<<','<<s.yaw<<','<<s.steer<<','<<s.spin<<','<<s.share<<','<<s.force<<','<<s.front<<','<<s.right
                <<','<<s.rad_s<<','<<s.torque<<','<<s.running<<','<<s.cut<<','<<s.sputtering<<','<<s.flags<<'\n';
            if(io::append(dir_/("aids-trace-"+token_+".csv"),rows.str())){header_=true;rows_+=taken.size();}
        }
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<"schema=motorsport.aids.v1\npid="<<GetCurrentProcessId()<<"\ntoken="<<token_<<"\nhook="<<hook_reason
           <<"\ninstalled="<<sites[0].installed<<';'<<sites[1].installed<<"\nfault="<<fatal<<"\nfile_ok="<<file_ok_<<"\nsetups="<<book_.size()
           <<"\nmodel="<<std::hex<<view_.model<<std::dec<<"\nparked="<<view_.parked
           <<"\ntcs="<<view_.setup.tcs<<"\noversteer="<<view_.setup.oversteer<<"\nundersteer="<<view_.setup.understeer
           <<"\ncalls="<<calls.load()<<"\ncuts="<<cuts.load()<<"\nbrakings="<<brakings.load()
           <<"\nbrake_tcs="<<extra_brake_tcs_<<"\nbrake_tcs_hits="<<brake_tcs_hits.load()
           <<"\nengine_brake="<<extra_engine_brake_<<"\nengine_brake_hits="<<engine_brake_hits.load()
           <<"\nspeed="<<last_speed.load()<<"\nyaw="<<last_yaw.load()<<"\nasked="<<last_asked.load()<<"\nsteer="<<last_steer.load()
           <<"\nspin="<<last_spin.load()<<"\ntorque_share="<<share.load()<<"\nbrake_force="<<force.load()
           <<"\nwear="<<view_.setup.wear<<"\nfuel="<<view_.setup.fuel<<"\nfront_worn="<<front_worn.load()<<"\nrear_worn="<<rear_worn.load()
           <<"\npower_w="<<last_power.load()<<"\nburnt_l="<<burnt.load()<<"\ntank_l="<<view_.tank_litres<<"\nfuel_l="<<view_.fuel_litres
           <<"\nused_l="<<used_litres_<<"\nengine_rad_s="<<last_rad_s.load()<<"\nengine_torque="<<last_torque.load()
           <<"\nengine_running="<<last_running.load()<<"\ncomponent_flags="<<tank_flags.load()
           <<"\nsputtering="<<last_sputtering.load()<<"\ntitle_cuts="<<title_cuts.load()<<"\ntrace_rows="<<rows_<<'\n';
        (void)io::replace(dir_/"aids-status.txt",out.str());
    }catch(...){}
}
}

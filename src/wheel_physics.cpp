#include "wheel_physics.hpp"
#include "call_patch.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace motorsport::wheel {
namespace {

// Single verified callsite of the final tyre-solver commit routine (1.0.2.1).
// FUN_1424f83f0 converges the tyre force, clamps and scales it, then calls
// FUN_1450a4da0 once per wheel per substep at 0x1424f92f5.
constexpr uintptr_t commit_site_rva=0x24f92f5;
constexpr uintptr_t commit_target_rva=0x50a4da0;
constexpr uintptr_t material_mgr_rva=0xa9b33c0;
constexpr uint64_t lease_ms=1000;
constexpr size_t surface_cache_len=2048;

// Exact Win64 ABI verified from 0x1424f92d2..0x1424f92fa and 0x1450a4da0..0x1450a4e0f.
using CommitFn=void(*)(uintptr_t ctx,int32_t wheel_idx,void* result,void* slip,void* vel,float* spin,float dt);

bool ptr_ok(uintptr_t p) noexcept {return p>=0x10000ULL&&p<0x800000000000ULL;}

template<class T>
bool safe_read(uintptr_t addr,T& out) noexcept {
    if(!ptr_ok(addr)||sizeof(T)>0x800000000000ULL-addr)return false;
    __try {
        std::memcpy(&out,reinterpret_cast<const void*>(addr),sizeof(T));
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){
        return false;
    }
}

bool safe_read_bytes(uintptr_t addr,void* out,size_t n) noexcept {
    if(!ptr_ok(addr)||n>0x800000000000ULL-addr)return false;
    __try {
        std::memcpy(out,reinterpret_cast<const void*>(addr),n);
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){
        return false;
    }
}

// Shared with physics threads; module is pinned once a relay is installed.
std::atomic<CommitFn> stock{};
std::atomic<uintptr_t> image_base{};
std::atomic<uint64_t> lease_until{};
std::atomic<uint64_t> vehicle_gen{};
std::atomic<int> wanted_count{};
std::array<std::atomic<uintptr_t>,max_physics_wheels> wanted_wheels{};
std::atomic<uint32_t> rest_load_bits{};
std::atomic<uint64_t> total_calls{};
std::atomic<uint64_t> last_commit_ms{};

// Lock-free surface-group cache indexed by masked GTA VI material index.
// 0 = uncached; 1..8 = uint8_t(Surface) + 1.
std::array<std::atomic<uint8_t>,surface_cache_len> surface_cache{};

struct SlotRecord {
    std::atomic<uint32_t> seq{};
    TyreWheelInput data{};
    uint64_t gen{};
    uint64_t at_ms{};
};
std::array<SlotRecord,max_physics_wheels> slots{};
std::array<CompressionTracker,max_physics_wheels> comp_trackers{};
std::array<uint64_t,max_physics_wheels> tracker_gen{};

// Script-thread-only hook installation state.
uintptr_t site_addr{},relay_addr{},target_addr{};
void* relay_page{};
bool patched{},fatal{};
const char* hook_reason="not-installed";
uintptr_t published_first{};
uint64_t published_model{};
int published_count{};
float learned_rest_load{};

float load_f32(const std::atomic<uint32_t>& a) noexcept {
    float v{};
    const uint32_t bits=a.load(std::memory_order_relaxed);
    std::memcpy(&v,&bits,sizeof(v));
    return v;
}
void store_f32(std::atomic<uint32_t>& a,float v) noexcept {
    uint32_t bits{};
    std::memcpy(&bits,&v,sizeof(bits));
    a.store(bits,std::memory_order_relaxed);
}

Surface resolve_surface_fast(uintptr_t base,uintptr_t wheel) noexcept {
    if(!ptr_ok(base))return Surface::unknown;
    uint64_t descriptor{},raw{};
    // Verified 1.0.2.1 contact-record-relative offsets (+0x120 / +0x128).
    if(!safe_read(wheel+0x120,descriptor)||!safe_read(wheel+0x128,raw)||raw!=(descriptor&0xffffu))
        return Surface::unknown;
    uintptr_t mgr{};
    uint64_t mask{};
    uint32_t count{};
    if(!safe_read(base+material_mgr_rva,mgr)||!safe_read(mgr+0x10,mask)||!safe_read(mgr+0x18,count)||
       !mask||!count||count>65536)return Surface::unknown;
    const uint64_t index=raw&mask;
    if(index>=count)return Surface::unknown;
    if(index<surface_cache_len){
        const uint8_t cached=surface_cache[size_t(index)].load(std::memory_order_relaxed);
        if(cached)return static_cast<Surface>(cached-1);
    }
    uint32_t stride{};
    uintptr_t entries{},name_ptr{};
    if(!safe_read(mgr+0x1c,stride)||!safe_read(mgr+0x20,entries)||stride<32||stride>4096)
        return Surface::unknown;
    if(!safe_read(entries+uintptr_t(index)*stride+0x18,name_ptr))return Surface::unknown;
    char buf[64]{};
    if(!safe_read_bytes(name_ptr,buf,sizeof(buf)))return Surface::unknown;
    size_t len=0;
    while(len<sizeof(buf)&&buf[len]!='\0')++len;
    if(len==0)return Surface::unknown;
    const Surface kind=classify_surface(std::string_view(buf,len));
    if(index<surface_cache_len)
        surface_cache[size_t(index)].store(static_cast<uint8_t>(static_cast<uint8_t>(kind)+1),std::memory_order_relaxed);
    return kind;
}

float read_friction_scalar(uintptr_t wheel,uintptr_t ptr_offset) noexcept {
    uintptr_t p{};
    float v{};
    if(!safe_read(wheel+ptr_offset,p)||!safe_read(p+0x10,v)||!std::isfinite(v))return 0.f;
    return v;
}

void commit_hook(uintptr_t ctx,int32_t wheel_idx,void* result,void* slip,void* vel,float* spin,float dt) noexcept {
    const auto original=stock.load(std::memory_order_acquire);
    original(ctx,wheel_idx,result,slip,vel,spin,dt);

    const uint64_t until=lease_until.load(std::memory_order_acquire);
    if(!until)return;
    const int n=wanted_count.load(std::memory_order_relaxed);
    if(n<=0||wheel_idx<0||wheel_idx>=max_physics_wheels)return;
    const uint64_t now=GetTickCount64();
    if(now>until)return;

    uintptr_t sim{},wheel{};
    if(!safe_read(ctx+0x8,sim)||!safe_read(sim+0x2e8+uintptr_t(wheel_idx)*8,wheel)||!ptr_ok(wheel))
        return;

    int matched=-1;
    for(int i=0;i<n&&i<max_physics_wheels;++i){
        if(wanted_wheels[size_t(i)].load(std::memory_order_relaxed)==wheel){matched=i;break;}
    }
    if(matched<0)return;

    const uint64_t gen=vehicle_gen.load(std::memory_order_acquire);
    TyreWheelInput w{};
    uint32_t flags{},touching{};
    float x{},axle_sign{},force_lat{},force_long{},slip_lat{},slip_long{},peak_lat{},load_n{},comp{},integrity{},grip_scale{},temp{},vlong{};
    if(!safe_read(wheel+0x1198,flags)||!safe_read(wheel+0xa0,touching))return;
    w.valid=true;
    w.contact=touching!=0;
    w.steered=(flags&0x8u)!=0;
    if(safe_read(wheel+0x1200,x)&&std::isfinite(x))w.x=x;
    if(safe_read(wheel+0x11b4,axle_sign)&&std::isfinite(axle_sign))w.front=axle_sign>0.f;
    if(safe_read(wheel+0xb40,force_lat)&&std::isfinite(force_lat))w.force_lat=force_lat;
    if(safe_read(wheel+0xb44,force_long)&&std::isfinite(force_long))w.force_long=force_long;
    if(safe_read(wheel+0xb60,slip_lat)&&std::isfinite(slip_lat))w.slip_lat=slip_lat;
    if(safe_read(wheel+0xb64,slip_long)&&std::isfinite(slip_long))w.slip_long=slip_long;
    if(safe_read(wheel+0xb70,peak_lat)&&std::isfinite(peak_lat))w.peak_lat=peak_lat;
    if(safe_read(wheel+0xbbc,load_n)&&std::isfinite(load_n))w.load=load_n;
    if(safe_read(wheel+0x12d0,integrity)&&std::isfinite(integrity))w.integrity=integrity;
    if(safe_read(wheel+0xbe0,grip_scale)&&std::isfinite(grip_scale))w.grip_scale=grip_scale;
    if(safe_read(wheel+0xbd8,temp)&&std::isfinite(temp)&&temp>=0.f&&temp<2000.f)w.temp=temp;
    if(safe_read(wheel+0xb94,vlong)&&std::isfinite(vlong)&&std::abs(vlong)<300.f)w.wheel_speed=vlong;
    w.road_mu=read_friction_scalar(wheel,0xae0);
    w.active_mu=read_friction_scalar(wheel,0xae8);
    if(w.contact)w.surface=resolve_surface_fast(image_base.load(std::memory_order_relaxed),wheel);

    if(safe_read(wheel+0x80,comp)&&std::isfinite(comp)){
        w.comp=comp;
        auto& tracker=comp_trackers[size_t(matched)];
        if(tracker_gen[size_t(matched)]!=gen){
            tracker.reset();
            tracker_gen[size_t(matched)]=gen;
        }
        w.comp_vel=tracker.update(comp,dt,now);
    }

    auto& rec=slots[size_t(matched)];
    const uint32_t s=rec.seq.load(std::memory_order_relaxed);
    rec.seq.store(s+1,std::memory_order_release);
    rec.data=w;
    rec.gen=gen;
    rec.at_ms=now;
    rec.seq.store(s+2,std::memory_order_release);

    last_commit_ms.store(now,std::memory_order_release);
    total_calls.fetch_add(1,std::memory_order_relaxed);
}

bool signatures(uintptr_t image) noexcept {
    constexpr unsigned char before[]={0xc4,0xc1,0x78,0x59,0x07,0xc4,0xc1,0x78,0x29,0x07,0xe8};
    constexpr unsigned char after[]={0x48,0xff,0xc3,0x49,0x81,0xc6,0xf0,0x00,0x00,0x00};
    constexpr unsigned char prologue[]={0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0xb8};
    const auto at=[image](uintptr_t rva,const auto& bytes){return bytes_match(image+rva,bytes,sizeof(bytes));};
    return at(commit_site_rva-10,before)&&at(commit_site_rva+5,after)&&at(commit_target_rva,prologue);
}

void uninstall() noexcept {
    lease_until.store(0,std::memory_order_release);
    wanted_count.store(0,std::memory_order_release);
    for(auto& w:wanted_wheels)w.store(0,std::memory_order_relaxed);
    published_first=0;published_model=0;published_count=0;learned_rest_load=0.f;
    store_f32(rest_load_bits,0.f);
    if(!patched)return;
    bool unclean=false;
    if(retarget_call(site_addr,relay_addr,target_addr,unclean))patched=false;
    else fatal=true;
    if(unclean)fatal=true;
    if(fatal&&patched)hook_reason="unpatch-conflict-pass-through";
    else if(!fatal)hook_reason="unpatched";
}

bool prepare(uintptr_t image) noexcept {
    if(!signatures(image)){hook_reason="callsite-signature-mismatch";return false;}
    void* page=near_relay(image+commit_site_rva);
    if(!page){hook_reason="no-rel32-relay";return false;}
    const auto hook=reinterpret_cast<uint64_t>(&commit_hook);
    auto* code=static_cast<uint8_t*>(page);
    const std::array<uint8_t,6> jump{0xff,0x25,0,0,0,0};
    std::memcpy(code,jump.data(),jump.size());
    std::memcpy(code+jump.size(),&hook,8);
    DWORD old{};HMODULE pinned{};
    if(!VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)||!FlushInstructionCache(GetCurrentProcess(),page,32)||
       !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(&commit_hook),&pinned)){
        VirtualFree(page,0,MEM_RELEASE);hook_reason="relay-setup-failed";return false;
    }
    relay_page=page;
    target_addr=image+commit_target_rva;
    site_addr=image+commit_site_rva;
    relay_addr=reinterpret_cast<uintptr_t>(code);
    stock.store(reinterpret_cast<CommitFn>(target_addr),std::memory_order_release);
    image_base.store(image,std::memory_order_release);
    return true;
}

bool ensure_installed(uintptr_t image) noexcept {
    if(fatal){uninstall();return false;}
    if(!relay_page){
        if(!prepare(image)){fatal=true;return false;}
    }else if(site_addr!=image+commit_site_rva){
        hook_reason="image-moved";fatal=true;uninstall();return false;
    }
    if(patched)return true;
    bool unclean=false;
    patched=retarget_call(site_addr,target_addr,relay_addr,unclean);
    if(!patched||unclean){
        fatal=true;uninstall();hook_reason="callsite-race-or-protection";return false;
    }
    hook_reason="installed";
    return true;
}

} // namespace

void WheelPhysics::tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend) noexcept {
    try {
        if(!driver||!backend){
            lease_until.store(0,std::memory_order_release);
            wanted_count.store(0,std::memory_order_release);
            published_first=0;published_model=0;published_count=0;learned_rest_load=0.f;
            store_f32(rest_load_bits,0.f);
            return;
        }
        const auto set=backend->observe_wheels(driver->vehicle);
        if(!set||!ptr_ok(set->image)||!ptr_ok(set->component)||!ptr_ok(set->first_wheel)){
            lease_until.store(0,std::memory_order_release);
            return;
        }
        int count{};
        uintptr_t list{};
        if(!TopSpeedBackend::copy(set->component+0x94,&count,sizeof(count))||count<1||count>max_physics_wheels||
           !TopSpeedBackend::copy(set->component+0x98,&list,sizeof(list))||!ptr_ok(list)){
            lease_until.store(0,std::memory_order_release);
            return;
        }
        std::array<uintptr_t,max_physics_wheels> ptrs{};
        for(int i=0;i<count;++i){
            uintptr_t w{};
            if(!TopSpeedBackend::copy(list+uintptr_t(i)*8,&w,sizeof(w))||!ptr_ok(w)||(i==0&&w!=set->first_wheel))
                return;
            for(int j=0;j<i;++j)if(ptrs[size_t(j)]==w)return;
            ptrs[size_t(i)]=w;
        }
        if(!ensure_installed(set->image))return;

        const bool changed=set->first_wheel!=published_first||driver->model!=published_model||count!=published_count;
        if(changed){
            vehicle_gen.fetch_add(1,std::memory_order_acq_rel);
            published_first=set->first_wheel;
            published_model=driver->model;
            published_count=count;
            learned_rest_load=0.f;
            store_f32(rest_load_bits,0.f);
        }
        for(int i=0;i<max_physics_wheels;++i)
            wanted_wheels[size_t(i)].store(i<count?ptrs[size_t(i)]:0,std::memory_order_relaxed);
        wanted_count.store(count,std::memory_order_release);
        lease_until.store(GetTickCount64()+lease_ms,std::memory_order_release);

        // Learn static per-wheel front load while nearly stationary on level ground.
        if(driver->speed_mps>=0.f&&driver->speed_mps<1.5f){
            float sum=0.f;int front_n=0;
            for(int i=0;i<count;++i){
                uint32_t flags{},touching{};
                float axle_sign{},load_n{};
                if(TopSpeedBackend::copy(ptrs[size_t(i)]+0x1198,&flags,sizeof(flags))&&
                   TopSpeedBackend::copy(ptrs[size_t(i)]+0xa0,&touching,sizeof(touching))&&touching&&
                   TopSpeedBackend::copy(ptrs[size_t(i)]+0x11b4,&axle_sign,sizeof(axle_sign))&&
                   ((flags&0x8u)||axle_sign>0.f)&&
                   TopSpeedBackend::copy(ptrs[size_t(i)]+0xbbc,&load_n,sizeof(load_n))&&
                   std::isfinite(load_n)&&load_n>200.f&&load_n<100000.f){
                    sum+=load_n;++front_n;
                }
            }
            if(front_n>0){
                const float avg=sum/float(front_n);
                learned_rest_load=learned_rest_load>100.f?(learned_rest_load*0.85f+avg*0.15f):avg;
                store_f32(rest_load_bits,learned_rest_load);
            }
        }
    }catch(...){
        lease_until.store(0,std::memory_order_release);
    }
}

void WheelPhysics::idle() noexcept {
    uninstall();
}

bool WheelPhysics::read_axle(uint64_t now_ms,uint64_t max_age_ms,TyreAxleState& out,uint64_t& age_ms) const noexcept {
    out={};
    age_ms=UINT64_MAX;
    const uint64_t until=lease_until.load(std::memory_order_acquire);
    const int count=wanted_count.load(std::memory_order_acquire);
    if(!until||now_ms>until||count<=0||count>max_physics_wheels)return false;
    const uint64_t gen=vehicle_gen.load(std::memory_order_acquire);
    const uint64_t last=last_commit_ms.load(std::memory_order_acquire);
    if(!last||now_ms<last||now_ms-last>max_age_ms)return false;
    age_ms=now_ms-last;

    std::array<TyreWheelInput,max_physics_wheels> snap{};
    int valid_count=0;
    for(int i=0;i<count;++i){
        const auto& rec=slots[size_t(i)];
        for(int attempt=0;attempt<4;++attempt){
            const uint32_t s1=rec.seq.load(std::memory_order_acquire);
            if(s1&1u)continue;
            const TyreWheelInput copy_w=rec.data;
            const uint64_t copy_gen=rec.gen;
            const uint64_t copy_ms=rec.at_ms;
            const uint32_t s2=rec.seq.load(std::memory_order_acquire);
            if(s1==s2){
                if(copy_gen==gen&&copy_ms&&now_ms>=copy_ms&&now_ms-copy_ms<=max_age_ms&&copy_w.valid){
                    snap[size_t(valid_count++)]=copy_w;
                }
                break;
            }
        }
    }
    if(valid_count==0)return false;
    out=aggregate_front_axle(snap.data(),valid_count,load_f32(rest_load_bits));
    return out.valid||out.any_contact;
}

bool WheelPhysics::read_corners(uint64_t now_ms,uint64_t max_age_ms,std::array<TyreWheelInput,4>& out,int& valid_count) const noexcept {
    out={};
    valid_count=0;
    const uint64_t until=lease_until.load(std::memory_order_acquire);
    const int count=wanted_count.load(std::memory_order_acquire);
    if(!until||now_ms>until||count<=0||count>max_physics_wheels)return false;
    const uint64_t gen=vehicle_gen.load(std::memory_order_acquire);
    const uint64_t last=last_commit_ms.load(std::memory_order_acquire);
    if(!last||now_ms<last||now_ms-last>max_age_ms)return false;

    std::array<TyreWheelInput,max_physics_wheels> snap{};
    int n=0;
    for(int i=0;i<count;++i){
        const auto& rec=slots[size_t(i)];
        for(int attempt=0;attempt<4;++attempt){
            const uint32_t s1=rec.seq.load(std::memory_order_acquire);
            if(s1&1u)continue;
            const TyreWheelInput copy_w=rec.data;
            const uint64_t copy_gen=rec.gen;
            const uint64_t copy_ms=rec.at_ms;
            const uint32_t s2=rec.seq.load(std::memory_order_acquire);
            if(s1==s2){
                if(copy_gen==gen&&copy_ms&&now_ms>=copy_ms&&now_ms-copy_ms<=max_age_ms&&copy_w.valid){
                    snap[size_t(n++)]=copy_w;
                }
                break;
            }
        }
    }
    if(n==0)return false;
    valid_count=map_wheel_corners(snap.data(),n,out);
    return valid_count>0;
}

PhysicsStatus WheelPhysics::status(uint64_t now_ms) const noexcept {
    PhysicsStatus s{};
    s.installed=patched;
    s.fault=fatal;
    s.reason=hook_reason;
    s.calls=total_calls.load(std::memory_order_relaxed);
    s.wheels=wanted_count.load(std::memory_order_relaxed);
    s.rest_load=load_f32(rest_load_bits);
    (void)read_axle(now_ms,ForceGuard::stale_ms,s.axle,s.age_ms);
    return s;
}

}

#pragma once
// Script-thread observation only. Candidate fields are deliberately kept separate
// from the driving model until checked on this title build. No pointer escapes.
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <utility>

namespace motorsport::contact {
using Value=std::optional<float>;
struct Wheel {
    int16_t id{};
    uint32_t flags{};
    std::optional<bool> contact;
    std::string material;
    std::optional<uint32_t> material_index;
    Value force0,force1,depth;
    Value x, forward, steer, steer_alt, load, lateral, longitudinal, peak, temperature,
          compression, spin, drive_spin, radius, ground_speed, grip_scale, road_mu, active_mu, integrity;
};
inline constexpr unsigned frame_limit=2400;
inline constexpr int max_count=16;
struct Snapshot {
    int count{};
    std::array<Wheel,max_count> wheels{};
};
// Reject overflow, kernel and low addresses before calling the guarded game reader.
inline bool address(uintptr_t p) noexcept {return p>=0x10000 && p<0x800000000000ULL;}

template<class Reader>
struct Probe {
    Reader copy;
    template<class T>
    bool get(uintptr_t p,uintptr_t offset,T& out) const {
        return address(p)&&offset<0x800000000000ULL-p&&sizeof(T)<=0x800000000000ULL-p-offset
            &&copy(p+offset,&out,sizeof(T));
    }
    Value scalar(uintptr_t p,uintptr_t offset) const {
        float v{};
        if(!get(p,offset,v)||!std::isfinite(v))return {};
        return v;
    }
    // Preserve the actual material name and unknowns, including mixed surfaces.
    std::string material(uintptr_t image,uintptr_t w,std::optional<uint32_t>& slot) const {
        uintptr_t mgr{},entries{},name{};
        // The material setter receives wheel+0x80. Its +0xa0/+0xa8
        // slots hold the full descriptor and its low 16-bit index.
        uint64_t descriptor{},raw{},mask{};
        uint32_t count{},stride{};
        if(!get(w,0x120,descriptor)||!get(w,0x128,raw)||raw!=(descriptor&0xffffu)||
           !get(image,0xa9b33c0,mgr)||!get(mgr,0x10,mask)||
           !get(mgr,0x18,count)||!get(mgr,0x1c,stride)||!get(mgr,0x20,entries)||
           !mask||!count||count>65536||stride<32||stride>4096)return {};
        const auto index=raw&mask;
        if(index>=count)return {};
        slot=uint32_t(index);
        if(!get(entries,index*stride+0x18,name))return {};
        char buf[64]{};
        if(!get(name,0,buf))return {};
        for(size_t i=0;i<sizeof(buf);++i){
            const auto c=buf[i];
            if(!c)return std::string(buf,i);
            if(!((c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='-'||c=='.'))return {};
        }
        return {};
    }
    Value friction(uintptr_t w,uintptr_t offset) const {
        uintptr_t data{};
        return get(w,offset,data)?scalar(data,0x10):Value{};
    }
    std::optional<Snapshot> read(uintptr_t image,uintptr_t component,uintptr_t first) const {
        Snapshot s;
        uintptr_t list{};
        if(!address(image)||!address(first)||!get(component,0x94,s.count)||s.count<1||
           s.count>max_count||!get(component,0x98,list))return {};
        std::array<uintptr_t,max_count> seen{};
        for(int i=0;i<s.count;++i){
            auto& o=s.wheels[size_t(i)];
            auto& w=seen[size_t(i)];
            if(!get(list,sizeof(w)*size_t(i),w)||!address(w)||(i==0&&w!=first)||
               !get(w,0x11a0,o.id)||!get(w,0x1198,o.flags))return {};
            for(int j=0;j<i;++j)if(seen[size_t(j)]==w)return {};
            uint32_t touching{};
            if(get(w,0xa0,touching)){
                o.contact=touching!=0;
                if(touching)o.material=material(image,w,o.material_index);
            }
            // The final wheel calculation stores both lanes together. A solver
            // pass also clears them, so a valid zero must stay distinct from absence.
            std::array<float,2> pair{},again{};
            if(get(w,0xb40,pair)&&get(w,0xb40,again)&&pair==again&&
               std::isfinite(pair[0])&&std::isfinite(pair[1])){
                o.force0=pair[0];o.force1=pair[1];
            }
            o.depth=scalar(w,0x84);
            o.x=scalar(w,0x1200);o.forward=scalar(w,0x11b4);
            o.steer=scalar(w,0x12bc);o.steer_alt=scalar(w,0x11d4);
            o.load=scalar(w,0xbbc);o.lateral=scalar(w,0xb60);o.longitudinal=scalar(w,0xb64);
            o.peak=scalar(w,0xb70);o.temperature=scalar(w,0xbd8);
            o.compression=scalar(w,0x80);o.spin=scalar(w,0x14);o.radius=scalar(w,0x1290);
            o.ground_speed=scalar(w,0xb94);o.grip_scale=scalar(w,0xbe0);
            o.road_mu=friction(w,0xae0);o.active_mu=friction(w,0xae8);
            o.integrity=scalar(w,0x12d0);
            uintptr_t drive{};
            if(get(w,0x1188,drive))o.drive_spin=scalar(drive,0x14);
        }
        // Reject a vehicle transition or a rebuilt wheel array during sampling.
        int count{};
        uintptr_t check{};
        if(!get(component,0x94,count)||count!=s.count||!get(component,0x98,check)||check!=list)return {};
        for(int i=0;i<count;++i)
            if(!get(list,sizeof(check)*size_t(i),check)||check!=seen[size_t(i)])return {};
        return s;
    }
};

// Script-thread only. Use the actual handle as well as model, so switching
// between visually identical cars never joins two telemetry runs.
template<class Handle>
class Feed {
    Handle owner_{};
    uint64_t model_{},at_{},run_{};
    std::optional<Snapshot> value_;
public:
    void clear() {value_.reset();}
    const Snapshot* current(Handle owner,uint64_t model,uint64_t now) const {
        return value_&&owner_==owner&&model_==model&&now>=at_&&now-at_<=200?&*value_:nullptr;
    }
    uint64_t publish(Handle owner,uint64_t model,uint64_t tick,Snapshot value){
        auto old=current(owner,model,tick);
        bool same=old&&old->count==value.count;
        for(int i=0;same&&i<value.count;++i)
            same=old->wheels[size_t(i)].id==value.wheels[size_t(i)].id;
        if(!same)++run_;
        owner_=owner;model_=model;at_=tick;value_=std::move(value);
        return run_;
    }
};
struct Motion {uint64_t run{};float vx{},vy{},fx{},fy{};std::optional<bool> in_water{};Value submerged{};};
inline constexpr char header[]=
    "tick_ms,model,speed_mps,slot,id,flags,contact_a0,material,x_m,axle_sign,steer_12bc,steer_11d4,"
    "load_n,slip_b60,slip_b64,peak_b70,temp_bd8,compression_80,spin_14,drive_spin,radius_m,"
    "vlong_b94,scale_be0,mu_ae0,mu_ae8,integrity_12d0,force_b40,force_b44,depth_84,material_index,run,vx,vy,fx,fy,vehicle_in_water,vehicle_submerged\n";
inline void rows(std::ostream& out,const Snapshot& s,uint64_t tick,uint64_t model,float speed,Motion m){
    for(int i=0;i<s.count;++i){
        const auto& w=s.wheels[size_t(i)];
        out<<tick<<','<<model<<','<<speed<<','<<i<<','<<w.id<<','<<w.flags<<',';
        if(w.contact)out<<int(*w.contact);
        out<<','<<w.material;
        for(auto v:{w.x,w.forward,w.steer,w.steer_alt,w.load,w.lateral,w.longitudinal,w.peak,
                    w.temperature,w.compression,w.spin,w.drive_spin,w.radius,w.ground_speed,
                    w.grip_scale,w.road_mu,w.active_mu,w.integrity,w.force0,w.force1,w.depth}){
            out<<',';
            if(v)out<<*v;
        }
        out<<',';
        if(w.material_index)out<<*w.material_index;
        out<<','<<m.run<<','<<m.vx<<','<<m.vy<<','<<m.fx<<','<<m.fy<<',';
        if(m.in_water)out<<int(*m.in_water);
        out<<',';
        if(m.submerged)out<<*m.submerged;
        out<<'\n';
    }
}
}

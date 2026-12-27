#pragma once
// The reference's weight reduction, carbon bonnet, light windows and ballast, on the
// title's car (docs/WEIGHT_PARTS.md).
//
// The reference game takes its stages as a share of the car's weight, then the bonnet's and
// windows' kilograms, then the ballast. The title rebuilds a car's body from
// its body figures as it runs: it hands each breakable part a share of the mass
// there, and the inertia follows. So one number is written, the mass in the
// figures the title built for this car. A car starts on its model's figures and
// gets a copy of a group only when a part changes it; the title's own function
// is asked for one first, so the model and its other cars are never written.
// The mass is changed only while it is the model's or what was written here.
//
// The figures come from the player's own the reference game (tools/ref_parts.py) and sit in
// ref-weight.txt; none are built into the mod. Memory is a type with
// `bool read(uintptr_t, void*, size_t)`, `bool write(uintptr_t, const void*,
// size_t)` and `bool own_copy(uintptr_t model_set, uintptr_t car_set, uint32_t
// kind)`, so the tests can stand in for the title.
#include "parts_probe.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace motorsport {
// One part: the share of the car's weight it leaves, in thousandths, and the
// kilograms it then adds.
struct WeightPart {
    int permille{1000},kg{};
    bool operator==(const WeightPart&) const noexcept=default;
};
using WeightTable=std::map<std::string,WeightPart,std::less<>>;
inline constexpr size_t max_weight_file=4096;
// "<part> <permille> <kg>" after the header; lines starting with # are remarks.
inline std::optional<WeightTable> read_weight_figures(std::string_view text) {
    if(text.size()>max_weight_file)return {};
    WeightTable table;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-ref-weight-v1")return {};header=true;continue;}
        if(line.empty()||line.front()=='#')continue;
        const auto space=line.find(' ');
        if(space==std::string_view::npos||!space)return {};
        const std::string name(line.substr(0,space));
        const char* at=line.data()+space;const char* stop=line.data()+line.size();
        std::array<int,2> v{};size_t n=0;
        for(;at<stop&&n<v.size();++n){
            if(*at!=' ')return {};
            const auto r=std::from_chars(at+1,stop,v[n]);
            if(r.ec!=std::errc{})return {};
            at=r.ptr;
        }
        if(at!=stop||n!=v.size()||v[0]<500||v[0]>1000||v[1]<-200||v[1]>0||
           !table.emplace(name,WeightPart{v[0],v[1]}).second)return {};
    }
    if(!header)return {};
    return table;
}

// The reference's ballast setting, kilograms.
inline constexpr int ballast_max=200,ballast_step=5;
struct WeightSetup {
    int ballast{};
    bool operator==(const WeightSetup&) const noexcept=default;
};
inline bool valid_weight(const WeightSetup& s) noexcept {return s.ballast>=0&&s.ballast<=ballast_max;}

// What a car's fitted parts and ballast make of its weight.
struct WeightBuild {
    float share{1.f};
    // The parts' kilograms (none or negative) and the ballast.
    int parts_kg{},ballast{};
    bool operator==(const WeightBuild&) const noexcept=default;
};
inline bool changes_weight(const WeightBuild& b) noexcept {return !(b==WeightBuild{});}
inline void fit_weight(WeightBuild& b,const WeightPart& p) noexcept {
    b.share*=float(p.permille)*0.001f;
    b.parts_kg+=p.kg;
}
// The car's mass with them, never under half nor over twice its own.
inline float weight_for(float stock,const WeightBuild& b) noexcept {
    if(!std::isfinite(stock)||stock<=0.f)return stock;
    const float mass=stock*b.share+float(b.parts_kg)+float(b.ballast);
    return std::clamp(mass,stock*0.5f,stock*2.f);
}

// The figures component (pool slot 23): the set built for this car at +0x10,
// the model's at *(+0x58). In a set, the body group's type and its mass.
inline constexpr uintptr_t figures_own=0x10,figures_model=0x58,group_mass=0x08;
inline constexpr uint32_t body_figures=0xb4e0f8b0;

enum class WeightState {
    off,            // nothing to change on this car
    applied,
    unreadable,     // the car's figures cannot be read
    shared,         // the car has no copy of its own: writing would reach others
    other_figures,  // neither the model's mass nor ours
    write_failed
};
inline const char* weight_state_name(WeightState s) noexcept {
    constexpr std::array<const char*,6> names{"off","applied","unreadable","shared-figures","other-figures","write-failed"};
    return names[size_t(s)];
}

// Where one car's mass is, and what it and its model's hold.
struct WeightTarget {
    uintptr_t component{},model_set{},group{},model_group{};
    float mass{},model_mass{};
};
template<class Read> uintptr_t find_group(Read&& read,uintptr_t set,uint32_t kind) {
    uint32_t count{};uintptr_t list{};
    if(!set||!parts::get(read,set+0x14,count)||count>parts::max_collections||!parts::get(read,set+0x18,list))return 0;
    for(uint32_t i=0;i<count;++i){
        uintptr_t group{},table{};
        if(parts::get(read,list+uintptr_t(i)*8,group)&&group&&parts::get(read,group,table)&&
           parts::effect_kind(read,table)==kind)return group;
    }
    return 0;
}
template<class Memory> WeightState find_weight(Memory&& memory,uintptr_t component,WeightTarget& out) {
    const auto read=[&memory](uintptr_t at,void* to,size_t size){return memory.read(at,to,size);};
    out={};out.component=component;
    if(!component)return WeightState::unreadable;
    if(!parts::get(read,component+figures_model,out.model_set))return WeightState::unreadable;
    out.group=find_group(read,component+figures_own,body_figures);
    out.model_group=find_group(read,out.model_set,body_figures);
    const auto sane=[](float m){return std::isfinite(m)&&m>20.f&&m<200000.f;};
    if(!out.group||!out.model_group||!parts::get(read,out.group+group_mass,out.mass)||
       !parts::get(read,out.model_group+group_mass,out.model_mass)||!sane(out.mass)||!sane(out.model_mass))
        return WeightState::unreadable;
    if(out.group==out.model_group)return WeightState::shared;
    return WeightState::applied;
}
inline bool near_to(float a,float b,float share) noexcept {return std::fabs(a-b)<=std::fabs(b)*share;}

// Keeps one car at its weight: the player's. Call apply for that car each tick
// and restore to give it its own mass back. The title puts the model's mass
// back when a car's parts change; the next apply writes it again.
class WeightKeeper {
public:
    template<class Memory> WeightState apply(Memory&& memory,uintptr_t component,const WeightBuild& build) {
        if(held_&&held_->component!=component)restore(memory);
        if(!changes_weight(build)){restore(memory);return WeightState::off;}
        WeightTarget now;
        auto found=find_weight(memory,component,now);
        if(found==WeightState::shared){
            if(!memory.own_copy(now.model_set,component+figures_own,body_figures))return found;
            ++copies_;
            found=find_weight(memory,component,now);
        }
        if(found!=WeightState::applied)return found;
        const float mass=weight_for(now.model_mass,build);
        if(!near_to(now.mass,mass,1e-6f)){
            const bool ours=held_&&held_->group==now.group&&near_to(now.mass,held_->mass,1e-6f);
            if(!ours&&!near_to(now.mass,now.model_mass,1e-3f))return WeightState::other_figures;
            if(!memory.write(now.group+group_mass,static_cast<const void*>(&mass),sizeof(mass)))return WeightState::write_failed;
            ++writes_;
        }
        now.mass=mass;held_=now;
        return WeightState::applied;
    }
    // The model's mass back, if the car still holds ours. True when nothing of
    // ours is left anywhere.
    template<class Memory> bool restore(Memory&& memory) {
        if(!held_)return true;
        WeightTarget now;
        // A car that is gone, or that holds another mass, is left alone.
        if(find_weight(memory,held_->component,now)==WeightState::applied&&now.group==held_->group&&
           near_to(now.mass,held_->mass,1e-6f)&&
           !memory.write(now.group+group_mass,static_cast<const void*>(&now.model_mass),sizeof(now.model_mass)))return false;
        held_.reset();
        return true;
    }
    [[nodiscard]] bool holding() const noexcept {return held_.has_value();}
    // How often a mass was put on a car. More than once for one setup means the
    // title put its own back.
    [[nodiscard]] uint64_t writes() const noexcept {return writes_;}
    // How often a car was given its own copy of the figures.
    [[nodiscard]] uint64_t copies() const noexcept {return copies_;}
private:
    std::optional<WeightTarget> held_;
    uint64_t writes_{},copies_{};
};
}

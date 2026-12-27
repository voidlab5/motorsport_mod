#pragma once
// Standout vehicles are the title's named presets: whole cars with their parts
// chosen, the ones whose preset data has a word at +0x0c (research/cars/
// standouts.md). A standout is saved in the garage apart from ordinary cars of
// its model and starts with the reference parts matching the ones it came with.
// Read only; the reader is as in parts_probe.hpp.
#include "car_list.hpp"
#include <cstring>
#include <map>
#include <string_view>

namespace motorsport::standouts {
struct Preset { uint32_t hash{}; std::vector<uint32_t> items; };
inline constexpr uint32_t max_presets=16384,max_preset_items=1024;
// How much of a preset's parts must be on a car for it to be that standout. On
// the dumped presets, 85% takes under 1% of ordinary versions for one; the
// probed muscle car had 89% of its own and under 35% of the other two.
inline constexpr double share_needed=0.85;

// The named presets of one model.
template<class Read> std::vector<Preset> named_presets(Read&& read,uintptr_t image,uint64_t model) {
    std::vector<Preset> out;
    for(const uintptr_t record:cars::catalog_records(read,image,cars::presets_rva)){
        uint64_t of{};uint8_t valid{};uintptr_t data{},items{};uint32_t name{},count{};Preset p{};
        if(!parts::get(read,record+0x28,of)||of!=model||!parts::get(read,record+0x19,valid)||valid!=1||
           !parts::get(read,record+0x20,p.hash)||!parts::get(read,record+0x10,data)||!data||
           !parts::get(read,data+0x0c,name)||!name||!parts::get(read,data+0x24,count)||count>max_preset_items||
           !parts::get(read,data+0x28,items)||!items)continue;
        for(uint32_t i=0;i<count;++i){
            uint32_t item{};
            if(parts::get(read,items+uintptr_t(i)*4,item))p.items.push_back(item);
        }
        if(!p.items.empty())out.push_back(std::move(p));
    }
    return out;
}

// The slots whose parts change how a car drives: ENGINE, INDUCTION, INTAKES,
// TRANSMISSION, BOOST, SPOILER, SPLITTER, DIFFUSER, SUSPENSION (and front,
// rear), WHEEL_CAMBER (and front, rear) and TYRES_PERFORMANCE.
inline constexpr std::array<uint32_t,15> drive_slots{0x1324c9da,0xda2aa669,0xba5dedee,0x03bc4fb4,0xcf237743,
    0x8cb81681,0x473ddc0c,0xb32aea33,0xe6de018f,0x5dabd1fe,0xd2ba6a19,0x22102152,0xf75a745a,0x96c92330,0x40665bb5};

// The mod changes parts itself (GT Auto, the parts paired with ours), and a
// standout is still the car it came as. A swap is the part the mod put on and
// the one it took off for it; 0 when the slot was empty.
struct Swap { uint32_t on{},was{}; };
// Trait 0x3a names a part that comes and goes with another; its hash is the
// word at +0x14 of the trait's data.
inline constexpr uint32_t linked_trait=0x3a;
inline std::vector<uint32_t> linked_of(const parts::Item& part) {
    std::vector<uint32_t> out;
    for(const auto& t:part.traits){
        uint32_t item{};
        if(t.id!=linked_trait||!t.has_data)continue;
        std::memcpy(&item,t.data.data()+0x14,sizeof(item));
        if(item)out.push_back(item);
    }
    return out;
}
// The parts a car is judged by: those on it, and where one of the mod's parts is
// on, the one it replaced, with the parts that one brings.
inline std::set<uint32_t> as_it_came(std::set<uint32_t> on_car,const std::vector<Swap>& swaps,
                                     const std::map<uint32_t,std::vector<uint32_t>>& linked) {
    const auto there=on_car;
    for(const auto& swap:swaps){
        if(!swap.was||!there.count(swap.on))continue;
        on_car.insert(swap.was);
        if(const auto at=linked.find(swap.was);at!=linked.end())on_car.insert(at->second.begin(),at->second.end());
    }
    return on_car;
}

// The standout a car is: the preset it carries when that is a named one, else
// the named preset with the most of its parts on the car, at least
// `share_needed` of them and every one that changes how it drives. 0: none.
// `judged` gives the parts to judge each preset by.
template<class SlotOf,class Judged> uint32_t match_judged(const std::vector<Preset>& named,uint32_t carried,
                                                          SlotOf&& slot_of,Judged&& judged) {
    uint32_t best=0;double most=0.0;
    for(const auto& p:named){
        if(p.hash==carried)return p.hash;
        const std::set<uint32_t>& on_car=judged(p.hash);
        size_t on=0;bool drives=true;
        for(const uint32_t item:p.items){
            if(on_car.count(item))++on;
            else if(std::find(drive_slots.begin(),drive_slots.end(),slot_of(item))!=drive_slots.end())drives=false;
        }
        const double share=p.items.empty()?0.0:double(on)/double(p.items.size());
        if(drives&&share>=share_needed&&share>most){most=share;best=p.hash;}
    }
    return best;
}
template<class SlotOf> uint32_t match(const std::vector<Preset>& named,uint32_t carried,
                                      const std::set<uint32_t>& on_car,SlotOf&& slot_of) {
    return match_judged(named,carried,slot_of,[&on_car](uint32_t)->const std::set<uint32_t>&{return on_car;});
}

// The garage's key for a standout: its model's, mixed with which one it is, so
// that an ordinary car of the model keeps its own record.
inline uint64_t car_key(uint64_t model,uint32_t preset) noexcept {
    uint64_t k=preset;
    k^=k<<31;k*=0x9e3779b97f4a7c15ULL;k^=k>>29;k*=0xbf58476d1ce4e5b9ULL;
    const uint64_t key=model^k;
    return key?key:model;
}

// One of a preset's parts: its slot and what it does to the torque figure.
struct Came { uint32_t slot{}; float added{},percent{}; };
// The garage's parts that stand for them. The game's engine levels add 40, 80,
// 120 or 160 N.m and go to the reference's three NA stages (the top two to stage 3); its
// induction adds 10, 15 or 35% or runs boost; its intakes add 15 or 20 N.m.
// A spoiler goes to the reference's rear wing and a splitter to the front kit. Exhausts
// all add the same, and tyres and nitrous have no reference part here yet, so those
// are left out.
inline std::vector<std::string_view> ref_parts(const std::vector<Came>& came) {
    std::vector<std::string_view> out;
    const auto add=[&out](std::string_view id){
        if(std::find(out.begin(),out.end(),id)==out.end())out.push_back(id);
    };
    for(const auto& part:came){
        if(part.slot==0x1324c9da&&part.added>0.f)
            add(part.added>=110.f?"na-stage-3":part.added>=70.f?"na-stage-2":"na-stage-1");
        else if(part.slot==0xda2aa669)
            add(part.percent>=0.3f?"turbo-super":part.percent>=0.12f||!(part.percent>0.f)?"turbo-mid":"turbo-low");
        else if(part.slot==0xba5dedee&&part.added>0.f)add(part.added>=18.f?"air-racing":"air-sports");
        else if(part.slot==0x03bc4fb4)add("gearbox-full");
        else if(part.slot==0xe6de018f||part.slot==0x5dabd1fe||part.slot==0xd2ba6a19)add("suspension-full");
        else if(part.slot==0x8cb81681)add("aero-wing");
        else if(part.slot==0x473ddc0c)add("aero-front");
    }
    return out;
}
}

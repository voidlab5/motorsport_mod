#pragma once
// The title builds a car's figures from the effect sets of the parts on it
// (0x140a981d0, called from two places with the car's list). While parts of
// ours stand in for the title's on the player's car, the mod leaves the sets of
// those parts out of the list the title builds from, so the reference's figures alone
// decide performance and the title's parts give looks and sound. None of the
// game's data is written. Sources: docs/NATIVE_PARTS.md.
#include "parts_probe.hpp"
#include <array>
#include <cstdint>

namespace motorsport {
// The groups of the title's parts that parts of ours stand in for.
enum class PartPair { induction, engine, intake, exhaust, gearbox, camber_front, camber_rear, tyres, discs, calipers, nitrous,
    spoiler, splitter };
inline constexpr int part_pairs=13;
inline constexpr uint32_t all_pairs=(1u<<part_pairs)-1;
inline constexpr uint32_t pair_bit(PartPair p) noexcept {return 1u<<unsigned(p);}
// A pair's slots; a part is only ever fitted to the first. 0 ends a list.
// INTAKES shares its effects with two unnamed slots, and an exhaust's power
// sits on its linked part in another. The wing stands for SPOILER and AERO, the
// front kit for SPLITTER and DIFFUSER.
inline constexpr std::array<std::array<uint32_t,3>,part_pairs> pair_slots{{
    {0xda2aa669,0,0},                   // INDUCTION
    {0x1324c9da,0,0},                   // ENGINE
    {0xba5dedee,0x845694ee,0x235e97c9}, // INTAKES
    {0x80116e55,0x3850b474,0},          // EXHAUST
    {0x03bc4fb4,0,0},                   // TRANSMISSION
    {0xf75a745a,0,0},                   // WHEEL_CAMBER_FRONT
    {0x96c92330,0,0},                   // WHEEL_CAMBER_REAR
    {0x40665bb5,0,0},                   // TYRES_PERFORMANCE
    {0x814a6407,0,0},                   // BRAKEDISCS
    {0xe2f7859b,0,0},                   // CALIPERS
    {0xcf237743,0,0},                   // BOOST (nitrous)
    {0x8cb81681,0xf6a0ea1c,0},          // SPOILER, AERO
    {0x473ddc0c,0xe646752c,0}}};        // SPLITTER, DIFFUSER
inline constexpr bool slot_in(uint32_t slot,uint32_t pairs) noexcept {
    for(int p=0;p<part_pairs;++p)
        if(pairs&(1u<<p))for(const uint32_t s:pair_slots[size_t(p)])if(s&&s==slot)return true;
    return false;
}
inline constexpr uint32_t max_listed=256;

// The list without the sets named by the car's parts in the slots of `pairs`,
// one dropped for each part naming it. Returns how many are kept in `out`; a
// car that cannot be read keeps its whole list.
template<class Read> uint32_t kept_effects(Read&& read,uintptr_t image,uintptr_t component,uint32_t pairs,
                                           const uint32_t* keys,uint32_t count,std::array<uint32_t,max_listed>& out) {
    if(count>max_listed)count=max_listed;
    parts::CarParts car{};
    std::array<uint32_t,max_listed> drop{};uint32_t drops=0;
    if(pairs&&parts::read_car(read,component,car)){
        parts::Item item{};
        for(const uintptr_t record:car.records){
            uintptr_t meta{};uint32_t slot{};
            if(!parts::get(read,record+0x10,meta)||!parts::get(read,meta+0x0c,slot)||!slot_in(slot,pairs)||
               !parts::read_item(read,image,record,item))continue;
            for(const auto& trait:item.traits)
                if(const uint32_t key=parts::effect_named(trait);key&&drops<max_listed)drop[drops++]=key;
        }
    }
    uint32_t kept=0;
    for(uint32_t i=0;i<count;++i){
        uint32_t key{};
        if(!read(reinterpret_cast<uintptr_t>(keys+i),static_cast<void*>(&key),sizeof(key)))continue;
        uint32_t d=0;
        while(d<drops&&drop[d]!=key)++d;
        if(d<drops){drop[d]=0;continue;}
        out[kept++]=key;
    }
    return kept;
}

// The hook on the title's two calls. Game thread safe; one car at a time.
class EffectFilter {
public:
    // The player's car by its mod component, and the pairs in force (0: its
    // list passes whole). Lasts a few seconds unless asked again. False when
    // the calls could not be taken.
    static bool watch(uintptr_t image,uintptr_t component,uint32_t pairs) noexcept;
    // The calls go back to the title.
    static void stop() noexcept;
    // Builds of the watched car's figures that went through the mod.
    [[nodiscard]] static uint64_t seen() noexcept;
    [[nodiscard]] static const char* reason() noexcept;
};
}

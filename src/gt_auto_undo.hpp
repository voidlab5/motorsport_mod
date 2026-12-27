// Taking a GT Auto choice off again. The title keeps no record of some of what a
// part changes: a rim colour layout fits a set of colour parts and is not kept
// itself, and some parts push others out of other slots. So the car is put back
// from a list of what was on it.
#pragma once
#include <algorithm>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace motorsport::gtauto {
// Fitted parts as (slot, item), sorted.
using Fitted=std::vector<std::pair<uint32_t,uint32_t>>;

struct Undo {
    std::vector<uint32_t> fit,remove;
    bool done() const noexcept {return fit.empty()&&remove.empty();}
};
// What gets from `now` back to `want`. Fitting a part takes off what its slot
// held, so a part is taken off only where nothing is fitted in its place.
inline Undo undo(const Fitted& want,const Fitted& now) {
    Undo out;std::set<uint32_t> filled;
    for(const auto& part:want)
        if(!std::binary_search(now.begin(),now.end(),part)){out.fit.push_back(part.second);filled.insert(part.first);}
    for(const auto& part:now)
        if(!std::binary_search(want.begin(),want.end(),part)&&!filled.count(part.first))out.remove.push_back(part.second);
    return out;
}
inline bool has_slot(const Fitted& parts,uint32_t slot) {
    return std::any_of(parts.begin(),parts.end(),[slot](const auto& part){return part.first==slot;});
}
// What a change pushed out, as the slot and the part to go back to there, 0 for
// a slot that was empty. The chosen part's own slot is not listed.
inline Fitted displaced(const Fitted& before,const Fitted& after,uint32_t own_slot) {
    Fitted out;
    for(const auto& part:before)
        if(part.first!=own_slot&&!std::binary_search(after.begin(),after.end(),part))out.push_back(part);
    for(const auto& part:after)
        if(part.first!=own_slot&&!std::binary_search(before.begin(),before.end(),part)&&!has_slot(before,part.first))
            out.push_back({part.first,0});
    std::sort(out.begin(),out.end());
    return out;
}
inline constexpr uint32_t body_colour=0x45080836,curated_livery=0x805d8f10,vinyl_livery=0x46268fee,roof_material=0x138dff3f;
// What the title changes along with a part it fits (f1_724224): a new body colour
// takes off the livery that would hide it, unless it is a design of the player's
// own, and paints a roof that was left in another material.
struct Along {std::vector<uint32_t> fit,remove;};
inline Along along_with(uint32_t slot,const Fitted& now) {
    Along out;
    if(slot!=body_colour)return out;
    const auto in=[&now](uint32_t at){
        const auto part=std::find_if(now.begin(),now.end(),[at](const auto& p){return p.first==at;});
        return part==now.end()?0u:part->second;
    };
    const uint32_t vinyl=in(vinyl_livery),livery=in(curated_livery);
    const bool plain=vinyl==0xfeb98e92||vinyl==0x35755ab6;
    if(livery&&(!vinyl||plain))out.remove.push_back(livery);
    if(plain)out.remove.push_back(vinyl);
    if(in(roof_material)==0x67a1df1a)out.fit.push_back(0x8b1ea617);
    return out;
}
// Adds the slots of `more` that `kept` does not have: what a slot lost first is
// the car's own.
inline void keep_first(Fitted& kept,const Fitted& more) {
    std::set<uint32_t> known;
    for(const auto& part:kept)known.insert(part.first);
    for(const auto& part:more)if(!known.count(part.first))kept.push_back(part);
    std::sort(kept.begin(),kept.end());
}
// `now` with the slots named in `own` as `own` has them.
inline Fitted as_before(Fitted now,const Fitted& own) {
    now.erase(std::remove_if(now.begin(),now.end(),[&own](const auto& part){return has_slot(own,part.first);}),now.end());
    for(const auto& part:own)if(part.second)now.push_back(part);
    std::sort(now.begin(),now.end());
    return now;
}
}

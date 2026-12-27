#pragma once
// The title's parts that go with ours. While a turbo or supercharger, an NA
// engine stage, an intake part, an exhaust part or the gearbox of ours (or a camber
// setting) is on a car, the car
// carries the title's part of that kind, for its looks and sound; its effect is
// left out of the car's figures (effect_filter.hpp). An empty slot gets a part
// from the car's kit and loses it again; a car that has the part already keeps
// it. The exhaust slot is never empty, so there another of the kit's exhausts
// goes on and the car's own comes back. Plain rules and their file; the plugin
// reads the car and calls the title (native_parts.hpp).
#include "effect_filter.hpp"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace motorsport::parts {
// The pairs left out of the figures of the player's car. The game's engine,
// induction, intake and transmission parts always are, and its aero parts while
// the mod's downforce is switched on. A tyre compound only while a grade of ours
// is on: without one it is the car's own tyre. Nothing is fitted for a grade, as
// a compound has no look or sound.
inline constexpr uint32_t left_out_pairs(bool grade_on,bool aero_on) noexcept {
    return pair_bit(PartPair::induction)|pair_bit(PartPair::engine)|pair_bit(PartPair::intake)|
        pair_bit(PartPair::gearbox)|(grade_on?pair_bit(PartPair::tyres):0u)|
        (aero_on?pair_bit(PartPair::spoiler)|pair_bit(PartPair::splitter):0u);
}
// Which of the title's parts one of ours goes with, by rank: 0 the least of
// the kit's, 1 the middle one, 2 the most.
struct PairRank { PartPair pair; int rank; };
inline std::optional<PairRank> pair_of(std::string_view ours) noexcept {
    struct Row { std::string_view id; PartPair pair; int rank; };
    static constexpr Row rows[]{
        {"turbo-low",PartPair::induction,0},{"turbo-mid",PartPair::induction,0},{"supercharger",PartPair::induction,0},
        {"turbo-high",PartPair::induction,1},{"turbo-super",PartPair::induction,2},{"turbo-ultra",PartPair::induction,2},
        {"na-stage-1",PartPair::engine,0},{"na-stage-2",PartPair::engine,1},{"na-stage-3",PartPair::engine,2},
        {"air-sports",PartPair::intake,0},{"air-racing",PartPair::intake,2},{"intake-manifold",PartPair::intake,2},
        {"exhaust-sports",PartPair::exhaust,0},{"exhaust-manifold",PartPair::exhaust,0},{"cat-sports",PartPair::exhaust,0},
        {"cat-racing",PartPair::exhaust,0},{"exhaust-semi",PartPair::exhaust,1},{"exhaust-racing",PartPair::exhaust,2},
        {"gearbox-full",PartPair::gearbox,2},{"gearbox-close",PartPair::gearbox,1},
        {"brake-balance",PartPair::calipers,0},
        {"aero-front",PartPair::splitter,0},{"aero-wing",PartPair::spoiler,0},
        {"nitro-5",PartPair::nitrous,0},{"nitro-10",PartPair::nitrous,0},{"nitro-20",PartPair::nitrous,0},
        {"nitro-30",PartPair::nitrous,0},{"nitro-60",PartPair::nitrous,0},{"nitro-90",PartPair::nitrous,0},
        {"nitro-120",PartPair::nitrous,0}};
    for(const auto& row:rows)if(row.id==ours)return PairRank{row.pair,row.rank};
    return {};
}
inline constexpr bool is_camber(PartPair p) noexcept {return p==PartPair::camber_front||p==PartPair::camber_rear;}
// The title's basic nitrous: its set gives the tank and the refill. A kit's
// other nitrous works some other way, so it is never the one fitted. Its effect
// is not left out; the reference's burn time and power are applied in the engine step.
inline constexpr uint32_t basic_nitrous=0x587b20f4;
// Parts fitted only for looks: any of the kit's will do. Ours that calls for
// calipers calls for discs too.
inline constexpr bool looks_only(PartPair p) noexcept {
    return p==PartPair::discs||p==PartPair::calipers||p==PartPair::spoiler||p==PartPair::splitter;
}
// A pair's part takes the place of the one on the car, which comes back.
inline constexpr bool swaps(PartPair p) noexcept {return p==PartPair::exhaust||is_camber(p);}
// The camber part for a setting: the one nearest its angle. 0 when none is near.
inline uint32_t choose_camber(const std::vector<std::pair<uint32_t,float>>& offered,float angle) noexcept {
    uint32_t best=0;float off=0.005f;
    for(const auto& [item,of]:offered){
        const float d=of>angle?of-angle:angle-of;
        if(d<off){off=d;best=item;}
    }
    return best;
}

// One of the kit's parts: what it does to the torque figure (a share for the
// induction parts, newton metres for engine and intake, the share of the
// upshift time for the gearbox, 0 for the exhausts) and
// whether it brings linked parts.
struct Offer { uint32_t item{}; float effect{}; bool linked{}; };
// The part for a rank, leaving out the one on the car now; of equals the one
// that brings linked parts. 0 when there is none.
inline uint32_t choose_part(std::vector<Offer> offered,int rank,uint32_t current,bool effect_needed) {
    offered.erase(std::remove_if(offered.begin(),offered.end(),[&](const Offer& o){
        return o.item==current||(effect_needed&&!(o.effect>0.f));}),offered.end());
    if(offered.empty())return 0;
    std::sort(offered.begin(),offered.end(),[](const Offer& a,const Offer& b){
        if(a.effect!=b.effect)return a.effect<b.effect;
        if(a.linked!=b.linked)return a.linked;
        return a.item<b.item;});
    // The distinct levels, or each part where none has an effect.
    std::vector<uint32_t> levels;float last=-1.f;
    for(const auto& o:offered)
        if(!effect_needed||o.effect!=last){levels.push_back(o.item);last=o.effect;}
    if(rank<=0)return levels.front();
    return rank==1?levels[levels.size()/2]:levels.back();
}

// What the mod did about one pair on one car model.
struct PairRecord {
    // The part the mod fitted, 0 when it fitted none.
    uint32_t added{};
    // What the slot held before: that part comes back, or the car's own stays.
    uint32_t original{};
    bool operator==(const PairRecord&) const noexcept=default;
};
struct PairView {
    // The part in the pair's first slot, 0 when empty.
    uint32_t current{};
    // The part to fit; 0 when the kit offers none.
    uint32_t choice{};
    // The title has nothing queued on the car.
    bool settled{};
};
// The one call to make now, 0 for none.
struct PairCall { uint32_t fit{},remove{}; };

inline PairCall pair_step(bool wanted,bool swap,std::optional<PairRecord>& record,const PairView& view) {
    if(!view.settled)return {};
    if(wanted){
        if(!record){
            if((view.current&&!swap)||!view.choice||view.choice==view.current){record=PairRecord{0,view.current};return {};}
            record=PairRecord{view.choice,view.current};
            return {view.choice,0};
        }
        // Another part is wanted now (a camber setting moved).
        if(view.choice&&view.choice!=record->added&&view.current==(record->added?record->added:record->original)){
            if(view.choice==record->original){record.reset();return {view.choice,0};}
            record->added=view.choice;
            return {view.choice,0};
        }
        if(!record->added){
            if(view.current!=record->original)record.reset();
            return {};
        }
        if(view.current==record->added)return {};
        // Not on yet, or another car of the model.
        if(view.current==record->original)return {record->added,0};
        record.reset();return {};
    }
    if(!record)return {};
    if(record->added&&view.current==record->added){
        if(record->original)return {record->original,0};
        return {0,record->added};
    }
    record.reset();return {};
}

// The game builds a car's figures again only when its parts change. To have it
// done when none of ours changes them, a part with no effect and nothing linked
// (brakes or weight) goes on for a moment (`added`), or, where the car has both,
// one of its own comes off and goes back (`original`).
inline constexpr std::array<uint32_t,2> spare_slots{0x3a25339a,0x9c0e774c}; // BRAKES, WEIGHT
// Where a car has no such part to move either way (many kits offer neither),
// one of its own that cannot be seen and brings nothing linked comes off and
// goes back: its tyre compound, else its nitrous.
inline constexpr std::array<uint32_t,2> lent_slots{0x40665bb5,0xcf237743}; // TYRES_PERFORMANCE, BOOST
struct RebuildCall { uint32_t fit{},remove{}; bool done{}; };
// `on`: whether that part is on the car. `turned`: the first of the two calls
// has been seen to take; kept by the caller from one step to the next.
inline RebuildCall rebuild_step(const PairRecord& r,bool on,bool& turned) noexcept {
    if(r.added){
        if(on){turned=true;return {0,r.added,false};}
        return turned?RebuildCall{0,0,true}:RebuildCall{r.added,0,false};
    }
    if(!on){turned=true;return {r.original,0,false};}
    return turned?RebuildCall{0,0,true}:RebuildCall{0,r.original,false};
}

// native-parts-v2.txt: a header, then "<what> <model> <added> <original>" a
// line, the numbers in hex: a pair, or "rebuild" for a part moved as above.
using PairBook=std::map<std::pair<uint64_t,PartPair>,PairRecord>;
inline constexpr PartPair rebuild_key=PartPair(part_pairs);
inline constexpr std::string_view pairs_header="motorsport-native-parts-v2";
inline constexpr std::array<std::string_view,part_pairs+1> pair_names{"induction","engine","intake","exhaust","gearbox","camber-front","camber-rear","tyres","discs","calipers","nitrous","spoiler","splitter","rebuild"};
inline constexpr size_t max_pairs_file=65536;
inline std::string write_pairs(const PairBook& book) {
    std::string out(pairs_header);out+='\n';
    const auto number=[&out](auto value){
        char text[24]{};const auto end=std::to_chars(text,text+sizeof(text),value,16).ptr;
        out+=' ';out.append(text,end);
    };
    for(const auto& [key,r]:book){
        out+=pair_names[size_t(key.second)];number(key.first);number(r.added);number(r.original);out+='\n';
    }
    return out;
}
inline std::optional<PairBook> read_pairs(std::string_view text) {
    if(text.size()>max_pairs_file)return {};
    PairBook book;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!=pairs_header)return {};header=true;continue;}
        if(line.empty())continue;
        const auto space=line.find(' ');
        if(space==std::string_view::npos)return {};
        const auto name=std::find(pair_names.begin(),pair_names.end(),line.substr(0,space));
        if(name==pair_names.end())return {};
        const char* at=line.data()+space;const char* stop=line.data()+line.size();
        const auto number=[&at,stop](auto& value){
            if(at>=stop||*at!=' ')return false;
            const auto r=std::from_chars(at+1,stop,value,16);
            at=r.ptr;return r.ec==std::errc{};
        };
        uint64_t model{};PairRecord r{};
        if(!number(model)||!number(r.added)||!number(r.original)||at!=stop||!model||
           !book.emplace(std::pair{model,PartPair(name-pair_names.begin())},r).second)return {};
    }
    if(!header)return {};
    return book;
}
}

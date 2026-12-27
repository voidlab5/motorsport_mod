#pragma once
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

// Adjustable gear ratios, as in the reference game's transmission settings: each
// forward gear and the final gear. Plain data and rules, no title addresses.
namespace motorsport {
// One car's gearbox as the game holds it: the gear list and its final gear.
struct GearStock {
    int count{},first{1};
    float final_drive{};
    std::array<float,16> ratios{};
    bool operator==(const GearStock&) const noexcept=default;
};
// What the player chose: the forward gears from first, and the final gear.
struct GearSetup {
    int gears{};
    float final_drive{};
    std::array<float,16> ratio{};
    bool operator==(const GearSetup&) const noexcept=default;
};
inline constexpr float gear_step=0.01f,gear_gap=0.01f;
inline bool ratio_in_bounds(float v) noexcept {return std::isfinite(v)&&v>=0.05f&&v<=30.f;}
inline bool valid_stock(const GearStock& s) noexcept {
    if(s.count<2||s.count>16||s.first<0||s.first>=s.count||!ratio_in_bounds(s.final_drive))return false;
    for(int i=0;i<s.count;++i)if(!std::isfinite(s.ratios[i]))return false;
    for(int i=s.first;i<s.count;++i)
        if(!ratio_in_bounds(s.ratios[i])||(i>s.first&&s.ratios[i]>=s.ratios[i-1]))return false;
    return true;
}
inline bool valid_setup(const GearSetup& u) noexcept {
    if(u.gears<1||u.gears>16||!ratio_in_bounds(u.final_drive))return false;
    for(int i=0;i<u.gears;++i)if(!ratio_in_bounds(u.ratio[i])||(i&&u.ratio[i]>=u.ratio[i-1]))return false;
    return true;
}
// A setup belongs to a car with the same number of forward gears.
inline bool setup_fits(const GearStock& s,const GearSetup& u) noexcept {
    return valid_stock(s)&&valid_setup(u)&&u.gears==s.count-s.first;
}
inline GearSetup stock_setup(const GearStock& s) noexcept {
    GearSetup u{};
    if(!valid_stock(s))return u;
    u.gears=s.count-s.first;u.final_drive=s.final_drive;
    for(int i=0;i<u.gears;++i)u.ratio[i]=s.ratios[s.first+i];
    return u;
}
inline bool same_as_stock(const GearStock& s,const GearSetup& u) noexcept {
    if(!setup_fits(s,u)||std::abs(u.final_drive-s.final_drive)>0.0005f)return false;
    for(int i=0;i<u.gears;++i)if(std::abs(u.ratio[i]-s.ratios[s.first+i])>0.0005f)return false;
    return true;
}
// The list handed to the game's gearbox step. The game multiplies it by the
// car's own final gear, so a changed final gear is folded into every entry,
// reverse included.
inline bool build_ratios(const GearStock& s,const GearSetup& u,std::array<float,16>& out) noexcept {
    if(!setup_fits(s,u))return false;
    const float factor=u.final_drive/s.final_drive;
    std::array<float,16> next=s.ratios;
    for(int i=0;i<s.count;++i){
        next[i]=(i<s.first?s.ratios[i]:u.ratio[i-s.first])*factor;
        if(!std::isfinite(next[i]))return false;
    }
    out=next;return true;
}
// Rows are the forward gears from first, then the final gear. A gear stays
// between half and twice the car's own value and between its neighbours; the
// final gear between 0.6 and 1.6 times its own.
inline constexpr float final_low=0.6f,final_high=1.6f,gear_low=0.5f,gear_high=2.f;
struct GearLimits {float low{},high{},own{},now{};bool ok{};};
inline GearLimits gear_limits(const GearStock& s,const GearSetup& u,int row) noexcept {
    GearLimits l{};
    if(!setup_fits(s,u)||row<0||row>u.gears)return l;
    const bool final_row=row==u.gears;
    l.own=final_row?s.final_drive:s.ratios[s.first+row];
    l.now=final_row?u.final_drive:u.ratio[row];
    l.low=l.own*(final_row?final_low:gear_low);l.high=l.own*(final_row?final_high:gear_high);
    if(!final_row){
        if(row+1<u.gears)l.low=std::max(l.low,u.ratio[row+1]+gear_gap);
        if(row>0)l.high=std::min(l.high,u.ratio[row-1]-gear_gap);
    }
    l.ok=l.low<=l.high;
    return l;
}
// Stepping back onto the car's own value restores it exactly.
inline GearSetup adjust_gear(const GearStock& s,GearSetup u,int row,float delta) noexcept {
    const auto l=gear_limits(s,u,row);
    if(!l.ok||!std::isfinite(delta)||delta==0.f)return u;
    float next=std::round((l.now+delta)*1000.f)/1000.f;
    if(std::abs(next-l.own)<std::abs(delta)*0.5f)next=l.own;
    next=std::clamp(next,l.low,l.high);
    // A value already outside the limits is never pushed further out, nor
    // thrown across them by a step the other way.
    if((delta>0.f&&next<l.now)||(delta<0.f&&next>l.now))return u;
    (row==u.gears?u.final_drive:u.ratio[row])=next;
    return u;
}
// A dragged value: the same limits, snapping to the car's own when close.
inline GearSetup set_gear(const GearStock& s,GearSetup u,int row,float value) noexcept {
    const auto l=gear_limits(s,u,row);
    if(!l.ok||!std::isfinite(value))return u;
    float next=std::round(value*1000.f)/1000.f;
    if(std::abs(next-l.own)<=l.own*0.006f)next=l.own;
    (row==u.gears?u.final_drive:u.ratio[row])=std::clamp(next,l.low,l.high);
    return u;
}
inline GearSetup reset_gear(const GearStock& s,GearSetup u,int row) noexcept {
    if(!setup_fits(s,u)||row<0||row>u.gears)return u;
    GearSetup next=u;
    if(row==u.gears)next.final_drive=s.final_drive;else next.ratio[row]=s.ratios[s.first+row];
    // Its neighbours may have moved past the car's own value since.
    return valid_setup(next)?next:u;
}

// Saved setups, one per car model: "<model> <final> <first gear> ... <top>".
using GearBook=std::map<uint64_t,GearSetup>;
inline constexpr size_t max_gear_books=256,max_gear_file=32768;
inline std::optional<GearBook> read_gears(std::string_view text) {
    if(text.size()>max_gear_file)return {};
    GearBook book;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-gears-v1")return {};header=true;continue;}
        if(line.empty())continue;
        uint64_t model{};GearSetup u{};
        const char* at=line.data();const char* stop=line.data()+line.size();
        const auto m=std::from_chars(at,stop,model,16);
        if(m.ec!=std::errc{}||!model)return {};
        at=m.ptr;int values=0;
        while(at<stop){
            if(*at!=' ')return {};
            ++at;float v{};
            const auto r=std::from_chars(at,stop,v);
            if(r.ec!=std::errc{}||values>16)return {};
            at=r.ptr;
            if(values==0)u.final_drive=v;else u.ratio[values-1]=v;
            ++values;
        }
        u.gears=values-1;
        if(!valid_setup(u)||book.size()>=max_gear_books||!book.emplace(model,u).second)return {};
    }
    if(!header)return {};
    return book;
}
inline std::string write_gears(const GearBook& book) {
    std::string out="motorsport-gears-v1\n";
    const auto number=[&out](auto v,auto... form){
        char text[32];const auto r=std::to_chars(text,text+sizeof(text),v,form...);
        out.append(text,r.ptr);
    };
    for(const auto& [model,u]:book){
        if(!model||!valid_setup(u))continue;
        number(model,16);out+=' ';number(u.final_drive);
        for(int i=0;i<u.gears;++i){out+=' ';number(u.ratio[i]);}
        out+='\n';
    }
    return out;
}
}

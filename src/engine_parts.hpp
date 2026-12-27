#pragma once
// The reference's engine parts, forced induction and power limiter, applied to the
// title's torque lookup.
//
// The reference's figures for a part are three percentages (high, low and middle revs),
// and fitting parts multiplies them together. The torque at a speed is then a
// straight line from the low figure at the first point of the curve to the high
// one at the last, bent through the middle figure halfway when any part has one;
// the power limiter multiplies the whole curve.
//
// A turbo kit also has a boost figure, up to two turbines with the revs at which
// each is fully in, and a response figure. Its gain above the car's own torque
// comes in with revs, as the reference's boost does (a parabola up to that speed, falling
// gently past it), and with time after the pedal goes down. The reference's time unit for
// the response was not found: the mod takes 40 / response seconds. A
// supercharger gains its figures at once. Sources: docs/ENGINE_RESEARCH.md.
//
// The figures themselves come from the player's own the reference game (tools/ref_parts.py) and
// sit in ref-parts.txt; none are built into the mod.
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace motorsport {
// A turbine as the reference's part data has it: boost in tenths, the revs it is fully in
// at in hundreds, and its response.
struct TurbineFigures {
    int boost{},rpm{},response{};
    bool operator==(const TurbineFigures&) const noexcept=default;
};
// One part's figures: torque in percent, then how much it moves the redline,
// the rev limit and the curve, in rpm; for forced induction the boost in tenths
// and the turbines.
struct PartFigures {
    int high{100},low{100},mid{};
    int redline{},limit{},shift{};
    int boost{};
    std::array<TurbineFigures,2> turbine{};
    bool operator==(const PartFigures&) const noexcept=default;
};
using PartTable=std::map<std::string,PartFigures,std::less<>>;
inline constexpr size_t max_part_file=16384;
// "<part> <high> <low> <mid> <redline> <limit> <shift>" after the header, and for
// forced induction "<boost> <boost1> <rpm1> <response1> <boost2> <rpm2>
// <response2>" after that; lines starting with # are remarks.
inline std::optional<PartTable> read_part_figures(std::string_view text) {
    if(text.size()>max_part_file)return {};
    PartTable table;bool header=false;
    while(!text.empty()){
        const auto end=text.find('\n');
        std::string_view line=text.substr(0,end);
        text.remove_prefix(end==std::string_view::npos?text.size():end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(!header){if(line!="motorsport-ref-parts-v1")return {};header=true;continue;}
        if(line.empty()||line.front()=='#')continue;
        const auto space=line.find(' ');
        if(space==std::string_view::npos||!space)return {};
        const std::string name(line.substr(0,space));
        const char* at=line.data()+space;const char* stop=line.data()+line.size();
        std::array<int,13> v{};size_t n=0;
        for(;at<stop&&n<v.size();++n){
            if(*at!=' ')return {};
            const auto r=std::from_chars(at+1,stop,v[n]);
            if(r.ec!=std::errc{})return {};
            at=r.ptr;
        }
        PartFigures f{v[0],v[1],v[2],v[3],v[4],v[5]};
        f.boost=v[6];f.turbine={{{v[7],v[8],v[9]},{v[10],v[11],v[12]}}};
        const auto percent=[](int p){return p>=40&&p<=300;};
        const auto rpm=[](int r){return r>=0&&r<=2000;};
        const auto turbine=[](const TurbineFigures& t){
            return t.boost==0?t.rpm==0&&t.response==0:t.boost>0&&t.boost<=50&&t.rpm>=5&&t.rpm<=200&&t.response>=1&&t.response<=255;
        };
        const bool forced=f.boost!=0||f.turbine[0].boost!=0;
        if(at!=stop||(n!=6&&n!=13)||!percent(f.high)||!percent(f.low)||(f.mid&&!percent(f.mid))||!rpm(f.redline)||!rpm(f.limit)||!rpm(f.shift)||
           (forced&&(f.boost<=0||f.boost>50||!f.turbine[0].boost))||!turbine(f.turbine[0])||!turbine(f.turbine[1])||
           !table.emplace(name,f).second)return {};
    }
    if(!header)return {};
    return table;
}

// The fitted parts' figures multiplied together, as the reference game does it.
struct TorqueFigures {
    // Factors; no middle figure is 0.
    float low{1.f},mid{},high{1.f};
    bool operator==(const TorqueFigures&) const noexcept=default;
};
inline void fit_figures(TorqueFigures& t,const PartFigures& p) noexcept {
    t.high*=float(p.high)*0.01f;
    t.low*=float(p.low)*0.01f;
    if(p.mid)t.mid=(t.mid>0.f?t.mid:1.f)*float(p.mid)*0.01f;
}
// The straight line through the figures at a share (0 to 1) of the rev range.
inline float figure_at(const TorqueFigures& t,float share) noexcept {
    if(t.mid<=0.f)return t.low+(t.high-t.low)*share;
    if(share>0.5f)return t.mid+(t.high-t.mid)*(share-0.5f)*2.f;
    return t.low+(t.mid-t.low)*share*2.f;
}

// A turbocharger or supercharger on the car: its figures, and for a turbo its
// boost. No kit has every boost figure 0 and `charger` false.
struct Forced {
    TorqueFigures torque;
    // Turbo only: the most boost, and each turbine's boost, full-in revs and
    // response.
    float boost{};
    std::array<float,2> turbine_boost{},turbine_rpm{};
    float response{};
    bool fitted{},charger{};
    bool operator==(const Forced&) const noexcept=default;
};
inline Forced forced_induction(const PartFigures& p) noexcept {
    Forced f{};
    fit_figures(f.torque,p);f.fitted=true;f.charger=!p.boost;
    if(f.charger)return f;
    f.boost=float(p.boost)*0.1f;
    for(size_t i=0;i<2;++i){f.turbine_boost[i]=float(p.turbine[i].boost)*0.1f;f.turbine_rpm[i]=float(p.turbine[i].rpm)*100.f;}
    f.response=float(p.turbine[0].response);
    return f;
}
// The reference's boost at a speed with the pedal long down.
inline float boost_at(const Forced& f,float rpm) noexcept {
    float sum=0.f;
    for(size_t i=0;i<2;++i){
        const float peak=f.turbine_rpm[i],full=f.turbine_boost[i];
        if(!(peak>0.f)||!(rpm>0.f))continue;
        const float r=rpm/peak;
        if(r<1.f)sum+=full*(1.f-(1.f-r)*(1.f-r));
        else if(r<3.f)sum+=full*(1.f-0.25f*(r-1.f)*(r-1.f));
    }
    return std::min(sum,f.boost);
}
// How much of the kit's boost is in at a speed, against the most it has.
inline float boost_share(const Forced& f,float rpm) noexcept {
    const float most=std::min(f.boost,f.turbine_boost[0]+f.turbine_boost[1]);
    return most>0.f?std::clamp(boost_at(f,rpm)/most,0.f,1.f):0.f;
}
// Boost building (or falling) towards where the pedal asks, over dt seconds.
inline float spool_step(const Forced& f,float spool,float throttle,float dt) noexcept {
    if(!f.fitted||f.charger||!(f.response>0.f)||!(dt>0.f&&dt<1.f))return 0.f;
    const float seconds=40.f/f.response;
    const float target=std::clamp(std::abs(throttle),0.f,1.f);
    const float s=std::isfinite(spool)?std::clamp(spool,0.f,1.f):0.f;
    return s+(target-s)*(1.f-std::exp(-dt/seconds));
}

// What a car's engine gets: its parts, forced induction and the power limiter
// in percent.
inline constexpr int limiter_min=50,limiter_max=100;
struct EngineSetup {
    int limiter{limiter_max};
    bool operator==(const EngineSetup&) const noexcept=default;
};
inline bool valid_engine(const EngineSetup& s) noexcept {return s.limiter>=limiter_min&&s.limiter<=limiter_max;}
struct EngineBuild {
    TorqueFigures torque;
    int limiter{limiter_max};
    Forced forced{};
    // The reference's nitrous tank in seconds, 0 none, and the additive's factor.
    int nitrous_s{};
    float additive{1.f};
    bool operator==(const EngineBuild&) const noexcept=default;
};
inline bool changes_engine(const EngineBuild& b) noexcept {return !(b==EngineBuild{});}
// The factor on the title's torque at a speed, for an engine whose curve runs
// from idle to limit (rad/s), with a turbo's boost at `spool` (0 to 1).
inline float torque_scale(const EngineBuild& b,float speed,float idle,float limit,float spool=1.f) noexcept {
    const float limiter=float(b.limiter)*0.01f*b.additive;
    if(!(limit>idle)||!std::isfinite(speed))return limiter;
    const float share=(std::clamp(speed,idle,limit)-idle)/(limit-idle);
    float scale=figure_at(b.torque,share)*limiter;
    if(!b.forced.fitted)return scale;
    const float kit=figure_at(b.forced.torque,share);
    if(b.forced.charger)return scale*kit;
    // Below the car's own torque (a big turbo at low revs) it is there at once.
    const float off=std::min(1.f,kit);
    const float in=std::clamp(spool,0.f,1.f)*boost_share(b.forced,speed*9.5492965855f);
    return scale*(off+(kit-off)*in);
}

// The reference's nitrous gives 30% while it fires. The title's own adds `title_power`
// to 1 in the torque lookup (0.45 on the part measured); the reference's takes its place.
inline constexpr float nitrous_power=0.30f;
inline float nitrous_scale(float title_power) noexcept {
    if(!std::isfinite(title_power)||title_power<0.f)title_power=0.f;
    return (1.f+nitrous_power)/(1.f+title_power);
}
// The tank after `dt` seconds of firing, when a full one lasts `lasts` seconds.
inline float nitrous_burn(float level,float capacity,int lasts,float dt) noexcept {
    if(!std::isfinite(level))return 0.f;
    if(lasts<=0||!(capacity>0.f)||!(dt>0.f&&dt<1.f))return level;
    return std::max(0.f,level-capacity*dt/float(lasts));
}
}

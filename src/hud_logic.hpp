#pragma once
// The dashboard's own state: which version shows, and what it works out from the
// car's readings and keeps over time. No game calls; drawing is hud_paint.hpp's.
#include "manual_policy.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <sstream>
#include <string>

namespace motorsport::hud {
enum class Mode { full, minimal, telemetry, off };
inline const char* mode_name(Mode m) noexcept {
    switch(m){
    case Mode::full:return "full";
    case Mode::minimal:return "minimal";
    case Mode::telemetry:return "telemetry";
    default:return "off";
    }
}
inline constexpr float mph_per_mps=2.236936f,kmh_per_mps=3.6f;
struct Tyre {int grade{};float worn{};bool burst{};float temp{-1.f};uint8_t surface{};float load{};float slip_lat{};float slip_long{};};
// One tick's readings of the player's car.
struct Sample {
    // The garage's key for the car.
    uint64_t model{};
    // Metres a second, the part of it along the car, and how fast the car turns
    // (radians a second, to the left).
    float speed{},ahead{},turning{};
    std::optional<float> rpm,redline;
    // The gearbox's own numbers; `gears` is false while it cannot be read.
    bool gears{};
    int engaged{},first{1},reverse{};
    float throttle{},brake{},clutch{},steer_deg{};
    bool handbrake{},engine_running{true};
    // 1 sound, 0 dead: the title's own scale.
    float engine_health{1.f};
    // Litres; the nitrous tank in its own units, a size of 0 meaning there is none.
    float fuel{},tank{},nitrous{},nitrous_size{};
    bool nitrous_firing{};
    // Bar, on a car with forced induction of ours.
    std::optional<float> boost;
    float boost_full{};
    // Front left, front right, rear left, rear right.
    std::array<Tyre,4> tyres{};
    // Levels of the driving aids, and whether they are acting now.
    int tcs{},oversteer{},understeer{};
    bool traction_acting{},stability_acting{};
    bool manual{},arming{},stalled{};
    // An H-pattern lever with no gear engaged, and gears it was refused.
    bool neutral{};
    uint32_t refusals{};
    bool missing{};
    int forward_gears{};
    ManualResult reason{ManualResult::idle};
    // The key that switches manual.
    const char* key{"F2"};
    // A view from the driver's seat, where the car's own dials are in sight.
    bool first_person{};
    // Active road surface group (wheel::Surface, 0 = unknown).
    uint8_t road_surface{};
};
// What to draw.
struct View {
    Mode layout{Mode::full};
    Sample car;
    bool metric{};
    int speed{};
    // The revs shown, the engine's limit and where the dial ends.
    float rpm{},redline{},dial{8000.f};
    // 0 to 1 as the revs near the limit; `shift_now` once there.
    float shift{};
    bool shift_now{};
    // '1' to '9', 'n', 'r', or 0 when not known.
    char gear{};
    // The g meter's dot: the force felt, right and back positive.
    float across{},along{};
    float odometer_km{},trip_km{};
    // In the units shown.
    float top{};
    // Seconds from a standstill to 60 mph or 100 km/h: the run going on or just
    // ended, and the best of this sitting. Negative for none.
    float launch{-1.f},best{-1.f};
    bool launching{};
    // Additional Stage 6 performance traps (populated from perf::Timer).
    float quarter_s{-1.f},quarter_trap{};
    float brake_dist_m{-1.f},brake_s{-1.f};
    float rolling_s{-1.f};
    bool traction_lit{},stability_lit{};
    // A line for a moment, and one for as long as something is wrong.
    std::string notice,warning;
    // Seconds since the dashboard started, for blinking.
    float time{};
};
// The dial ends at the next thousand a little past the limit.
inline float dial_end(float redline) noexcept {
    return redline>500.f?std::max(4000.f,std::ceil(redline*1.08f/1000.f)*1000.f):8000.f;
}
class Dash {
public:
    static constexpr float launch_limit=25.f;
    Mode mode{Mode::full};
    bool metric{};
    // Metres driven in each car, kept by the plugin between sittings.
    std::map<uint64_t,double> travelled;
    bool travelled_changed{};

    // The toggle key as held. A press steps full, minimal, off; with shift it
    // changes the units. True when something changed.
    bool key(bool down,bool shift) {
        const bool pressed=down&&!was_down_;
        was_down_=down;
        if(!pressed)return false;
        if(shift){metric=!metric;say(metric?"SPEED IN KM/H":"SPEED IN MPH",1.8f);launch_=best_=-1.f;running_=false;top_=0.f;}
        else {
            mode=mode==Mode::full?Mode::minimal:mode==Mode::minimal?Mode::telemetry:mode==Mode::telemetry?Mode::off:Mode::full;
            say(mode==Mode::full?"DASHBOARD FULL":mode==Mode::minimal?"DASHBOARD MINIMAL":mode==Mode::telemetry?"TELEMETRY PAGE":"DASHBOARD OFF",1.8f);
        }
        return true;
    }
    // A key held while the keys were not ours is not a press afterwards.
    void deaf() noexcept {was_down_=true;}
    void say(std::string text,float seconds) {notice_=std::move(text);notice_until_=time_+seconds;}

    View step(const Sample& s,float seconds) {
        const float dt=std::clamp(std::isfinite(seconds)?seconds:0.f,0.f,0.5f);
        time_+=dt;
        const float speed=std::isfinite(s.speed)?std::clamp(std::abs(s.speed),0.f,150.f):0.f;
        const float unit=metric?kmh_per_mps:mph_per_mps;
        if(s.model!=model_){
            model_=s.model;trip_=0.0;top_=0.f;running_=false;armed_=false;launch_=-1.f;best_=-1.f;
            rpm_=s.rpm.value_or(0.f);ahead_.reset();across_=along_=0.f;
            manual_was_=s.manual;reason_was_=s.reason;refusals_was_=s.refusals;
        }
        if(model_&&dt>0.f&&speed>0.3f){
            const double metres=double(speed)*dt;
            travelled[model_]+=metres;trip_+=metres;travelled_changed=true;
        }
        top_=std::max(top_,speed*unit);
        launch_step(speed,dt);
        notices(s);

        View out{};
        out.car=s;out.metric=metric;out.time=time_;
        out.layout=mode==Mode::off?Mode::off:mode==Mode::telemetry?Mode::telemetry:(s.first_person||mode==Mode::minimal?Mode::minimal:Mode::full);
        out.speed=int(std::min(speed*unit+0.5f,999.f));
        const auto ease=[dt](float tau){return 1.f-std::exp(-dt/tau);};
        const float revs=s.rpm&&std::isfinite(*s.rpm)?std::clamp(*s.rpm,0.f,30000.f):0.f;
        rpm_+=(revs-rpm_)*ease(0.04f);
        out.rpm=rpm_;
        out.redline=s.redline&&std::isfinite(*s.redline)&&*s.redline>500.f&&*s.redline<30000.f?*s.redline:0.f;
        out.dial=dial_end(out.redline);
        if(out.redline>0.f){
            const float ratio=revs/out.redline;
            out.shift=std::clamp((ratio-0.62f)/0.35f,0.f,1.f);
            out.shift_now=ratio>=0.97f;
        }
        out.gear=gear_of(s);
        if(dt>0.f&&std::isfinite(s.ahead+s.turning)){
            const float along=ahead_?(s.ahead-*ahead_)/dt/9.81f:0.f;
            const float across=s.ahead*s.turning/9.81f;
            along_+=(std::clamp(along,-2.f,2.f)-along_)*ease(0.18f);
            across_+=(std::clamp(across,-2.f,2.f)-across_)*ease(0.18f);
            ahead_=s.ahead;
        }
        out.across=across_;out.along=along_;
        if(const auto at=travelled.find(model_);at!=travelled.end())out.odometer_km=float(at->second/1000.0);
        out.trip_km=float(trip_/1000.0);
        out.top=top_;
        out.launching=running_;
        out.launch=running_?run_:time_<launch_until_?launch_:-1.f;
        out.best=best_;
        if(s.traction_acting)traction_until_=time_+0.25f;
        if(s.stability_acting)stability_until_=time_+0.25f;
        out.traction_lit=time_<traction_until_;out.stability_lit=time_<stability_until_;
        if(time_<notice_until_)out.notice=notice_;
        if(s.arming)out.notice="CHECKING THE GEARBOX";
        out.warning=warning_of(s);
        return out;
    }
    static char gear_of(const Sample& s) noexcept {
        if(!s.gears)return 0;
        if(s.manual&&s.neutral)return 'n';
        if(s.engaged==s.reverse)return 'r';
        if(s.engaged<s.first)return 'n';
        const int gear=s.engaged-s.first+1;
        return gear>=1&&gear<=9?char('0'+gear):0;
    }
private:
    void launch_step(float speed,float dt) noexcept {
        const float target=metric?100.f/kmh_per_mps:60.f/mph_per_mps;
        if(speed<0.2f){armed_=true;running_=false;return;}
        if(!running_){
            if(!armed_||speed<0.5f)return;
            running_=true;armed_=false;run_=0.f;
        }else run_+=dt;
        if(speed>=target){
            running_=false;launch_=run_;launch_until_=time_+8.f;
            if(best_<0.f||launch_<best_)best_=launch_;
        }else if(run_>launch_limit)running_=false;
    }
    void notices(const Sample& s) {
        if(s.manual!=manual_was_){
            if(s.manual){
                std::string text="MANUAL    ;  UP    '  DOWN    ";text+=s.key;text+="  AUTOMATIC";
                say(std::move(text),4.f);
            }else say("AUTOMATIC",1.8f);
            manual_was_=s.manual;
        }
        // After the line for manual itself, which this matters more than.
        const bool backwards=s.manual&&gear_of(s)=='r';
        if(backwards&&!backwards_was_)say("REVERSE:  S DRIVES BACK,  ; FOR 1ST",3.5f);
        backwards_was_=backwards;
        if(s.reason!=reason_was_){
            if(s.manual&&s.reason==ManualResult::reverse)say(gear_of(s)=='r'?"STOP, THEN ; FOR 1ST":"STOP, THEN ' FOR REVERSE",2.5f);
            else if(s.manual&&s.reason==ManualResult::boundary)say("GEAR LIMIT",1.f);
            reason_was_=s.reason;
        }
        if(s.refusals>refusals_was_&&s.manual){
            if(s.missing&&s.forward_gears>0)say("THIS CAR HAS "+std::to_string(s.forward_gears)+(s.forward_gears==1?" GEAR":" GEARS"),2.2f);
            else say("NOT IN GEAR:  CLUTCH FIRST",1.8f);
        }
        refusals_was_=s.refusals;
    }
    static std::string warning_of(const Sample& s) {
        if(s.stalled)return "STALLED    HOLD CLUTCH AND GAS, KEEP THE GAS AS YOU LET GO";
        for(const auto& tyre:s.tyres)if(tyre.burst)return "TYRE BURST";
        if(s.engine_health<0.2f)return "ENGINE BADLY DAMAGED";
        if(s.tank>0.f&&s.fuel<=0.01f)return "OUT OF FUEL";
        return {};
    }
    bool was_down_{},armed_{},running_{},manual_was_{},backwards_was_{};
    uint64_t model_{};
    float time_{},rpm_{},across_{},along_{},top_{},run_{},launch_{-1.f},best_{-1.f},launch_until_{};
    float notice_until_{},traction_until_{},stability_until_{};
    double trip_{};
    std::optional<float> ahead_;
    ManualResult reason_was_{ManualResult::idle};
    uint32_t refusals_was_{};
    std::string notice_;
};
// The cars' odometers as a file: a line for each, the key in hex and metres.
inline std::string write_travelled(const std::map<uint64_t,double>& book) {
    std::ostringstream out;out.imbue(std::locale::classic());
    out.precision(17);
    for(const auto& [model,metres]:book)out<<std::hex<<model<<std::dec<<' '<<metres<<'\n';
    return out.str();
}
inline std::map<uint64_t,double> read_travelled(const std::string& text) {
    std::map<uint64_t,double> out;
    std::istringstream lines(text);
    for(std::string line;std::getline(lines,line);){
        std::istringstream in(line);in.imbue(std::locale::classic());
        uint64_t model{};double metres{};
        if(in>>std::hex>>model>>std::dec>>metres&&model&&std::isfinite(metres)&&metres>=0.0&&metres<1e10)out[model]=metres;
    }
    return out;
}
}

#pragma once
// Repeatable acceleration and stopping measurements (Stage 6).
// Pure math state machine: standing-start traps (0-60 mph / 0-100 km/h,
// 0-100 mph / 0-200 km/h, 1/4 mile time + trap speed), rolling trap
// (60-100 mph / 100-200 km/h), and braking distance traps (60-0 mph / 100-0 km/h)
// with linear sub-frame interpolation for repeatability.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <sstream>
#include <string>

namespace motorsport::perf {

inline constexpr float mph_per_mps=2.236936f;
inline constexpr float kmh_per_mps=3.6f;
inline constexpr float ft_per_m=3.28084f;
inline constexpr float quarter_mile_m=402.336f;

inline constexpr float v_60_mph=60.f/mph_per_mps;     // 26.8224 m/s
inline constexpr float v_100_mph=100.f/mph_per_mps;   // 44.7040 m/s
inline constexpr float v_100_kmh=100.f/kmh_per_mps;   // 27.7778 m/s
inline constexpr float v_200_kmh=200.f/kmh_per_mps;   // 55.5556 m/s

enum class EventKind : uint8_t {
    none = 0,
    sprint,        // 0-60 mph or 0-100 km/h
    high_sprint,   // 0-100 mph or 0-200 km/h
    quarter_mile,  // 402.336 m standing quarter
    rolling,       // 60-100 mph or 100-200 km/h
    braking,       // 60-0 mph or 100-0 km/h
};

inline const char* event_name(EventKind k) noexcept {
    switch(k){
    case EventKind::sprint:return "sprint";
    case EventKind::high_sprint:return "high-sprint";
    case EventKind::quarter_mile:return "quarter-mile";
    case EventKind::rolling:return "rolling";
    case EventKind::braking:return "braking";
    default:return "none";
    }
}

struct CompletedRun {
    EventKind kind{EventKind::none};
    uint64_t model{};
    bool metric{};
    float time_s{};
    float distance_m{};
    float trap_mps{};
};

struct Best {
    float sprint_s{-1.f};
    float high_sprint_s{-1.f};
    float quarter_s{-1.f};
    float quarter_trap_mps{};
    float rolling_s{-1.f};
    float brake_dist_m{-1.f};
    float brake_s{-1.f};
};

struct Snapshot {
    bool accel_active{};
    bool brake_active{};
    bool rolling_active{};
    float accel_s{-1.f};
    float sprint_s{-1.f};
    float high_sprint_s{-1.f};
    float quarter_s{-1.f};
    float quarter_trap_mps{};
    float rolling_s{-1.f};
    float brake_dist_m{-1.f};
    float brake_s{-1.f};
    Best best{};
};

class Timer {
public:
    static constexpr float stop_mps=0.25f;
    static constexpr float start_mps=0.5f;
    static constexpr float max_accel_s=35.f;
    static constexpr float max_rolling_s=25.f;
    static constexpr float max_brake_s=15.f;
    static constexpr float display_hold_s=10.f;

    void reset_run() noexcept {
        accel_armed_=false;accel_on_=false;accel_t_=0.f;accel_dist_=0.f;
        got_sprint_=false;got_high_=false;got_quarter_=false;
        roll_armed_=false;roll_on_=false;roll_t_=0.f;
        brake_armed_=false;brake_on_=false;brake_t_=0.f;brake_dist_=0.f;
        prev_v_=0.f;has_prev_=false;
    }

    // Advances timers by `dt` seconds. Returns a completed run if any trap crossed
    // this tick (at most one per tick; standing traps checked in order).
    std::optional<CompletedRun> step(uint64_t model,float speed_mps,float throttle,float brake,bool metric,float dt_raw) {
        const float dt=std::clamp(std::isfinite(dt_raw)?dt_raw:0.f,0.f,0.5f);
        time_+=dt;
        if(model!=model_||metric!=metric_){
            model_=model;metric_=metric;
            reset_run();
            last_sprint_=last_high_=last_quarter_=last_rolling_=last_brake_dist_=last_brake_s_=-1.f;
            last_quarter_trap_=0.f;
            hold_sprint_=hold_quarter_=hold_rolling_=hold_brake_=0.f;
        }
        const float v=std::isfinite(speed_mps)?std::clamp(std::abs(speed_mps),0.f,200.f):0.f;
        if(!has_prev_){prev_v_=v;has_prev_=true;return std::nullopt;}
        const float v0=prev_v_;
        prev_v_=v;
        if(dt<=0.f)return std::nullopt;

        const float v_lo=metric_?v_100_kmh:v_60_mph;
        const float v_hi=metric_?v_200_kmh:v_100_mph;
        auto& best=bests_[model_];
        std::optional<CompletedRun> done;

        // Linear fraction of dt at which v crossed `target` from v0 to v.
        const auto cross_frac=[](float a,float b,float target) noexcept {
            const float dv=b-a;
            return std::abs(dv)>1e-5f?std::clamp((target-a)/dv,0.f,1.f):1.f;
        };

        // 1. Standing acceleration traps (0-60/0-100, 0-100/0-200, 1/4 mile).
        if(v<stop_mps){
            accel_armed_=true;accel_on_=false;accel_t_=0.f;accel_dist_=0.f;
            got_sprint_=got_high_=got_quarter_=false;
        }else if(!accel_on_){
            if(accel_armed_&&v>=start_mps){
                const float f=cross_frac(v0,v,start_mps);
                accel_on_=true;accel_armed_=false;
                accel_t_=dt*(1.f-f);
                accel_dist_=0.5f*(start_mps+v)*accel_t_;
            }
        }else{
            const float t_before=accel_t_;
            const float d_before=accel_dist_;
            accel_t_+=dt;
            const float step_d=0.5f*(v0+v)*dt;
            accel_dist_+=step_d;

            if(!got_sprint_&&v>=v_lo){
                const float t_hit=t_before+dt*cross_frac(v0,v,v_lo);
                got_sprint_=true;last_sprint_=t_hit;hold_sprint_=time_+display_hold_s;
                if(best.sprint_s<0.f||t_hit<best.sprint_s)best.sprint_s=t_hit;
                done=CompletedRun{EventKind::sprint,model_,metric_,t_hit,d_before+step_d*cross_frac(v0,v,v_lo),v_lo};
            }
            if(!got_high_&&v>=v_hi){
                const float t_hit=t_before+dt*cross_frac(v0,v,v_hi);
                got_high_=true;last_high_=t_hit;
                if(best.high_sprint_s<0.f||t_hit<best.high_sprint_s)best.high_sprint_s=t_hit;
                if(!done)done=CompletedRun{EventKind::high_sprint,model_,metric_,t_hit,accel_dist_,v_hi};
            }
            if(!got_quarter_&&accel_dist_>=quarter_mile_m){
                const float f=step_d>1e-5f?std::clamp((quarter_mile_m-d_before)/step_d,0.f,1.f):1.f;
                const float t_hit=t_before+dt*f;
                const float trap=v0+(v-v0)*f;
                got_quarter_=true;last_quarter_=t_hit;last_quarter_trap_=trap;hold_quarter_=time_+display_hold_s;
                if(best.quarter_s<0.f||t_hit<best.quarter_s){best.quarter_s=t_hit;best.quarter_trap_mps=trap;}
                if(!done)done=CompletedRun{EventKind::quarter_mile,model_,metric_,t_hit,quarter_mile_m,trap};
            }
            if(accel_t_>max_accel_s||(got_sprint_&&got_high_&&got_quarter_))accel_on_=false;
        }

        // 2. Rolling trap (60-100 mph / 100-200 km/h).
        if(v<v_lo*0.92f){
            roll_armed_=true;roll_on_=false;roll_t_=0.f;
        }else if(!roll_on_){
            if(roll_armed_&&v>=v_lo&&v>v0){
                const float f=cross_frac(v0,v,v_lo);
                roll_on_=true;roll_armed_=false;roll_t_=dt*(1.f-f);
            }
        }else{
            const float t_before=roll_t_;
            roll_t_+=dt;
            if(v>=v_hi){
                const float t_hit=t_before+dt*cross_frac(v0,v,v_hi);
                roll_on_=false;last_rolling_=t_hit;hold_rolling_=time_+display_hold_s;
                if(best.rolling_s<0.f||t_hit<best.rolling_s)best.rolling_s=t_hit;
                if(!done)done=CompletedRun{EventKind::rolling,model_,metric_,t_hit,0.f,v_hi};
            }else if(roll_t_>max_rolling_s||v<v_lo*0.85f){
                roll_on_=false;
            }
        }

        // 3. Braking trap (60-0 mph / 100-0 km/h).
        const bool braking_now=brake>0.2f||v<v0-0.25f*dt;
        if(v>=v_lo){
            brake_armed_=true;brake_on_=false;brake_t_=0.f;brake_dist_=0.f;
        }else if(!brake_on_){
            if(brake_armed_&&v0>=v_lo&&v<v_lo&&braking_now&&throttle<0.15f){
                const float f=cross_frac(v0,v,v_lo);
                const float rem_dt=dt*(1.f-f);
                brake_on_=true;brake_armed_=false;
                brake_t_=rem_dt;
                brake_dist_=0.5f*(v_lo+v)*rem_dt;
            }else if(v<v_lo*0.85f){
                brake_armed_=false;
            }
        }else{
            const float t_before=brake_t_;
            const float d_before=brake_dist_;
            brake_t_+=dt;
            const float step_d=0.5f*(v0+v)*dt;
            brake_dist_+=step_d;
            if(v<=stop_mps){
                const float f=cross_frac(v0,v,stop_mps);
                const float t_hit=t_before+dt*f;
                const float dist_hit=d_before+step_d*f;
                brake_on_=false;
                last_brake_dist_=dist_hit;last_brake_s_=t_hit;hold_brake_=time_+display_hold_s;
                if(best.brake_dist_m<0.f||dist_hit<best.brake_dist_m){best.brake_dist_m=dist_hit;best.brake_s=t_hit;}
                if(!done)done=CompletedRun{EventKind::braking,model_,metric_,t_hit,dist_hit,v_lo};
            }else if(brake_t_>max_brake_s||throttle>0.25f||v>v0+1.5f){
                brake_on_=false;
            }
        }

        return done;
    }

    [[nodiscard]] Snapshot snapshot() const noexcept {
        Snapshot s{};
        s.accel_active=accel_on_;
        s.brake_active=brake_on_;
        s.rolling_active=roll_on_;
        s.accel_s=accel_on_?accel_t_:-1.f;
        s.sprint_s=time_<hold_sprint_?last_sprint_:-1.f;
        s.high_sprint_s=last_high_;
        s.quarter_s=time_<hold_quarter_?last_quarter_:-1.f;
        s.quarter_trap_mps=last_quarter_trap_;
        s.rolling_s=time_<hold_rolling_?last_rolling_:-1.f;
        s.brake_dist_m=time_<hold_brake_?last_brake_dist_:-1.f;
        s.brake_s=time_<hold_brake_?last_brake_s_:-1.f;
        if(const auto it=bests_.find(model_);it!=bests_.end())s.best=it->second;
        return s;
    }

    static std::string csv_header() {
        return "tick_ms,model_hex,event,units,time_s,distance_m,trap_mps\n";
    }
    static std::string csv_row(uint64_t tick_ms,const CompletedRun& r) {
        std::ostringstream out;out.imbue(std::locale::classic());
        out<<tick_ms<<','<<std::hex<<r.model<<std::dec<<','<<event_name(r.kind)<<','<<(r.metric?"metric":"imperial")
           <<','<<r.time_s<<','<<r.distance_m<<','<<r.trap_mps<<'\n';
        return out.str();
    }

private:
    uint64_t model_{};
    bool metric_{};
    float time_{};
    float prev_v_{};
    bool has_prev_{};

    bool accel_armed_{},accel_on_{},got_sprint_{},got_high_{},got_quarter_{};
    float accel_t_{},accel_dist_{};

    bool roll_armed_{},roll_on_{};
    float roll_t_{};

    bool brake_armed_{},brake_on_{};
    float brake_t_{},brake_dist_{};

    float last_sprint_{-1.f},last_high_{-1.f},last_quarter_{-1.f},last_quarter_trap_{};
    float last_rolling_{-1.f},last_brake_dist_{-1.f},last_brake_s_{-1.f};
    float hold_sprint_{},hold_quarter_{},hold_rolling_{},hold_brake_{};
    std::map<uint64_t,Best> bests_;
};

}

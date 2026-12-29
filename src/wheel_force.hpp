#pragma once
// Force feedback: how the road and native tyres pull on the steering wheel, and
// what keeps that within bounds. Torque is -1 to 1 of the wheel's own, positive
// to the right. Supports both the original classic road model and the native
// physics-synchronous tyre SAT model with automatic fallback.
#include "wheel.hpp"
#include "wheel_surface.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace motorsport::wheel {
struct CarMotion {
    float forward{},right{};  // the car's speed along itself, m/s
    float yaw{};              // rad/s, positive turning left
    float road_angle{};       // of the front wheels, rad, positive left
    bool grounded{true};
};
// From the car, at the script's rate.
struct RoadForce {
    float align{};    // the tyres pulling the wheel towards where the car goes
    float damping{};  // against the wheel's speed
    float friction{}; // the weight of standing tyres
};
// Front axle ahead of the centre; the tyres' slip angle at half their grip and
// where their own trail is used up.
inline constexpr float front_axle_m=1.35f,slip_half=0.08f,slip_lost=0.16f;
inline float front_slip(const CarMotion& m) noexcept {
    const float across=m.right-m.yaw*front_axle_m;
    const float moving=std::atan2(-across,std::max(std::abs(m.forward),0.5f));
    return (m.forward<0.f?-m.road_angle:m.road_angle)-moving;
}
inline RoadForce road_force(const CarMotion& m) noexcept {
    RoadForce f;
    if(!std::isfinite(m.forward+m.right+m.yaw+m.road_angle))return f;
    const float speed=std::hypot(m.forward,m.right);
    const float rolling=std::clamp((speed-0.5f)/8.f,0.f,1.f);
    if(!m.grounded){f.damping=0.02f;return f;}
    f.damping=0.20f-0.12f*rolling;
    f.friction=0.28f*(1.f-rolling);
    const float slip=front_slip(m);
    const float grip=std::tanh(slip/slip_half);
    // Caster's trail stays; the tyre's own falls away as it slides, which is
    // what makes the wheel go light when the front lets go.
    const float trail=0.4f+0.6f*std::max(0.f,1.f-std::abs(slip)/slip_lost);
    const float load=0.75f+0.25f*std::clamp(speed/40.f,0.f,1.f);
    f.align=std::clamp(grip*trail*load*rolling*1.35f,-1.f,1.f);
    return f;
}
// At the wheel's rate, with its own position and speed. Position is -1 to 1 of
// its travel, speed in that per second, `lock` the position of full lock.
inline float wheel_torque(const RoadForce& f,float position,float speed,float lock) noexcept {
    float t=f.align-f.damping*std::clamp(speed,-4.f,4.f)-f.friction*std::clamp(speed*6.f,-1.f,1.f);
    // A wall past full lock.
    const float past=std::abs(position)-lock;
    if(past>0.f&&lock<0.999f)t-=std::copysign(std::min(past*25.f,1.f),position);
    return std::clamp(t,-1.f,1.f);
}

// Pure per-wheel physics-rate compression velocity estimator.
struct CompressionTracker {
    float prev_comp{};
    float vel{};
    uint64_t last_ms{};
    bool primed{};

    void reset() noexcept {*this=CompressionTracker{};}
    float update(float comp,float dt_s,uint64_t now_ms) noexcept {
        if(!std::isfinite(comp)){reset();return 0.f;}
        if(!primed||now_ms<last_ms||now_ms-last_ms>120){
            prev_comp=comp;vel=0.f;last_ms=now_ms;primed=true;
            return 0.f;
        }
        const float dt=std::clamp(std::isfinite(dt_s)&&dt_s>0.0005f?dt_s:0.008f,0.001f,0.05f);
        const float raw=std::clamp((comp-prev_comp)/dt,-8.f,8.f);
        const float alpha=std::clamp(dt/0.015f,0.05f,1.f);
        vel+=(raw-vel)*alpha;
        prev_comp=comp;last_ms=now_ms;
        return vel;
    }
};

// Per-wheel native physics sample from the verified final solver commit
// (0x1424f92f5 -> 0x1450a4da0). No object pointers.
struct TyreWheelInput {
    bool valid{},contact{},steered{},front{};
    float x{};              // lateral mount position, m (- left, + right)
    float force_lat{};      // +0xb40, N (+ right, same sign as slip_lat)
    float force_long{};     // +0xb44, N (+ forward)
    float slip_lat{};       // +0xb60, tan(slip_angle) (+ right-turn / - left-turn)
    float slip_long{};      // +0xb64, longitudinal slip ratio
    float peak_lat{};       // +0xb70, peak lateral slip in tangent space (~0.118)
    float load{};           // +0xbbc, normal load, N
    float comp{};           // +0x80, suspension displacement, m
    float comp_vel{};       // d(+0x80)/dt, m/s (+ compressing)
    float road_mu{};        // [+0xae0]+0x10
    float active_mu{};      // [+0xae8]+0x10
    float grip_scale{1.f};  // +0xbe0
    float integrity{1.f};   // +0x12d0 (1.0 intact -> 0.0 flat)
    float temp{-1.f};       // +0xbd8, native fast-flash tyre thermal value (<0 unknown)
    float wheel_speed{};    // +0xb94, longitudinal wheel speed, m/s
    Surface surface{Surface::unknown};
};

// Maps an arbitrary native wheel list into canonical [FL=0, FR=1, RL=2, RR=3]
// corner order using axle sign (`front`) and lateral offset (`x <= 0` left).
inline int map_wheel_corners(const TyreWheelInput* wheels,int count,std::array<TyreWheelInput,4>& out) noexcept {
    out={};
    if(!wheels||count<=0)return 0;
    int placed=0;
    for(int i=0;i<count;++i){
        const auto& w=wheels[i];
        if(!w.valid)continue;
        const bool is_front=w.front||w.steered;
        int slot=is_front?(w.x<=0.f?0:1):(w.x<=0.f?2:3);
        if(out[size_t(slot)].valid){
            const int alt=slot^1;
            if(!out[size_t(alt)].valid)slot=alt;
            else continue;
        }
        out[size_t(slot)]=w;
        ++placed;
    }
    return placed;
}

// Aggregated front-axle and contact telemetry consumed at the wheel thread rate.
struct TyreAxleState {
    bool valid{};
    bool any_contact{};
    int front_count{};
    float force_lat{};        // mean/combined front lateral force, N
    float slip_lat{};         // load-weighted front lateral slip (tangent)
    float peak_lat{};         // load-weighted front peak slip (tangent)
    float load_max{};         // peak front wheel load, N
    float rest_load{};        // reference static per-wheel front load, N
    float grip_ratio{1.f};    // active_mu * grip_scale / road_mu
    float comp_speed_diff{};  // FR comp_vel - FL comp_vel, m/s (+ right bump -> pulls left)
    float flat_bias{};        // flat front tyre steering pull (- left, + right)
    float flat_level{};       // max front flatness (0 intact .. 1 flat)
    Surface surface{Surface::unknown};
};

inline TyreAxleState aggregate_front_axle(const TyreWheelInput* wheels,int count,float rest_load_n) noexcept {
    TyreAxleState out{};
    if(!wheels||count<=0)return out;
    float weight_sum=0.f,slip_num=0.f,peak_num=0.f,grip_num=0.f;
    float force_sum=0.f;
    int force_count=0,front_contact=0;
    float fl_comp=0.f,fr_comp=0.f;
    bool has_fl=false,has_fr=false;
    float fl_flat=0.f,fr_flat=0.f;

    for(int i=0;i<count;++i){
        const auto& w=wheels[i];
        if(!w.valid)continue;
        if(w.contact){
            out.any_contact=true;
            out.surface=combine_surface(out.surface,w.surface);
        }
        const bool is_front=w.steered||w.front;
        if(!is_front)continue;
        ++out.front_count;
        const float flatness=std::isfinite(w.integrity)?std::clamp(1.f-w.integrity,0.f,1.f):0.f;
        out.flat_level=std::max(out.flat_level,flatness);
        if(w.x<-0.05f){
            fl_flat=std::max(fl_flat,flatness);
            if(w.contact&&std::isfinite(w.comp_vel)){fl_comp=w.comp_vel;has_fl=true;}
        }else if(w.x>0.05f){
            fr_flat=std::max(fr_flat,flatness);
            if(w.contact&&std::isfinite(w.comp_vel)){fr_comp=w.comp_vel;has_fr=true;}
        }
        if(!w.contact)continue;
        ++front_contact;
        const float load=std::isfinite(w.load)&&w.load>0.f?w.load:0.f;
        out.load_max=std::max(out.load_max,load);
        const float wt=std::max(load,100.f);
        if(std::isfinite(w.slip_lat)&&std::isfinite(w.peak_lat)&&w.peak_lat>0.01f){
            slip_num+=w.slip_lat*wt;
            peak_num+=w.peak_lat*wt;
            float g=1.f;
            if(std::isfinite(w.road_mu)&&w.road_mu>0.05f&&std::isfinite(w.active_mu)&&w.active_mu>0.f){
                const float sc=std::isfinite(w.grip_scale)?std::clamp(w.grip_scale,0.1f,2.f):1.f;
                g=std::clamp((w.active_mu*sc)/w.road_mu,0.15f,1.8f);
            }
            grip_num+=g*wt;
            weight_sum+=wt;
        }
        if(std::isfinite(w.force_lat)){
            force_sum+=w.force_lat;
            ++force_count;
        }
    }
    if(weight_sum>0.f){
        out.valid=true;
        out.slip_lat=slip_num/weight_sum;
        out.peak_lat=peak_num/weight_sum;
        out.grip_ratio=grip_num/weight_sum;
    }
    if(force_count>0)out.force_lat=force_sum/float(force_count);
    out.rest_load=std::isfinite(rest_load_n)&&rest_load_n>100.f?rest_load_n:(out.load_max>100.f?out.load_max:0.f);
    if(has_fl&&has_fr)out.comp_speed_diff=std::clamp(fr_comp-fl_comp,-6.f,6.f);
    else if(has_fr&&!has_fl)out.comp_speed_diff=std::clamp(fr_comp,-6.f,6.f);
    else if(has_fl&&!has_fr)out.comp_speed_diff=std::clamp(-fl_comp,-6.f,6.f);
    // A flat right front drags the car/wheel right; flat left drags left.
    out.flat_bias=std::clamp((fr_flat-fl_flat)*0.08f,-0.08f,0.08f);
    if(front_contact==0)out.valid=false;
    return out;
}

// Smooth profiled SAT curve: rises quickly to peak then eases in.
inline float ikt_profiled(float x,float gamma=1.f) noexcept {
    const float c=std::clamp(x,0.f,1.f);
    return c+(1.f-c)*(std::pow(c,gamma)*(gamma+1.f-gamma*c));
}

// Rises 0..peak -> 0..1, drops smoothly peak..2.5*peak -> 1..0 for genuine
// understeer lightening beyond peak front grip.
inline float ikt_slip_curve(float slip,float peak) noexcept {
    if(!std::isfinite(slip)||!std::isfinite(peak))return 0.f;
    const float p=std::max(peak,0.03f);
    const float a=std::abs(slip);
    float r=0.f;
    if(a<=p)r=a/p;
    else if(a<=2.5f*p)r=1.f-(a-p)/(1.5f*p);
    return std::copysign(ikt_profiled(r,1.f),slip);
}

// Soft-lock endstop spring and directional extra damper when physical range
// exceeds the vehicle's lock angle. Returns {torque, extra_damper}.
// Torque opposes over-travel; extra damper resists turning deeper into the stop
// and is zero when turning back out.
inline std::pair<float,float> soft_lock_wall(float position,float speed,float range_deg,float lock_deg) noexcept {
    if(!std::isfinite(position)||!std::isfinite(speed)||lock_deg<=10.f||range_deg<=lock_deg+1.f)
        return {0.f,0.f};
    const float mult=range_deg/lock_deg;
    const float eff=position*mult;
    if(eff>1.f){
        const float over=std::clamp((eff-1.f)/std::max(mult-1.f,0.05f),0.f,1.f);
        const float force=-(0.35f+1.45f*over);
        const float damp=speed>0.f?0.45f:0.f;
        return {force,damp};
    }
    if(eff<-1.f){
        const float over=std::clamp((-eff-1.f)/std::max(mult-1.f,0.05f),0.f,1.f);
        const float force=0.35f+1.45f*over;
        const float damp=speed<0.f?0.45f:0.f;
        return {force,damp};
    }
    return {0.f,0.f};
}

struct FfbSettings {
    FfbModel model{FfbModel::tyre};
    float wobble_damper{0.35f};  // 0..1
    float road_detail{0.60f};    // 0..1
    float wheel_range_deg{900.f};
    float lock_deg{540.f};
};

struct FfbFrame {
    CarMotion motion{};
    TyreAxleState axle{};
    bool engine_on{true};
    bool stalled{false};
    bool physics_fresh{false};
    float speed_mps{};
};

struct FfbBreakdown {
    float total{};
    float align{};
    float damping{};
    float soft_lock{};
    float detail{};
    bool used_tyre_model{};
};

// Dual-lane FFB synthesizer running at the wheel thread rate (~500 Hz).
// Output is still wrapped by ForceGuard (strength, slew, stale cut, runaway cut).
class TyreFfbEngine {
public:
    static constexpr float fade_in_s=1.0f;
    static constexpr float tau=6.2831853f;

    void reset() noexcept {
        active_s_=0.f;
        last_main_=0.f;
        last_detail_=0.f;
        surface_phase_=0.f;
        flat_phase_=0.f;
    }

    FfbBreakdown step(const FfbFrame& frame,const FfbSettings& cfg,float position,float speed,float dt) noexcept {
        FfbBreakdown out{};
        if(!std::isfinite(position)||!std::isfinite(speed)||!std::isfinite(dt)){reset();return out;}
        const float clamped_dt=std::clamp(dt,0.0005f,0.05f);
        active_s_=std::min(active_s_+clamped_dt,fade_in_s);
        const float u=std::clamp(active_s_/fade_in_s,0.f,1.f);
        const float fade=u*u*(3.f-2.f*u);

        const float pos=std::clamp(position,-1.f,1.f);
        const float vel=std::clamp(speed,-12.f,12.f);
        const float v=std::clamp(std::isfinite(frame.speed_mps)?frame.speed_mps:std::hypot(frame.motion.forward,frame.motion.right),0.f,75.f);
        const float v2=v*v;
        const float rolling=v2/(v2+9.f);
        const float moving=std::clamp((v-1.f)/5.f,0.f,1.f);
        const float engine_mult=(frame.stalled||!frame.engine_on)?2.f:1.f;
        const bool grounded=frame.motion.grounded&&(frame.physics_fresh?frame.axle.any_contact:true);

        // 1. Self-aligning torque: native tyre model with verified sign, or classic fallback.
        const bool use_tyre=cfg.model==FfbModel::tyre&&frame.physics_fresh&&frame.axle.valid&&
            frame.axle.any_contact&&frame.axle.peak_lat>0.02f&&v>1.2f&&frame.motion.forward>0.5f;
        out.used_tyre_model=use_tyre;

        float align=0.f;
        float base_damp=0.f;
        if(use_tyre){
            const float grip=std::clamp(frame.axle.grip_ratio,0.15f,1.8f);
            const float curve_r=ikt_slip_curve(frame.axle.slip_lat,frame.axle.peak_lat)*grip;
            float slip_sat=0.f;
            if(std::abs(frame.axle.force_lat)>1.f&&frame.axle.rest_load>100.f){
                const float trail=std::clamp(1.f-std::abs(frame.axle.slip_lat)/(2.5f*frame.axle.peak_lat),0.f,1.f);
                const float force_r=std::clamp(frame.axle.force_lat*trail*1.5f/frame.axle.rest_load,-1.5f,1.5f);
                const float cap=std::abs(curve_r)*1.25f;
                slip_sat=std::copysign(std::min(std::abs(force_r),cap),force_r);
            }else{
                float wf=frame.axle.rest_load>100.f?std::clamp(frame.axle.load_max/frame.axle.rest_load,0.f,2.f):1.f;
                if(wf<1.f)wf=std::pow(wf,2.5f);
                slip_sat=curve_r*wf;
            }
            const float vel_fade=std::clamp((v-0.5f)/2.f,0.f,1.f);
            const float hwy_scale=std::clamp(1.f-0.35f*std::clamp((v-20.f)/15.f,0.f,1.f),0.65f,1.f);
            const float snow_mult=frame.axle.surface==Surface::snow_ice?0.55f:1.f;
            // Verified 1.0.2.1 sign: steer right -> slip_lat > 0, force_lat > 0 -> restoring torque is LEFT (-).
            // Oversteer slide right -> slip_lat < 0, force_lat < 0 -> countersteering torque is RIGHT (+).
            const float caster=0.045f*rolling*std::tanh(2.2f*pos);
            align=std::clamp(-slip_sat*vel_fade*hwy_scale*snow_mult*0.92f-caster,-1.15f,1.15f);
            const float high_u=std::clamp((v*3.6f-30.f)/80.f,0.f,1.f);
            const float high=high_u*high_u*(3.f-2.f*high_u);
            base_damp=-((0.14f+0.15f*high)*std::tanh(0.55f*vel)+0.075f*(1.f-rolling)*std::tanh(4.f*vel))*engine_mult;
        }else{
            const RoadForce classic=road_force(frame.motion);
            const float snow_mult=(frame.physics_fresh&&frame.axle.surface==Surface::snow_ice)?0.55f:1.f;
            align=classic.align*snow_mult;
            base_damp=-(classic.damping*std::clamp(vel,-4.f,4.f)+classic.friction*std::clamp(vel*6.f,-1.f,1.f))*engine_mult;
        }

        // Flat front tyre pull when moving on the ground.
        if(grounded&&frame.physics_fresh&&std::abs(frame.axle.flat_bias)>0.0005f)
            align+=std::clamp(frame.axle.flat_bias,-0.08f,0.08f)*moving*std::clamp(cfg.road_detail,0.f,1.f);
        if(!grounded)align=0.f;

        // 2. Highway wobble viscous damper (suppresses hands-off 1 Hz weave).
        const float wobble_speed=std::clamp((v-12.f)/18.f,0.f,1.f);
        const float wobble_damp=-std::clamp(std::clamp(cfg.wobble_damper,0.f,1.f)*0.42f*wobble_speed*vel,-0.45f,0.45f);

        // 3. Soft-lock endstop spring and directional extra damper.
        const auto [lock_spring,lock_damp_k]=soft_lock_wall(pos,vel,cfg.wheel_range_deg,cfg.lock_deg);
        const float lock_damp=-std::clamp(lock_damp_k*vel,-0.45f,0.45f);
        const float total_damp=base_damp+wobble_damp+lock_damp;

        // 4. Detail lane: FL-vs-FR suspension kerb kick, surface texture, flat tyre wobble.
        float detail=0.f;
        const float road_gain=std::clamp(cfg.road_detail,0.f,1.f);
        if(grounded&&frame.physics_fresh&&road_gain>0.01f){
            if(std::abs(frame.axle.comp_speed_diff)>0.02f)
                detail+=std::clamp(-frame.axle.comp_speed_diff*0.24f*road_gain,-0.32f,0.32f);
            if(v>1.5f){
                const auto tex=surface_texture(frame.axle.surface,v);
                if(tex.amp>0.f){
                    surface_phase_=std::fmod(surface_phase_+clamped_dt*tex.hz,1.f);
                    const float wave=std::sin(tau*surface_phase_)+tex.harmonic*std::sin(2.f*tau*surface_phase_);
                    detail+=tex.amp*moving*road_gain*wave;
                }
            }
            if(frame.axle.flat_level>0.05f&&v>1.f){
                const float hz=std::min(v/2.1f,18.f);
                flat_phase_=std::fmod(flat_phase_+clamped_dt*hz,1.f);
                detail+=std::clamp(frame.axle.flat_level*0.08f,0.f,0.08f)*moving*road_gain*std::sin(tau*flat_phase_);
            }
        }

        // 5. Dual-lane slew smoothing + smoothstep engagement fade + soft saturation.
        const float main_target=align+total_damp+lock_spring;
        const float main_step=(std::abs(lock_spring)>0.05f?16.f:6.f)*clamped_dt;
        last_main_+=std::clamp(main_target-last_main_,-main_step,main_step);
        const float detail_target=std::clamp(detail,-0.45f,0.45f);
        const float detail_step=18.f*clamped_dt;
        last_detail_+=std::clamp(detail_target-last_detail_,-detail_step,detail_step);

        out.align=align;
        out.damping=total_damp;
        out.soft_lock=lock_spring;
        out.detail=last_detail_;
        out.total=std::clamp(std::tanh((last_main_+last_detail_)*fade),-1.f,1.f);
        return out;
    }

private:
    float active_s_{};
    float last_main_{};
    float last_detail_{};
    float surface_phase_{};
    float flat_phase_{};
};

// The last step before the motor: strength, a limit on how fast the force may
// change, silence when the game stops feeding it, and a cut if the wheel runs
// away, which a force the wrong way round does.
class ForceGuard {
public:
    static constexpr float slew_per_s=25.f,runaway_speed=1.6f;
    static constexpr uint64_t stale_ms=150,runaway_ms=120,cut_ms=3000;
    float step(float wanted,float strength,float speed,uint64_t now,uint64_t fed,float seconds) noexcept {
        if(!std::isfinite(wanted)||now<cut_until_||now-fed>stale_ms){out_=0.f;since_=0;return 0.f;}
        const float cap=std::clamp(strength,0.f,1.f);
        const float target=std::clamp(wanted,-1.f,1.f)*cap;
        const float most=slew_per_s*std::clamp(seconds,0.f,0.02f)*cap;
        out_+=std::clamp(target-out_,-most,most);
        // Pushing the same way the wheel is already flying.
        if(std::abs(speed)>runaway_speed&&std::abs(out_)>0.3f*cap&&out_*speed>0.f){
            if(!since_)since_=now;
            else if(now-since_>=runaway_ms){cut_until_=now+cut_ms;++cuts_;out_=0.f;since_=0;}
        }else since_=0;
        return out_;
    }
    void rest() noexcept {out_=0.f;since_=0;}
    [[nodiscard]] uint32_t cuts() const noexcept {return cuts_;}
private:
    float out_{};
    uint64_t since_{},cut_until_{};
    uint32_t cuts_{};
};
}

#pragma once
#include "tuning_trial.hpp"
#include <cstring>

namespace motorsport {
enum class ValidationPhase { idle, top_speed, reduced_grip, passed, cancelled, failed, conflict };
inline const char* validation_phase_name(ValidationPhase p) noexcept {
    switch(p){
    case ValidationPhase::idle:return "idle";
    case ValidationPhase::top_speed:return "top-speed";
    case ValidationPhase::reduced_grip:return "reduced-grip";
    case ValidationPhase::passed:return "passed";
    case ValidationPhase::cancelled:return "cancelled";
    case ValidationPhase::failed:return "failed";
    case ValidationPhase::conflict:return "conflict";
    }
    return "invalid";
}
// One request, one car, two independent 3-second trials, original values
// restored between them. The caller must enforce a parked driver's identity
// and opt-ins on every tick; no game input or memory write is automated.
class ParkedValidation {
public:
    using Time=TuningTrial::Time;
    static constexpr auto duration=std::chrono::seconds(3);
    [[nodiscard]] bool start(Time now,ModifierBackend& speed,ModifierBackend& grip,
                             const ModifierObservation& s,const ModifierObservation& g) noexcept {
        if(phase_!=ValidationPhase::idle)return false;
        speed_base_=s;grip_base_=g;last_=now;
        const auto actual_grip=grip.observe(g.identity.handle);
        const auto requested=s.value()-5.f;
        if(!s.identity.handle.valid()||s.identity.handle!=g.identity.handle||
           s.identity.field==g.identity.field||g.bits!=std::bit_cast<uint32_t>(0.f)||
           !actual_grip||actual_grip->identity!=g.identity||actual_grip->bits!=g.bits||
           requested< -99.f||requested>100.f){
            phase_=ValidationPhase::failed;reason_="preflight-refused";return false;
        }
        phase_=ValidationPhase::top_speed;
        reason_="top-speed-test";
        const bool ok=top_.start(now,speed,s,requested,duration);
        if(!ok&&!top_.pending())finish(top_,false);
        return ok;
    }
    void tick(Time now,ModifierBackend& speed,ModifierBackend& grip,bool cancel) noexcept {
        using namespace std::chrono_literals;
        if(!pending())return;
        if(cancel||now<last_||now-last_>2s)abort_=true;
        last_=now;
        if(phase_==ValidationPhase::top_speed){
            top_.tick(now,speed,abort_);
            if(top_.pending())return;
            if(abort_||!completed(top_)){finish(top_,false);return;}
            // An unchanged original grip observation is required *again*
            // after verified restoration of top speed.
            phase_=ValidationPhase::reduced_grip;reason_="reduced-grip-test";
            if(!grip_.start(now,grip,grip_base_,1.f,duration)&&!grip_.pending())finish(grip_,false);
        }else if(phase_==ValidationPhase::reduced_grip){
            grip_.tick(now,grip,abort_);
            if(!grip_.pending()){
                if(!abort_&&completed(grip_)){
                    const auto final_speed=speed.observe(speed_base_.identity.handle);
                    if(!final_speed||final_speed->identity!=speed_base_.identity||final_speed->bits!=speed_base_.bits){
                        phase_=ValidationPhase::conflict;reason_="final-speed-baseline-not-confirmed";return;
                    }
                    finish(grip_,true);
                }else finish(grip_,false);
            }
        }
    }
    [[nodiscard]] bool pending() const noexcept {
        return phase_==ValidationPhase::top_speed||phase_==ValidationPhase::reduced_grip;
    }
    [[nodiscard]] bool locked() const noexcept {return pending()||phase_==ValidationPhase::conflict;}
    [[nodiscard]] ValidationPhase phase() const noexcept{return phase_;}
    [[nodiscard]] const char* reason()const noexcept{return reason_;}
    [[nodiscard]] const TuningTrial& top()const noexcept{return top_;}
    [[nodiscard]] const TuningTrial& grip()const noexcept{return grip_;}
    [[nodiscard]] const ModifierObservation& speed_baseline()const noexcept{return speed_base_;}
    [[nodiscard]] const ModifierObservation& grip_baseline()const noexcept{return grip_base_;}
private:
    static bool completed(const TuningTrial& t) noexcept {
        return t.state()==TrialState::restored&&t.set_verified()&&t.restore_verified()&&std::strcmp(t.reason(),"deadline")==0;
    }
    void finish(const TuningTrial& t,bool pass) noexcept {
        if(t.state()==TrialState::conflict){phase_=ValidationPhase::conflict;reason_=t.reason();}
        else if(abort_){phase_=ValidationPhase::cancelled;reason_="cancelled-no-further-test";}
        else if(pass){phase_=ValidationPhase::passed;reason_="both-exact-restores-verified";}
        else {phase_=ValidationPhase::failed;reason_=t.reason();}
    }
    ValidationPhase phase_{ValidationPhase::idle};
    TuningTrial top_,grip_;
    ModifierObservation speed_base_{},grip_base_{};
    Time last_{};
    const char* reason_{"idle"};
    bool abort_{};
};
}

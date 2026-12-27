#pragma once
// TrueForce's vibration, made from the car: the engine's firing, the road, a
// sliding tyre, a gear going in and one refused. -1 to 1.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace motorsport::wheel {
struct Buzz {
    float rpm{},redline{},throttle{};
    float speed{},slip{};     // m/s; 0 gripping to 1 sliding
    bool engine_on{},grounded{true};
    int cylinders{8};
    uint32_t shifts{},refusals{};  // counts: a change is a knock or a grind
};
class Haptics {
public:
    static constexpr float rate=4000.f;
    void render(const Buzz& b,float strength,float* out,size_t count) noexcept {
        if(b.shifts!=shifts_){if(started_)knock_=1.f;shifts_=b.shifts;}
        if(b.refusals!=refusals_){if(started_)grind_=1.f;refusals_=b.refusals;}
        started_=true;
        const float gain=std::clamp(strength,0.f,1.f);
        const float rpm=std::clamp(std::isfinite(b.rpm)?b.rpm:0.f,0.f,20000.f);
        // Four strokes: half the cylinders fire each turn.
        const float firing=std::clamp(rpm/60.f*float(std::clamp(b.cylinders,1,16))*0.5f,0.f,450.f);
        const float throttle=std::clamp(b.throttle,0.f,1.f);
        const float engine=b.engine_on&&rpm>100.f?0.16f+0.22f*throttle:0.f;
        const bool limiter=b.redline>0.f&&rpm>=0.985f*b.redline;
        const float road=b.grounded?0.10f*std::clamp(b.speed/30.f,0.f,1.f):0.f;
        const float slide=b.grounded&&std::isfinite(b.slip)?0.45f*std::clamp((b.slip-0.2f)/0.8f,0.f,1.f):0.f;
        for(size_t i=0;i<count;++i){
            turn(engine_phase_,firing);turn(half_phase_,firing*0.5f);turn(limit_phase_,14.f);
            turn(slide_phase_,68.f);turn(knock_phase_,42.f);turn(grind_phase_,190.f);
            float v=engine*(sine(engine_phase_)+0.45f*sine(half_phase_))/1.45f;
            if(limiter&&limit_phase_>0.5f)v*=0.15f;
            rough_+=0.08f*(noise()-rough_);
            v+=road*std::clamp(rough_*4.f,-1.f,1.f);
            v+=slide*(sine(slide_phase_)>0.f?1.f:-1.f)*(0.7f+0.3f*noise());
            v+=0.7f*knock_*sine(knock_phase_);
            v+=0.6f*grind_*(sine(grind_phase_)>0.f?0.6f:-0.6f)*(0.5f+noise());
            knock_*=0.985f;  // gone in about 60 ms
            grind_*=0.994f;
            out[i]=std::clamp(v,-1.f,1.f)*gain;
        }
    }
private:
    static void turn(float& phase,float hz) noexcept {phase+=hz/rate;phase-=std::floor(phase);}
    static float sine(float phase) noexcept {return std::sin(phase*6.2831853f);}
    float noise() noexcept {
        seed_^=seed_<<13;seed_^=seed_>>17;seed_^=seed_<<5;
        return float(seed_&0xffff)/32767.5f-1.f;
    }
    float engine_phase_{},half_phase_{},limit_phase_{},slide_phase_{},knock_phase_{},grind_phase_{};
    float rough_{},knock_{},grind_{};
    uint32_t seed_{0x9e3779b9u},shifts_{},refusals_{};
    bool started_{};
};
}

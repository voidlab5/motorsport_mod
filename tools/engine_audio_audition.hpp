#pragma once
#include "audio/engine_voice.hpp"
#include "audio/wasapi_output.hpp"
#include <algorithm>
#include <cmath>

namespace motorsport::audio::bench {
// Only the standalone audition supplies a simulated throttle sweep. The
// renderer itself takes measured RPM and has no engine or gear physics.
class Audition final : public Source {
public:
    enum : unsigned { focus=1, gas=2, cut=4, mute=8, stopped=16, hold=32,
                      in_gear=64, straight=128, cabin=256 };
    std::atomic<unsigned> buttons{}, selection{turbo_i6}, rpm{}, level{45}, room{1};
    std::atomic<int> extension_dm{};
    static constexpr int count = engine_count;
    // Switches survive losing focus; held keys don't.
    void blur() noexcept { buttons &= mute | stopped | in_gear | straight | cabin; }

    bool start(int rate) noexcept override {
        hz = static_cast<float>(rate);
        gain = 0;
        return load(std::min(selection.load(),count-1u),(buttons & straight) != 0);
    }

    static Profile profile(unsigned choice, bool straight_pipe) noexcept {
        Profile p = engines[choice];
        if (straight_pipe) {
            p.silencer = std::min(p.silencer,.05f);
            p.afterfire = std::min(1.f,p.afterfire*1.5f);
        }
        return p;
    }
    // Where R holds the engine: a cruising speed, in round figures.
    static float held_rpm(const Profile& p) noexcept { return 50.f*std::round(p.redline*.009f); }

    void fill(std::span<float> out) noexcept override {
        if (out.size() > 1024 || out.size()%2) {
            std::fill(out.begin(),out.end(),0.f);
            return;
        }
        const unsigned keys = buttons.load();
        const unsigned requested = std::min(selection.load(),count-1u);
        const bool pipe = (keys & straight) != 0;
        const bool enabled = (keys & focus) && !(keys & mute);
        const bool running = !(keys & stopped);
        const bool steady = enabled && running && (keys & hold);
        const bool throttle = enabled && (keys & gas) && !steady;
        const float pipe_delta = .1f*static_cast<float>(extension_dm.load());
        const float echo = static_cast<float>(std::min(room.load(),2u));
        const bool cutting = (keys & cut) != 0;
        if (gain == 0 && (active != requested || open != pipe)) load(requested,pipe);
        Control control[512];
        const size_t frames = out.size()/2;
        for (size_t i=0; i<frames; ++i) {
            idle += 1.f/hz;
            if (idle >= 10.f) idle -= 10.f;
            const float rest = p.idle*(1.f + .008f*std::sin(6.283185f*idle*.3f));
            const float demand = steady ? .55f : running && throttle ? 1.f : 0.f;
            throttle_plate += (demand-throttle_plate)*(throttle ? 38.f : 64.f)/hz;
            const float relative = speed/p.redline;
            const float pressure = demand * std::clamp((relative-.15f)*2.4f,0.f,1.f);
            boost += (pressure-boost)*(throttle ? 4.8f : 2.9f)/hz;
            if (!running || !throttle) limiter = 0;
            else if (speed >= p.redline && limiter <= 0)
                limiter = .058f + .012f*std::sin(idle*23.f);
            const bool limiting = limiter > 0 && !cutting;
            const bool cut_now = cutting || limiting;
            limiter = std::max(0.f,limiter-1.f/hz);
            // A free-revving flywheel, or one that has a car to pull. The ASI
            // will supply actual RPM.
            const float inertia = p.inertia*(keys & in_gear ? 9.f : 1.35f);
            const float shape = 1.f - 1.24f*(relative-.53f)*(relative-.53f);
            const float gas_torque = cut_now ? 0.f : .75f*throttle_plate*p.torque*shape;
            const float drag = p.torque*(.10f + .13f*relative*(cutting ? 2.f : 1.f));
            const float governor = std::clamp((rest-speed)*.004f+.12f,0.f,.45f)*p.torque;
            const float net = running ? gas_torque+governor-drag*(limiting ? 1.5f : 1.f)
                                      : -.35f*p.torque;
            const float target = held_rpm(p), step = 2.2f*p.redline/hz;
            if (steady && !cutting) speed += std::clamp(target-speed,-step,step);
            else speed = std::max(0.f,speed + 9.549297f*net/(inertia*hz));
            control[i] = {speed,demand,running,cut_now,boost,.96f*boost,true,limiting,
                          pipe_delta,keys & cabin ? 1.f : 0.f,echo};
        }
        rpm = static_cast<unsigned>(speed+.5f);
        voice.render({control,frames},out);
        const float target = enabled && active == requested && open == pipe ?
                             .01f*static_cast<float>(std::min(level.load(),100u)) : 0.f;
        const float slew = 1.f/(.025f*hz);
        for (size_t i=0; i<frames; ++i) {
            gain += std::clamp(target-gain,-slew,slew);
            out[2*i] *= gain;
            out[2*i+1] *= gain;
        }
    }
private:
    bool load(unsigned choice, bool pipe) noexcept {
        active = choice;
        open = pipe;
        p = profile(choice,pipe);
        speed = p.idle;
        idle = boost = throttle_plate = limiter = 0;
        return voice.prepare(p,static_cast<int>(hz),42);
    }
    EngineVoice voice;
    Profile p = engines[turbo_i6];
    unsigned active{};
    bool open{};
    float hz{}, speed{}, gain{}, boost{}, idle{}, throttle_plate{}, limiter{};
};
} // namespace motorsport::audio::bench

#include "game_voice.hpp"
#include <algorithm>
#include <cmath>

namespace motorsport::audio {
GameVoice::GameVoice(Feed& feed, Clock clock)
    : feed_(feed), clock_(clock), voice_(std::make_unique<EngineVoice>()) {}

bool GameVoice::start(int sample_rate) noexcept {
    rate_ = static_cast<float>(sample_rate);
    car_ = 0;
    count_ = flame_count_ = 0;
    gain_ = level_ = 0;
    ready_ = false;
    stats_.car = 0;
    time_ = clock_()-delay_;
    return sample_rate == 44100 || sample_rate == 48000;
}

// Everything the game has sent since the last block, oldest first.
void GameVoice::collect(double now) noexcept {
    (void)feed_.target.get(target_);
    EngineTick t;
    while (feed_.ticks.pop(t)) {
        ++stats_.ticks;
        if (!std::isfinite(t.rpm) || !std::isfinite(t.throttle) || t.rpm < 0 || t.rpm > max_rpm) {
            ++stats_.invalid;
            continue;
        }
        bool together = false;
        if (count_) {
            const auto& last = past_[(first_+count_-1)%past_.size()];
            const double s = t.at-last.at;
            if (last.car != t.car) count_ = 0;            // never blend two cars
            else if (s <= 0) { ++stats_.late; continue; }
            else if (s < same_picture) together = true;
            else if (s > hold) { ++stats_.gaps; since_ = t.at-step_; }
            else {
                if (s*1000 > stats_.longest_step_ms) stats_.longest_step_ms = static_cast<float>(s*1000);
                since_ = last.at;
                // Up at once, down over some seconds.
                step_ = s > step_ ? s : step_+(s-step_)*.02;
            }
        }
        if (!count_) since_ = t.at-step_;
        if (count_ == past_.size()) { first_ = (first_+1)%past_.size(); --count_; }
        past_[(first_+count_++)%past_.size()] = t;
        // The steps of one picture come all at once, at its end: spread them
        // over the time they were for.
        batch_ = together ? std::min(batch_+1,count_) : 1;
        for (uint32_t i=1; i<batch_; ++i)
            past_[(first_+count_-1-batch_+i)%past_.size()].at = since_+(t.at-since_)*i/batch_;
    }
    Flame f;
    while (feed_.flames.pop(f)) {
        ++stats_.flames;
        if (now-f.at > .25 || flame_count_ == flames_.size()) { ++stats_.stale_flames; continue; }
        flames_[flame_count_++] = f;
    }
    if (count_) stats_.behind_ms = static_cast<float>((now-past_[(first_+count_-1)%past_.size()].at)*1000);
}

// Only at silence: the new engine starts from rest.
bool GameVoice::load() noexcept {
    car_ = target_.car;
    ready_ = false;
    stats_.engine = target_.engine;
    stats_.car = 0;
    if (target_.engine >= engine_count) return false;
    Profile p = with_pipes(engines[target_.engine],target_.pipes);
    // The car's own rev range, and the game's flames instead of our own pops.
    p.afterfire = 0;
    if (target_.kit != Kit::none) p.induction = target_.kit == Kit::charger ? Induction::charger : Induction::turbo;
    own_turbo_ = target_.kit == Kit::none && p.induction == Induction::turbo;
    Profile own = p;
    own.idle = target_.idle;
    own.redline = target_.redline;
    ready_ = (valid(own,static_cast<int>(rate_)) && voice_->prepare(own,static_cast<int>(rate_),42)) ||
             voice_->prepare(p,static_cast<int>(rate_),42);
    if (ready_) { ++stats_.cars; stats_.car = car_; }
    stats_.pipes = p.ends.known ? target_.pipes.count : 0;
    return ready_;
}

void GameVoice::fill(std::span<float> out) noexcept {
    std::fill(out.begin(),out.end(),0.f);
    if (out.size() > 1024 || out.size()%2 || rate_ == 0) return;
    const double began = clock_(), dt = 1./rate_;
    collect(began);
    ++stats_.blocks;
    // Follow the game's clock gently; after a jump, start over behind it.
    delay_ += (std::clamp(step_*1.2+.004,least,most)-delay_)*.02;
    stats_.delay_ms = static_cast<float>(delay_*1000);
    const double wanted = began-delay_, off = wanted-time_;
    if (std::abs(off) > .15) { time_ = wanted; ++stats_.clock_jumps; }
    const double pace = std::abs(off) > .15 ? 1. : 1.+std::clamp(off*.5,-.004,.004);

    const size_t frames = out.size()/2;
    Control control[512];
    float fade[512];
    const auto at = [&](uint32_t i) -> const EngineTick& { return past_[(first_+i)%past_.size()]; };
    for (size_t i=0; i<frames; ++i) {
        time_ += dt*pace;
        while (count_ > 1 && at(1).at <= time_) { first_ = (first_+1)%past_.size(); --count_; }
        // Between two steps, or holding the newest for a moment.
        bool live = count_ > 0 && at(0).car == target_.car && at(0).at <= time_ && time_-at(0).at < hold;
        Control& c = control[i];
        c = {};
        if (live) {
            const auto& a = at(0);
            float f = 0;
            const EngineTick* b = &a;
            if (count_ > 1 && at(1).at-a.at < hold) {
                b = &at(1);
                f = static_cast<float>((time_-a.at)/(b->at-a.at));
            }
            c.rpm = a.rpm+f*(b->rpm-a.rpm);
            c.demand = std::clamp(a.throttle+f*(b->throttle-a.throttle),0.f,1.f);
            c.spool = a.spool+f*(b->spool-a.spool);
            c.bar = a.bar+f*(b->bar-a.bar);
            if (own_turbo_) // the game's own, from idle at -1 to full at 1
                c.spool = c.bar = std::clamp(.5f*(1+a.boost+f*(b->boost-a.boost)),0.f,1.f);
            c.boost_known = true;
            c.running = a.running;
            c.cut = c.limiting = a.cut;
        }
        if (gain_ == 0 && live && car_ != target_.car) (void)load();
        live = live && ready_ && car_ == target_.car;
        gain_ = std::clamp(gain_+(live ? 1.f/.030f : -1.f/.015f)/rate_,0.f,1.f);
        fade[i] = gain_;
        // A flame is due when the sound reaches the moment it was shown.
        for (unsigned k=0; k<flame_count_;) {
            if (flames_[k].at > time_) { ++k; continue; }
            if (live && flames_[k].car == car_) {
                c.bang = bang_of(flames_[k]);
                ++stats_.bangs;
            }
            else ++stats_.stale_flames;
            flames_[k] = flames_[--flame_count_];
        }
        if (!live && gain_ > 0 && i) { // fading: keep the engine as it was
            const Control& before = control[i-1];
            c.rpm = before.rpm; c.running = before.running; c.demand = 0;
        }
    }
    stats_.rpm = control[frames-1].rpm;
    stats_.throttle = control[frames-1].demand;
    stats_.gain = gain_;
    if (!ready_) return;
    voice_->render({control,frames},out);
    float peak = 0;
    const float wanted_level = std::clamp(level.load(),0.f,1.f), turn = 1.f/(.06f*rate_);
    for (size_t i=0; i<frames; ++i) {
        level_ += std::clamp(wanted_level-level_,-turn,turn);
        for (int e=0; e<2; ++e) {
            peak = std::max(peak,std::abs(out[2*i+e]*fade[i]));
            out[2*i+e] *= fade[i]*level_;
        }
    }
    if (peak > stats_.peak) stats_.peak = peak;
    const float took = static_cast<float>((clock_()-began)*1000);
    if (took > stats_.worst_block_ms) stats_.worst_block_ms = took;
}
} // namespace motorsport::audio

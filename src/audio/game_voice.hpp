#pragma once
// Plays the player's engine from the feed. It runs a little behind the game so
// that there is a later step to steer towards, and fades out by itself when the
// steps stop: a pause, a loading screen or an unloaded plugin needs no message.
#include "engine_voice.hpp"
#include "feed.hpp"
#include "wasapi_output.hpp"
#include <memory>

namespace motorsport::audio {
struct GameVoiceStats {
    std::atomic<uint64_t> ticks{}, late{}, gaps{}, cars{}, flames{}, bangs{}, stale_flames{}, blocks{}, invalid{}, clock_jumps{};
    std::atomic<float> rpm{}, throttle{}, gain{}, behind_ms{}, delay_ms{}, longest_step_ms{}, peak{}, worst_block_ms{};
    std::atomic<uint32_t> engine{no_engine};
    std::atomic<uint32_t> car{}; // whose engine it is set up to play, 0 none
    std::atomic<int> pipes{};    // exhaust ends it plays through, 0 its own
};

class GameVoice final : public Source {
public:
    using Clock = double(*)() noexcept; // seconds, the clock the ticks are stamped with
    GameVoice(Feed& feed, Clock clock);
    bool start(int sample_rate) noexcept override;
    void fill(std::span<float> stereo) noexcept override;
    // Any thread: 0 silent, 1 full. Turned over a few hundredths of a second.
    std::atomic<float> level{1};
    const GameVoiceStats& stats() const noexcept { return stats_; }
    const Counters& counters() const noexcept { return voice_->counters(); }
    // Sound runs a little more than one of the game's pictures behind it, so
    // that there is always a next step to steer towards: 33 ms at 30 a second,
    // 17 at 60. No step for `hold` starts the fade. Steps closer together than
    // `same_picture` were handed over at once.
    static constexpr double least = .022, most = .060, hold = .100, same_picture = .002;
    double delay() const noexcept { return delay_; }
private:
    void collect(double now) noexcept;
    bool load() noexcept;
    Feed& feed_;
    Clock clock_;
    std::unique_ptr<EngineVoice> voice_;
    GameVoiceStats stats_;
    std::array<EngineTick,128> past_{};
    uint32_t first_{}, count_{}; // past_[first_ .. first_+count_), oldest first
    std::array<Flame,16> flames_{};
    unsigned flame_count_{};
    Target target_{};
    uint32_t car_{};             // the car the voice is set up for, 0 none
    uint32_t batch_{};           // newest steps that belong to one picture
    double since_{};             // when that picture began
    double time_{}, step_{.033}, delay_{.045}; // step_: from picture to picture
    float rate_{}, gain_{}, level_{};
    bool ready_{}, own_turbo_{};
};
} // namespace motorsport::audio

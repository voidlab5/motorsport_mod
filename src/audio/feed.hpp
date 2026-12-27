#pragma once
// From the game's physics step to the sound thread without either waiting for
// the other. Nothing here knows the game: the hooks fill it, the tests too.
#include "pipes.hpp"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ostream>
#include <string>
#include <type_traits>

namespace motorsport::audio {
// One physics step of the player's engine. Times are seconds on one clock.
struct EngineTick {
    double at{};
    uint32_t car{};     // which target it belongs to, see Target::car
    float rpm{}, throttle{};
    float spool{}, bar{}; // of a reference kit, when one is fitted
    float boost{};        // the game's own turbo, -1 to 1 on every car
    bool running{};
    bool cut{};           // throttle open, but the limiter or a shift shut it off
};
// The game showed a flame at the player's exhaust.
struct Flame {
    double at{};
    uint32_t car{}, effect{};
    float intensity = -1; // 0 to about 1 where the game gives one
};
// How big a bang goes with a flame, 1 for a good one. The game grades lifts and
// upshifts; the limiter only spits.
constexpr float bang_of(const Flame& f) noexcept {
    constexpr uint32_t limiter = 0x4f40f76c, downshift = 0x5bbb19e3;
    if (f.effect == limiter) return .45f;
    if (f.effect == downshift) return .7f;
    if (!(f.intensity >= 0)) return .9f;
    return .5f + (f.intensity < 1.2f ? f.intensity : 1.2f);
}
// The volume a person sets, 0 to 100, in steps that sound even: ten of them are
// 4 dB. The game plays its cars quietly, so 50 is already a tenth of full.
inline float gain_of(int percent) noexcept {
    return percent <= 0 ? 0.f : percent >= 100 ? 1.f : std::pow(10.f,.02f*static_cast<float>(percent-100));
}
// A reference turbo kit or supercharger on the car.
enum class Kit : uint8_t { none, turbo, charger };
// Which car is being driven and what it sounds like. A new `car` number means
// another car, or the same one after a break.
struct Target {
    uint32_t car{};
    EngineId engine = no_engine;
    float idle{}, redline{}; // the car's own, rpm; 0 when not known
    Kit kit = Kit::none;
    Outlets pipes{};         // the ends the car shows
};

// One reader. Writers that meet drop theirs instead of waiting.
template<class T, unsigned Size> class Ring {
    static_assert((Size&(Size-1)) == 0);
public:
    bool push(const T& item) noexcept {
        if (writing_.exchange(true,std::memory_order_acquire)) { ++dropped_; return false; }
        const uint32_t head = head_.load(std::memory_order_relaxed);
        const bool room = head-tail_.load(std::memory_order_acquire) < Size;
        if (room) {
            items_[head&(Size-1)] = item;
            head_.store(head+1,std::memory_order_release);
        } else ++dropped_;
        writing_.store(false,std::memory_order_release);
        return room;
    }
    bool pop(T& item) noexcept {
        const uint32_t tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) return false;
        item = items_[tail&(Size-1)];
        tail_.store(tail+1,std::memory_order_release);
        return true;
    }
    uint64_t dropped() const noexcept { return dropped_.load(std::memory_order_relaxed); }
private:
    std::array<T,Size> items_{};
    std::atomic<uint32_t> head_{}, tail_{};
    std::atomic<bool> writing_{};
    std::atomic<uint64_t> dropped_{};
};

// The latest target. One writer; a reader that meets it keeps what it had.
class TargetBox {
public:
    TargetBox() { put({}); }
    void put(const Target& t) noexcept {
        const uint32_t v = version_.load(std::memory_order_relaxed);
        version_.store(v+1,std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        Words w{};
        std::memcpy(w.data(),&t,sizeof t);
        for (size_t i=0; i<w.size(); ++i) words_[i].store(w[i],std::memory_order_relaxed);
        version_.store(v+2,std::memory_order_release);
    }
    bool get(Target& t) const noexcept {
        const uint32_t v = version_.load(std::memory_order_acquire);
        if (v&1) return false;
        Words w;
        for (size_t i=0; i<w.size(); ++i) w[i] = words_[i].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (version_.load(std::memory_order_relaxed) != v) return false;
        std::memcpy(&t,w.data(),sizeof t);
        return true;
    }
private:
    static_assert(std::is_trivially_copyable_v<Target>);
    using Words = std::array<uint32_t,(sizeof(Target)+3)/4>;
    std::atomic<uint32_t> version_{};
    std::array<std::atomic<uint32_t>,std::tuple_size_v<Words>> words_{};
};

struct Feed {
    Ring<EngineTick,1024> ticks;
    Ring<Flame,64> flames;
    TargetBox target;
};

// A recorded feed: C a car (engine, model, idle, redline, kit), P one of its
// exhaust ends (which, right, forward, up, then the engine's forward and up),
// S a physics step, F a flame. The bench plays it back exactly as the game sent it.
inline constexpr const char* feed_header =
    "kind,seconds,car,rpm_or_engine,throttle_or_model,spool_or_idle,bar_or_redline,boost_or_kit,running,cut\n";
// To the microsecond: some steps come in quick pairs.
inline std::string stamp(double seconds) {
    const auto us = static_cast<long long>(seconds*1e6+.5);
    const std::string part = std::to_string(us%1000000);
    return std::to_string(us/1000000) + '.' + std::string(6-part.size(),'0') + part;
}
inline void write_row(std::ostream& out, const EngineTick& t) {
    out << "S," << stamp(t.at) << ',' << t.car << ',' << t.rpm << ',' << t.throttle << ',' << t.spool << ','
        << t.bar << ',' << t.boost << ',' << int(t.running) << ',' << int(t.cut) << '\n';
}
inline void write_rows(std::ostream& out, double at, uint32_t car, const Outlets& o) {
    for (int i=0; i<o.count; ++i) {
        out << "P," << stamp(at) << ',' << car << ',' << i << ',' << o.at[i].right << ',' << o.at[i].forward << ',' << o.at[i].up << ',';
        if (o.engine_known) out << o.engine.forward << ',' << o.engine.up;
        else out << ',';
        out << ",\n";
    }
}
inline void write_row(std::ostream& out, const Flame& f) {
    out << "F," << stamp(f.at) << ',' << f.car << ',' << f.effect << ',' << f.intensity << ",,,,,\n";
}
} // namespace motorsport::audio

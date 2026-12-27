#pragma once
#include "profiles.hpp"
#include <span>

namespace motorsport::audio {
struct Control {
    float rpm{}, demand{}; // actual crank speed and normalized pedal
    bool running{}, cut{};
    float spool{}, bar{};
    bool boost_known{};
    bool limiting{}; // limiter may interrupt combustion with throttle still open
    float tail_offset_m{}; // audition adjustment to both banks
    float cabin{}; // 0 outside the car, 1 sitting in it
    float room{1}; // echo: 0 open field, 1 street, 2 tunnel
    float bang{}; // above 0 on one frame: a backfire of about that size, from every pipe
};
struct Stems {
    float left_bank{}, right_bank{}, intake{}, block{}, induction{};
};
struct Counters {
    uint64_t firings{}, releases{}, invalid{}, bangs{}, misfires{};
    std::array<uint64_t, 2> banks{};
};

// Single-owner object, about 180 KB: keep it off small stacks. Prepare outside
// the audio callback. A span of N controls produces N interleaved stereo
// frames, independent of block size.
class EngineVoice {
public:
    bool prepare(const Profile&, int sample_rate, uint32_t seed) noexcept;
    void reset() noexcept;
    bool render(std::span<const Control>, std::span<float> stereo,
                std::span<Stems> stems = {}) noexcept;
    const Counters& counters() const noexcept { return counts_; }
    // The engine is off and its last echo gone: rendering costs next to nothing.
    bool asleep() const noexcept { return s_.silence > rate_/4; }
    // Crank position in degrees of the 720 degree cycle.
    float crank() const noexcept { return degrees_; }
private:
    // How long ago a wave now arriving set out, in samples.
    struct Delay {
        unsigned whole{};
        float part{}, samples{};
        Delay() = default;
        explicit Delay(float n) noexcept
            : whole(static_cast<unsigned>(n)), part(n-static_cast<float>(whole)), samples(n) {}
    };
    // Each end reads the wave emitted from the opposite end one transit
    // time ago. Scatter all junctions before sending at the shared `now`.
    template<unsigned Size> struct Tube {
        float wave[Size][2]{}; // towards the exit, towards the source
        float to_exit{}, to_source{};
        void read(unsigned now, const Delay&, float damping, float loss) noexcept;
        void read_steep(unsigned now, const Delay&, float damping, float loss) noexcept;
        void send(unsigned now, float downstream, float upstream) noexcept;
    };
    struct Cylinder {
        Tube<256> primary; // exhaust port to collector
        Tube<128> runner;  // inlet valve to plenum
        Delay delay;
        float charge{}, burn{}, opens{}, port{}, pulse{};
        float spent{1}; // how completely the last charge burned
    };
    struct Bank {
        Tube<512> collector, chamber, tail;
        Delay to_collector, to_chamber;
        float turbine{}, radiation{}, throat{}, outlet{}, chest{}, floor[2]{}, return_wave{};
    };
    // One blast wave: a sharp front, an exponential fall that swings into equal
    // suction, and the turbulence it drags along.
    struct Blast {
        float level{}, age{}, step{}, fall{}, decay{}, hiss{}, hiss_decay{};
        int wait{}, bank{};
    };
    struct Resonator { float y1{}, y2{}; };
    struct State {
        Cylinder cylinders[max_cylinders];
        Bank banks[2];
        Tube<256> intake;
        Blast blasts[24];
        double phase{};
        uint32_t rng{};
        int next{}, sustained{}, refractory{}, blasting{}, silence{};
        unsigned now{}; // samples since reset
        bool armed{};
        float pedal{}, combustion{}, spin{}, wind{}, heat{}, extension{};
        float speed{}, opening{}, stretch{1}, drift{}, wander[2]{};
        float mean_force{}, sway{}, stray{};
        float fuel{}, excite{}, thump{}, thump_v{};
        float plenum{}, bell{}, intake_lp{}, case_fast{}, case_slow{}, slap{}, thud{};
        Resonator knock[2];
        float knocking{};
        double whistle{};
        float pressure{}, release{}, vent{}, flow{}, head{}, surge{}, gust{};
        float echo{}, room[2048]{};
        float fork[16]{}; // what one bank sent to ends on both sides
        float hall[4096][4]{}, hall_lp[4]{};
        // Left and right side by side, the other two lanes unused.
        float cabin{};
        float modes[5][2][4]{}, glass[4]{}, dc[4]{}, bass[4]{}, mid[4]{}, rider[4]{};
    } s_;
    Counters counts_{};
    Profile p_{};
    int rate_{}, bank_size_[2]{};
    uint32_t seed_{};
    float degrees_{}, second_{}; // second_: one sample, in seconds
    double due_[max_cylinders]{}; // firing points in rpm summed over samples
    float share_[2]{}, ratio_[2]{};
    // From the ends the car really has: which side each bank is heard on, how
    // easily its ends choke, and the pitch above which they let sound go.
    float side_[2]{}, choke_[2]{1,1}, mouth_[2]{};
    float header_[max_cylinders]{}, collector_[2]{}, tail_[2]{}, chamber_{};
    Delay inlet_, runner_;
    float expansion_{}, can_loss_{}, sway_gain_{}, filling_{};
    struct Poles {
        float demand, wall, air, turbine, can, radiation, fast, slow, body, heat,
              spin, release, dc, hall, glass, wander, sway, floor;
    } k_{};
    struct Mode { float a1, a2, gain; } modes_[5]{}, knock_[2]{};
    // Per crank degree after this cylinder's firing: piston pumping through the
    // open exhaust valve, valve lift, suction through the inlet, and leverage of
    // the burning charge on the crank.
    struct Stroke { float pump, lift, suction, lever; } strokes_[721]{};
    float starts_[max_cylinders]{};
    int sides_[max_cylinders]{};
    int taps_[4]{}, halls_[4]{};
    float noise() noexcept;
    float chance() noexcept { return .5f + .5f*noise(); }
    void slow_controls(const Control&) noexcept;
    float combust(Cylinder&, float dilution) noexcept;
    void fire(int index, const Control&, float drop) noexcept;
    void explode(int bank, float size, float late = 0) noexcept;
    float induction(const Control&, float pedal) noexcept;
    Stems sample(const Control&) noexcept;
    void output(float left, float right, float* out) noexcept;
};
} // namespace motorsport::audio

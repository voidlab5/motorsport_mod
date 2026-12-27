#pragma once
// The player's engine, fed to the synth (src/audio) while the game runs, with
// every physics step and exhaust flame of the player's car recorded. Marker
// enable-engine-audio plays it and keeps the title's own engine sound of that
// one car quiet meanwhile; F12, or the key in engine-sound-key.txt, changes
// between the two. Marker enable-engine-audio-probe alone runs it unheard, with
// no sound device and nothing of the game changed beyond calls that pass
// straight through.
#include "audio/feed.hpp"
#include "engine_parts.hpp"
#include "stock_engine.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <memory>
#include <string>

namespace motorsport {
// For EngineHook on the physics thread, around the title's torque step. The step
// shuts the throttle in its state when the limiter or a shift cuts the engine.
[[nodiscard]] bool hearing_engine(uintptr_t engine) noexcept;
void hear_engine_step(uintptr_t engine,float rpm,float throttle,bool cut,float spool,float bar) noexcept;

class EngineAudio {
public:
    EngineAudio(std::filesystem::path dir,std::string token);
    ~EngineAudio();
    // Each demand tick while opted in. `model` is the car's own, not a garage
    // key; `forced` the reference kit in use on it; `aloud` to be heard.
    void tick(const std::optional<VehicleReading>&,uint64_t model,TopSpeedBackend*,const Forced& forced,bool aloud) noexcept;
    // Not opted in, or the plugin is going away: the title's engine back, hooks
    // out, thread joined.
    void idle() noexcept;
    // The key that switches between our engine and the title's.
    [[nodiscard]] int key() const noexcept {return key_;}
private:
    struct Player;
    static constexpr int default_percent=50;
    void listen_for_key() noexcept;
    void read_volume(uint64_t now) noexcept;
    bool pipes_changed(uintptr_t image,uint32_t entity,bool new_car,uint64_t now);
    void write_trace() noexcept;
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    std::unique_ptr<Player> player_;
    uint64_t model_{},rows_{},next_report_{};
    uintptr_t engine_{};
    uint32_t entity_{},car_{};
    int kit_{},key_{0x7B};
    audio::Outlets pipes_{},next_{};
    StockEngine stock_;
    uint64_t next_pipes_{},next_volume_{},volume_stamp_{},blocks_{},blocks_at_{},steps_{},updates_{};
    float volume_=audio::gain_of(default_percent);
    bool running_{},header_{},ours_{true},key_down_{},in_charge_{};
};
}

#pragma once
// The wheel itself: read with DirectInput on a thread of its own, forces played
// through DirectInput or, on a wheel with TrueForce, through its stream.
#include "wheel.hpp"
#include "wheel_force.hpp"
#include "wheel_haptics.hpp"
#include "wheel_physics.hpp"
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace motorsport::wheel {
// From the script thread, every tick. Anything older than ForceGuard::stale_ms
// counts for nothing.
struct Command {
    bool active{};    // false: no force and no vibration
    CarMotion motion{};
    RoadForce road{};
    Buzz buzz{};
    bool engine_on{true};
    bool stalled{false};
    bool is_bike{false};
    float speed_mps{};
};
struct State {
    bool connected{},aux_connected{},forces{},streaming{};
    Profile profile{};
    Raw raw{};
    Reading reading{};
    float torque{};
    uint32_t cuts{};   // times a runaway wheel was stopped
    int bad_lines{};   // lines of wheel.txt not understood
    size_t lut_points{};
    size_t keys_held{};
    bool leds_ok{};
    uint8_t leds_mask{};
    const char* note{"starting"};
    FfbBreakdown ffb_diag{};
    bool physics_fresh{};
    Surface surface{Surface::unknown};
};
class Device {
public:
    explicit Device(std::filesystem::path dir,const WheelPhysics* physics=nullptr);
    ~Device();  // lets go of the wheel: no force is left on it
    Device(const Device&)=delete;
    Device& operator=(const Device&)=delete;
    // Force feedback and TrueForce are each off until asked for.
    void want(bool forces,bool trueforce) noexcept;
    // Regular-game keyboard bridge runs on the 500 Hz wheel thread so it keeps
    // working even when GTA VI pauses its script ticks (ESC Pause Menu!).
    void bridge_keys(bool allow,bool driving_live) noexcept;
    [[nodiscard]] bool key_down(int vk) const noexcept;
    void command(const Command&) noexcept;
    [[nodiscard]] State state() const noexcept;
private:
    void run() noexcept;
    void stream() noexcept;
    struct Input;
    std::filesystem::path dir_;
    const WheelPhysics* physics_{};
    mutable std::mutex mutex_;
    State state_{};
    Command command_{};
    uint64_t command_at_{};
    std::atomic<bool> stop_{},want_forces_{},want_stream_{},streaming_{};
    std::atomic<bool> allow_keys_{true},driving_keys_{false};
    std::array<std::atomic<uint64_t>,4> held_keys_bits_{};
    // For the stream, from the input thread: the force, when, and whose wheel.
    std::atomic<float> torque_{};
    std::atomic<uint64_t> torque_at_{};
    std::atomic<uint32_t> stream_wheel_{};  // vid<<16|pid, 0 when none
    std::atomic<int> haptic_percent_{};
    void* wake_{};  // signalled to end both threads
    std::thread input_,haptic_;
};
}

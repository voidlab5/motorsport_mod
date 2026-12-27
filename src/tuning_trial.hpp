#pragma once
#include <vise.hpp>
#include <bit>
#include <chrono>
#include <cstdint>
#include <optional>

namespace motorsport {
// Transient evidence only. Never persist addresses as a vehicle identity or
// reuse a component pointer across an observation/lifetime transition.
struct ModifierIdentity {
    vise::NativeHandle handle{};
    uintptr_t entity{}, table{}, descriptor{}, array{}, component{}, field{};
    uint32_t entity_id{}, multiplier{}, stride{};
    uint16_t index{};
    bool operator==(const ModifierIdentity&) const noexcept = default;
};
struct ModifierObservation {
    ModifierIdentity identity{};
    uint32_t bits{};
    [[nodiscard]] float value() const noexcept { return std::bit_cast<float>(bits); }
};
struct ModifierWriteResult {
    bool attempted{}, native_ok{};
    std::optional<ModifierObservation> readback;
};
class ModifierBackend {
public:
    virtual ~ModifierBackend() = default;
    [[nodiscard]] virtual std::optional<ModifierObservation> observe(vise::NativeHandle) noexcept = 0;
    // Must re-resolve and check both identity and expected current bits before
    // invoking the native; then independently re-resolve for the readback.
    [[nodiscard]] virtual ModifierWriteResult write(const ModifierIdentity&,uint32_t expected_bits,float) noexcept = 0;
};
enum class TrialState { idle, active, restore_pending, restored, refused, conflict };
[[nodiscard]] const char* trial_state_name(TrialState) noexcept;
class TuningTrial {
public:
    using Clock=std::chrono::steady_clock;
    using Time=Clock::time_point;
    [[nodiscard]] bool start(Time now,ModifierBackend&,const ModifierObservation& expected,
                             float requested,std::chrono::milliseconds duration) noexcept;
    static constexpr auto session_watchdog=std::chrono::minutes(10);
    [[nodiscard]] bool start_session(Time,ModifierBackend&,const ModifierObservation&,float) noexcept;
    // Only an explicit menu action may rearm a safely completed session.
    [[nodiscard]] bool rearm_session() noexcept;
    void tick(Time now,ModifierBackend&,bool cancel) noexcept;
    void invalidate_live() noexcept { live_.reset(); }
    [[nodiscard]] std::optional<float> live_value() const noexcept {
        return live_?std::optional<float>(std::bit_cast<float>(*live_)):std::nullopt;
    }
    [[nodiscard]] unsigned remaining_seconds(Time now) const noexcept;
    [[nodiscard]] TrialState state() const noexcept { return state_; }
    [[nodiscard]] bool pending() const noexcept { return state_==TrialState::active || state_==TrialState::restore_pending; }
    [[nodiscard]] bool set_verified() const noexcept { return set_verified_; }
    [[nodiscard]] bool restore_verified() const noexcept { return restore_verified_; }
    [[nodiscard]] bool set_attempted() const noexcept { return set_attempted_; }
    [[nodiscard]] bool restore_attempted() const noexcept { return restore_attempted_; }
    [[nodiscard]] float requested() const noexcept { return std::bit_cast<float>(requested_bits_); }
    [[nodiscard]] const ModifierObservation& baseline() const noexcept { return baseline_; }
    [[nodiscard]] const char* reason() const noexcept { return reason_; }
private:
    [[nodiscard]] bool start_impl(Time,ModifierBackend&,const ModifierObservation&,float,
                                  std::chrono::milliseconds,bool session) noexcept;
    [[nodiscard]] bool same(const std::optional<ModifierObservation>& observation) const noexcept;
    TrialState state_{TrialState::idle};
    ModifierObservation baseline_{};
    uint32_t requested_bits_{};
    std::optional<uint32_t> live_;
    Time deadline_{},last_time_{};
    const char* reason_{"idle"};
    bool set_attempted_{},set_verified_{},restore_attempted_{},restore_verified_{},session_{};
};
}

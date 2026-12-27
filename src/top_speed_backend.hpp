#pragma once
#include "tuning_trial.hpp"
#include "tyres.hpp"
#include "brakes.hpp"
#include "centre.hpp"
#include <array>
#include <string>

namespace motorsport {
namespace detail {
// The Larp manual mapper rewrites OptionalHeader.ImageBase to the actual
// mapped address. Accept only the observed relocated address or preferred base.
[[nodiscard]] constexpr bool image_base_matches(uint64_t header,uintptr_t mapped) noexcept {
    return mapped!=0&&(header==mapped||header==0x140000000ULL);
}
// ABI packing helper, exercised with a mock host. The game backend calls it
// only after matching the freshly observed component and exact current bits.
struct NativeModifierResult { bool attempted{}, ok{}; };
[[nodiscard]] NativeModifierResult invoke_top_speed_native(vise::Host,vise::NativeHandle,float) noexcept;
[[nodiscard]] NativeModifierResult invoke_reduced_grip_native(vise::Host,vise::NativeHandle,bool) noexcept;
[[nodiscard]] std::optional<float> invoke_wheel_traction_native(vise::Host,vise::NativeHandle) noexcept;
}
struct ControlObservation {
    ModifierObservation grip;
    std::array<uint8_t,32> power_block{};
    uint8_t power_active{};
    uint32_t flags{};
    [[nodiscard]] float power_raw() const noexcept {
        const auto bits=uint32_t(power_block[0])|(uint32_t(power_block[1])<<8)|
            (uint32_t(power_block[2])<<16)|(uint32_t(power_block[3])<<24);
        return std::bit_cast<float>(bits);
    }
};
struct GearObservation {
    int32_t count{},maximum{},minimum{},state_a{},state_b{};
    bool operator==(const GearObservation&) const noexcept=default;
};
struct WheelObservation {
    int32_t count{};
    uint32_t tyre_preset_raw{};
    bool operator==(const WheelObservation&) const noexcept=default;
};
struct TransmissionObservation {
    std::array<float,16> ratios{};
    int32_t count{},reverse{},first{},drive_state{};
    float clutch_current{},clutch_target{},shift_timer{};
    uint8_t gearless{};
    bool operator==(const TransmissionObservation&) const noexcept=default;
};
struct EngineObservation {
    float current_rad_s{},idle_rad_s{},redline_rad_s{};
    [[nodiscard]] static double rpm(float rad_s) noexcept {
        return static_cast<double>(rad_s)*9.54929658551372;
    }
    bool operator==(const EngineObservation&) const noexcept=default;
};
struct ManualTarget {
    ModifierIdentity identity{};
    uintptr_t image{}, gearbox{}, entry{}, array{};
    // The same car's engine object, or 0 when it cannot be resolved.
    uintptr_t engine{};
    uint16_t index{};
    // The driven wheels' mean radius in metres, or 0 when it cannot be read.
    float wheel_radius{};
    // The car is the same car wherever its engine object happens to be.
    bool operator==(const ManualTarget& o) const noexcept {
        return identity==o.identity&&image==o.image&&gearbox==o.gearbox&&entry==o.entry&&array==o.array&&index==o.index;
    }
};
// Which axles the car's handling gives drive to (wheel ids 30 and 31 are the
// front pair).
struct DrivenAxles { bool front{},rear{}; };
// The component that holds a car's wheels, for passive probes.
struct WheelSet { uintptr_t image{},component{},first_wheel{}; };
// The components that hold a car's fitted parts, and its figures (0 when it
// cannot be resolved).
struct PartsComponent { uintptr_t image{},component{},figures{}; };
struct DrivetrainObservation {
    std::optional<GearObservation> gear;
    std::optional<WheelObservation> wheels;
    std::optional<bool> smooth_steering;
    std::optional<TransmissionObservation> transmission;
    std::optional<EngineObservation> engine;
};
// Experimental build-specific reader for the original modifier. Writes use
// the VISE native hash only, never raw memory writes or direct setter calls.
class TopSpeedBackend final : public ModifierBackend {
public:
    explicit TopSpeedBackend(vise::Host host) noexcept : host_(host) {}
    [[nodiscard]] bool initialize() noexcept;
    // Passive mapped-image discovery may run on a worker; native-map and
    // exact runtime identity checks remain on the game script callback.
    [[nodiscard]] static uintptr_t locate_image() noexcept;
    // For the log when locate_image finds nothing: what differs in each mapped
    // image carrying this build's time stamp.
    [[nodiscard]] static std::string image_report() noexcept;
    [[nodiscard]] bool initialize_prepared(uintptr_t) noexcept;
    [[nodiscard]] bool ready() const noexcept { return base_!=0; }
    [[nodiscard]] const char* initialization_reason() const noexcept { return initialization_reason_; }
    [[nodiscard]] std::optional<ModifierObservation> observe(vise::NativeHandle) noexcept override;
    [[nodiscard]] ModifierWriteResult write(const ModifierIdentity&,uint32_t expected_bits,float) noexcept override;
    [[nodiscard]] std::optional<ControlObservation> observe_control(vise::NativeHandle) noexcept;
    [[nodiscard]] std::optional<float> observe_wheel_traction(vise::NativeHandle) noexcept;
    [[nodiscard]] std::optional<ManualTarget> observe_manual_target(vise::NativeHandle) noexcept;
    [[nodiscard]] std::optional<WheelSet> observe_wheels(vise::NativeHandle) noexcept;
    // The car's tank component: how many tanks at +0xc4, and at +0xc8 an array of
    // them, 0x14 bytes each, the capacity and then the level in litres.
    [[nodiscard]] std::optional<uintptr_t> observe_fuel(vise::NativeHandle) noexcept;
    [[nodiscard]] std::optional<PartsComponent> observe_parts(vise::NativeHandle) noexcept;
    // The car object itself.
    [[nodiscard]] std::optional<uintptr_t> observe_entity(vise::NativeHandle) noexcept;
    // Copies from this process; false where the memory cannot be read.
    [[nodiscard]] static bool copy(uintptr_t,void*,size_t) noexcept;
    [[nodiscard]] std::optional<DrivenAxles> observe_driven(vise::NativeHandle) noexcept;
    // Each wheel's drive object and the end it is at, for the torque split.
    [[nodiscard]] std::optional<CentreWheels> observe_centre(vise::NativeHandle) noexcept;
    // The car's tyres and the title's own grip for them, read only.
    [[nodiscard]] std::optional<TyreSet> observe_tyres(vise::NativeHandle) noexcept;
    // The car's wheels as the title's brakes see them, read only.
    [[nodiscard]] std::optional<BrakeSet> observe_brakes(vise::NativeHandle) noexcept;
    [[nodiscard]] DrivetrainObservation observe_drivetrain(const ControlObservation&) noexcept;
private:
    [[nodiscard]] bool matches() const noexcept;
    [[nodiscard]] bool exists(vise::NativeHandle) const noexcept;
    // The car's entity and component pools, for the identity readers.
    [[nodiscard]] bool pool_identity(vise::NativeHandle,ModifierIdentity&) const noexcept;
    vise::Host host_{};
    uintptr_t base_{};
    const char* initialization_reason_{"backend-not-initialized"};
};
// Logical bit 5 only. The native preserves other control flags. No direct
// game memory writes; every set/restore revalidates the original identity.
class ReducedGripBackend final : public ModifierBackend {
public:
    ReducedGripBackend(vise::Host host,TopSpeedBackend& owner) noexcept:host_(host),owner_(owner){}
    [[nodiscard]] std::optional<ModifierObservation> observe(vise::NativeHandle h) noexcept override {
        const auto control=owner_.observe_control(h);
        return control?std::optional<ModifierObservation>(control->grip):std::nullopt;
    }
    [[nodiscard]] ModifierWriteResult write(const ModifierIdentity&,uint32_t,float) noexcept override;
private:
    vise::Host host_;
    TopSpeedBackend& owner_;
};
}



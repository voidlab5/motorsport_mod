#pragma once
// Physics-synchronous per-wheel tyre snapshot hook (GTA VI 1.0.2.1).
// Hooks the single final tyre-solver commit callsite (RVA 0x24f92f5 -> 0x50a4da0),
// read-only, pass-through for all non-player wheels, lock-free seqlock snapshot
// readable from both the script thread and the 500 Hz wheel force thread.
#include "wheel_force.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <array>
#include <atomic>
#include <cstdint>

namespace motorsport::wheel {

inline constexpr int max_physics_wheels=16;

struct PhysicsStatus {
    bool installed{};
    bool fault{};
    const char* reason{"not-installed"};
    uint64_t calls{};
    uint64_t age_ms{};
    int wheels{};
    float rest_load{};
    TyreAxleState axle{};
};

class WheelPhysics {
public:
    // Script-thread lifecycle: publishes the player's current wheel list and refreshes lease.
    void tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend) noexcept;
    // Unpatches the callsite cleanly and clears the player lease.
    void idle() noexcept;
    // Lock-free read of the current front-axle state, safe from the 500 Hz wheel thread.
    // Returns true iff the snapshot is fresh (age <= max_age_ms) and valid for the current car.
    [[nodiscard]] bool read_axle(uint64_t now_ms,uint64_t max_age_ms,TyreAxleState& out,uint64_t& age_ms) const noexcept;
    // Lock-free read of per-corner wheels in canonical [FL, FR, RL, RR] order.
    [[nodiscard]] bool read_corners(uint64_t now_ms,uint64_t max_age_ms,std::array<TyreWheelInput,4>& out,int& valid_count) const noexcept;
    [[nodiscard]] PhysicsStatus status(uint64_t now_ms) const noexcept;
};

}

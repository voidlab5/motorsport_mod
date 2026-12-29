#pragma once
// Stage 3: 1:1 Direct Steering (RVA 0x5135ca0) and Cabin Steering Wheel
// Animation (RVAs 0x3d6cad3, 0x3d00c4e, 0x3d00ca0) hooks for GTA VI 1.0.2.1.
// Pass-through for every vehicle except the player's while a physical wheel is
// actively driving with a fresh target; never forces first-person view.
#include <cstdint>

namespace motorsport::wheel {

struct SteeringStatus {
    bool direct_installed{};
    int anim_installed{};
    bool fault{};
    const char* reason{"not-installed"};
    uint64_t direct_overrides{};
    uint64_t anim_overrides{};
};

class WheelSteering {
public:
    // Script-thread lifecycle: installs hooks on demand and binds player pointers.
    void tick(uintptr_t image,uintptr_t vehicle_entity,uintptr_t wheel_component,
              bool want_direct,bool want_anim) noexcept;
    // Publishes fresh wheel target (game steer -1..+1 positive left, physical angle degrees positive right).
    // Pass driving=false to make all hooks pure pass-through immediately.
    void publish(bool driving,float game_steer,float physical_angle_deg) noexcept;
    // Atomically restores all hooks and clears targets.
    void idle() noexcept;
    [[nodiscard]] SteeringStatus status() const noexcept;
};

}

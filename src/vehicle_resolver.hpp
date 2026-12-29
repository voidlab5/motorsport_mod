#pragma once
#include <vise.hpp>
#include <optional>

namespace motorsport {
struct VehicleReading {
    vise::NativeHandle vehicle;
    uint64_t model{};
    float speed_mps{};
    vise::Vec3 velocity;
    vise::Vec3 forward;
};

// Only read-only SDK-documented natives. Never invoke a raw address.
class VehicleResolver {
public:
    explicit VehicleResolver(vise::Host host) : host_(host) {}
    [[nodiscard]] bool native_map_matches() const noexcept;
    [[nodiscard]] std::optional<VehicleReading> read_driver_vehicle(bool detailed=true, const char** unavailable=nullptr) const noexcept;
private:
    vise::Host host_;
};
}


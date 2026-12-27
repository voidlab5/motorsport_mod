#pragma once
// Reads from the player's car what its figures are worked out from. Script
// thread only; nothing is written.
#include "figures.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"

namespace motorsport {
// `curve` is the car's own swept torque curve. Empty when anything else about
// the car cannot be read.
[[nodiscard]] std::optional<CarFacts> read_car_facts(TopSpeedBackend&,const VehicleReading&,const EngineCurve& curve) noexcept;
}

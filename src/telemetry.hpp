#pragma once
#include "vehicle_resolver.hpp"

namespace motorsport {
struct TelemetryRow {
    uint64_t session{};
    double seconds{};
    double tick_ms{};
    VehicleReading reading{};
    std::optional<double> longitudinal_g;
    std::optional<double> lateral_g_left;
    std::optional<double> yaw_rad_s;
};
class Telemetry {
public:
    // G force and yaw are estimates from sequential world samples, not sensor natives.
    [[nodiscard]] std::optional<TelemetryRow> ingest(double seconds, double tick_ms,
        const std::optional<VehicleReading>& reading) noexcept;
    void reset() noexcept { last_.reset(); }
private:
    std::optional<TelemetryRow> last_;
    uint64_t sequence_{};
};
}

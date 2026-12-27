#include "telemetry.hpp"
#include <cmath>
#include <numbers>

namespace motorsport {
std::optional<TelemetryRow> Telemetry::ingest(double seconds, double tick_ms,
    const std::optional<VehicleReading>& reading) noexcept {
    if (!reading || !std::isfinite(seconds) || seconds<0) {
        reset();
        return {};
    }
    const auto& r=*reading;
    const bool same=last_ && last_->reading.vehicle==r.vehicle && last_->reading.model==r.model;
    const double dt=same ? seconds-last_->seconds : 0.0;
    const bool continuous=same && dt>=0.02 && dt<=0.5;
    if (!continuous) ++sequence_;
    TelemetryRow row{sequence_,seconds,tick_ms,r,{},{},{}};
    if (continuous) {
        const auto& old=last_->reading;
        const double fx=r.forward.x, fy=r.forward.y;
        const double mag=std::hypot(fx,fy);
        const double oldmag=std::hypot(old.forward.x,old.forward.y);
        if (mag>0.1 && oldmag>0.1) {
            const double x=fx/mag, y=fy/mag;
            const double ax=(static_cast<double>(r.velocity.x)-old.velocity.x)/dt;
            const double ay=(static_cast<double>(r.velocity.y)-old.velocity.y)/dt;
            constexpr double gravity=9.80665;
            row.longitudinal_g=(ax*x+ay*y)/gravity;
            row.lateral_g_left=(-ax*y+ay*x)/gravity;
            const double angle=std::atan2(fy,fx)-std::atan2(old.forward.y,old.forward.x);
            row.yaw_rad_s=std::remainder(angle,2.0*std::numbers::pi)/dt;
        }
    }
    last_=row;
    return row;
}
}

#pragma once
#include "brake_menu.hpp"
#include "top_speed_backend.hpp"
#include "tyres.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <string>

namespace motorsport {
// Script-thread side of the reference's brakes (marker enable-experimental-brakes).
// While the player's car is set to them, the title's brake force and anti-lock
// calls go through the plugin; otherwise the title is untouched.
class Brakes {
public:
    Brakes(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    // Each demand tick while opted in. No driver means not driving. `grades`
    // are the tyre grades in use, which change what the brakes are sized for.
    // `stability` hooks the calls for the stability management's braking
    // (aids_hook.hpp) on a car that keeps its own brakes too.
    void tick(const std::optional<VehicleReading>&,TopSpeedBackend*,const TyreSetup& grades,bool stability=false) noexcept;
    // Not opted in or not needed: the calls go back to the title.
    void idle() noexcept;
    // The setups in use, from the garage, whenever they change.
    void use(const BrakeBook&,bool file_ok) noexcept;
    // A saved setup needs the driver's car watched with the page closed.
    [[nodiscard]] bool wants_tick() const noexcept {return !book_.empty();}
    [[nodiscard]] const BrakeView& view() const noexcept {return view_;}
private:
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    BrakeBook book_;
    BrakeView view_{};
    bool file_ok_{true},header_{};
    uint64_t next_report_{},rows_{};
};
}

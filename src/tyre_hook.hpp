#pragma once
#include "tyre_menu.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <string>

namespace motorsport {
// Script-thread side of the tyre grades (marker enable-experimental-tyres).
// While the player's car has a grade chosen, the two calls to the title's
// friction routine go through the plugin; otherwise the title is untouched.
class Tyres {
public:
    Tyres(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    // Each demand tick while opted in. No driver means not driving.
    void tick(const std::optional<VehicleReading>&,TopSpeedBackend*,bool wear=false) noexcept;
    // Not opted in or not needed: the calls go back to the title.
    void idle() noexcept;
    // The grades in use, from the garage, whenever they change.
    void use(const TyreBook&,bool file_ok) noexcept;
    // A saved grade needs the driver's car watched with the page closed.
    [[nodiscard]] bool wants_tick() const noexcept;
    [[nodiscard]] const TyreView& view() const noexcept {return view_;}
private:
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    TyreBook book_;
    TyreView view_{};
    int wheels_{};
    bool file_ok_{true},header_{};
    uint64_t next_report_{},rows_{};
};
}

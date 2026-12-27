#pragma once
#include "diff_menu.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <string>

namespace motorsport {
// Script-thread side of the differential (marker enable-experimental-differential).
// While the player's car has a custom setup, one call in the title's
// differential goes through the plugin; otherwise the title is untouched.
class Differential {
public:
    Differential(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    // Each demand tick while opted in. No driver means not driving.
    void tick(const std::optional<VehicleReading>&,TopSpeedBackend*) noexcept;
    // Not opted in or not needed: the call goes back to the title.
    void idle() noexcept;
    // The setups in use, from the garage, whenever they change.
    void use(const DiffBook&,bool file_ok) noexcept;
    // A saved custom setup needs the driver's car watched with the page closed.
    [[nodiscard]] bool wants_tick() const noexcept;
    [[nodiscard]] const DiffView& view() const noexcept {return view_;}
private:
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    DiffBook book_;
    DiffView view_{};
    bool file_ok_{true},header_{};
    uint64_t next_report_{},rows_{};
};
}

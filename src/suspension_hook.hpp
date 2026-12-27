#pragma once
#include "alignment.hpp"
#include "suspension_menu.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <string>

namespace motorsport {
// Script-thread side of the suspension tuning (marker
// enable-experimental-suspension). While the player's car has a custom setup,
// five calls of the title's suspension go through the plugin; otherwise the
// title is untouched. Toe and the steering angle are written into its wheels
// (alignment.hpp) and taken back when they come off.
class Suspension {
public:
    Suspension(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    // Each demand tick while opted in. No driver means not driving. Toe and
    // steering are written only with `align`.
    void tick(const std::optional<VehicleReading>&,TopSpeedBackend*,bool align) noexcept;
    ~Suspension(){idle();}
    // Not opted in or not needed: the calls go back to the title.
    void idle() noexcept;
    // The setups in use, from the garage, whenever they change.
    void use(const SuspensionBook&,bool file_ok) noexcept;
    // A saved setup needs the driver's car watched with the page closed.
    [[nodiscard]] bool wants_tick() const noexcept {return !book_.empty()||alignment_.holding();}
    [[nodiscard]] const SuspensionView& view() const noexcept {return view_;}
private:
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    SuspensionBook book_;
    SuspensionView view_{};
    AlignmentKeeper alignment_;
    bool file_ok_{true},header_{};
    uint64_t next_report_{},rows_{};
};
}

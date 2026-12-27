#pragma once
// Script-thread side of the downforce (marker enable-experimental-aero). While
// the player's car has an aero part, the call that applies the title's own
// downforce goes through the plugin; otherwise the title is untouched. With
// enable-aero-probe alone the hook only records.
#include "aero_menu.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <string>

namespace motorsport {
class Aero {
public:
    Aero(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    ~Aero(){idle();}
    Aero(const Aero&)=delete;
    Aero& operator=(const Aero&)=delete;
    // The builds in use, from the garage, whenever they change.
    void use(const AeroBook&,bool file_ok) noexcept;
    // Each demand tick. `record` keeps a trace, `change` adds the forces.
    void tick(const std::optional<VehicleReading>&,TopSpeedBackend*,bool record,bool change) noexcept;
    // Not wanted: the call goes back to the title.
    void idle() noexcept;
    // A build in use needs the driver's car watched with the page closed.
    [[nodiscard]] bool wants_tick() const noexcept {return !book_.empty();}
    [[nodiscard]] const AeroView& view() const noexcept {return view_;}
private:
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    AeroBook book_;
    AeroView view_{};
    bool file_ok_{true},header_{},change_{};
    uint64_t next_report_{},rows_{};
};
}

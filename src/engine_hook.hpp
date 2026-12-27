#pragma once
#include "engine_probe.hpp"
#include "engine_menu.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <map>
#include <string>

namespace motorsport {
// Script-thread side of the engine's torque. The title's three calls of its
// torque lookup go through the plugin while the player's car has engine parts
// or a limiter in use (marker enable-experimental-engine), or while the probe
// records it (enable-engine-probe): the title's function is called unchanged,
// and only the player's engine gets the factor. Otherwise the title is
// untouched.
class EngineHook {
public:
    EngineHook(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    // The builds in use, from the garage, whenever they change.
    void use(const std::map<uint64_t,EngineBuild>&,bool file_ok) noexcept;
    // Each demand tick while opted in. No driver means not driving. `manual`
    // says whether the mod's manual gearbox is on, for the records.
    // `listen` without the others hooks the torque step alone, for the engine's sound.
    // `traction` hooks the calls for the traction control's cut (aids_hook.hpp).
    void tick(const std::optional<VehicleReading>&,TopSpeedBackend*,bool manual,bool record,bool change,bool listen=false,
              bool traction=false) noexcept;
    // The reference kit in use on the player's engine.
    [[nodiscard]] const Forced& forced() const noexcept {return build_.forced;}
    // Not opted in or not needed: the calls go back to the title.
    void idle() noexcept;
    // A car with parts needs watching with the page closed.
    [[nodiscard]] bool wants_tick() const noexcept {return !builds_.empty();}
    // The settings page's figures; the garage's part comes from the plugin.
    [[nodiscard]] const EngineView& view() const noexcept {return view_;}
    // The car's own swept curve, once it has been read for this model.
    [[nodiscard]] const EngineCurve* stock_curve(uint64_t model) const noexcept {return serial_&&curve_model_==model?&curve_:nullptr;}
    // The turbo's pressure on the player's engine now, for the dashboard.
    [[nodiscard]] static float boost_pressure() noexcept;
private:
    void drain() noexcept;
    void write_curve_file() noexcept;
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    std::map<uint64_t,EngineBuild> builds_;
    EngineBuild build_{};
    EngineView view_{};
    bool header_{},manual_{},running_{},record_{},change_{},file_ok_{true},curve_dirty_{};
    uint64_t next_report_{},next_sweep_{},rows_{},serial_{},model_{},curve_model_{};
    uintptr_t engine_{};
    EngineCurve curve_{};
    EngineFigures figures_{};
    // Calls of the title's compared with the swept curve.
    uint64_t checked_{};
    float worst_{};
};
}

#pragma once
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include "handling_menu.hpp"
#include "parked_validation.hpp"
#include <filesystem>
#include <fstream>
#include <string>

namespace motorsport {
// Dedicated research opt-in. The absence of this object means the normal
// diagnostics plugin has no access to the experimental backend or setter.
class ExperimentalTuning {
public:
    ExperimentalTuning(vise::Host host,std::filesystem::path dir,std::string token);
    void tick(TuningTrial::Time,const std::optional<VehicleReading>&) noexcept;
    void request_abort() noexcept { force_cancel_=true; }
    void request_restore() noexcept { if(menu_trial_&&trial_.pending())restore_requested_=true; }
    void shutdown_notice() noexcept;
    void standby() noexcept;
    [[nodiscard]] bool file_trial_available() const noexcept {return !force_cancel_&&!status_failed_&&!menu_used_&&trial_.state()==TrialState::idle&&!validation_.locked();}
    [[nodiscard]] bool validation_available() const noexcept {return !force_cancel_&&!status_failed_&&!validation_status_failed_&&validation_.phase()==ValidationPhase::idle&&!trial_.pending();}
    [[nodiscard]] bool pending() const noexcept { return trial_.pending()||validation_.pending(); }
    [[nodiscard]] TuningMenuView menu_view(TuningTrial::Time) const noexcept;
    void start_menu_trial(TuningTrial::Time,const std::optional<VehicleReading>&,const MenuRequest&) noexcept;
    void rearm_menu(TuningTrial::Time,const std::optional<VehicleReading>&) noexcept;
    void save_menu_preset(TuningTrial::Time,const std::optional<VehicleReading>&,const PresetRequest&) noexcept;
private:
    [[nodiscard]] bool menu_enabled() const;
    [[nodiscard]] bool menu_target_matches(TuningTrial::Time,const std::optional<VehicleReading>&,const MenuTarget&) const;
    void load_presets() noexcept;
    void update_status(const char* label,const char* reason) noexcept;
    void publish_transition() noexcept;
    void clear_ready() noexcept;
    void update_validation_status(const char*,const char*) noexcept;
    void sample_controls(TuningTrial::Time,const std::optional<VehicleReading>&) noexcept;
    [[nodiscard]] bool validation_enabled() const;
    vise::Host host_{};
    std::filesystem::path dir_;
    std::string token_;
    TopSpeedBackend backend_;
    ReducedGripBackend grip_backend_;
    TuningTrial trial_;
    ParkedValidation validation_;
    bool control_csv_started_{};
    Presets presets_;
    std::optional<ModifierObservation> ready_;
    std::optional<ModifierObservation> grip_ready_;
    uint64_t model_{},validation_model_{};
    unsigned stable_{},initialization_attempts_{};
    uint32_t callback_thread_{},callback_thread_changes_{};
    bool force_cancel_{},status_failed_{},menu_trial_{},menu_used_{},restore_requested_{},presets_ok_{true};
    bool validation_status_failed_{},validation_busy_{},control_log_failed_{};
    unsigned grip_stable_{};
    TuningTrial::Time next_control_{},next_validation_status_{};
    TuningTrial::Time next_probe_{},next_status_{},last_ready_{};
    TrialState reported_{TrialState::idle};
};
}





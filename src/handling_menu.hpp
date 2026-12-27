#pragma once
#include "tuning_trial.hpp"
#include "presets.hpp"
#include "manual_policy.hpp"
#include "diff_menu.hpp"
#include "tyre_menu.hpp"
#include "brake_menu.hpp"
#include "suspension_menu.hpp"
#include "garage_menu.hpp"
#include "engine_menu.hpp"
#include "weight_menu.hpp"
#include "aero_menu.hpp"
#include "centre_menu.hpp"
#include "aids_menu.hpp"
#include "figures.hpp"
#include <array>

namespace motorsport {
struct MenuTarget {
    ModifierObservation observation;
    uint64_t model{};
    bool operator==(const MenuTarget& b) const noexcept {
        return model==b.model&&observation.identity==b.observation.identity&&observation.bits==b.observation.bits;
    }
};
struct TuningMenuView {
    std::optional<MenuTarget> target;
    TrialState state{TrialState::idle};
    float requested{};
    bool menu_trial{},set_verified{},restore_verified{};
    std::optional<float> live,preset_delta;
    unsigned remaining_seconds{};
    bool can_rearm{},presets_ok{true},validation_busy{};
};
struct MenuRequest { MenuTarget target; float value{}; };
struct PresetRequest { MenuTarget target; float delta{}; };
struct MenuCommand { std::optional<MenuRequest> request; bool cancel{},rearm{},cancel_validation{}; std::optional<PresetRequest> save; };
struct MenuPanel {
    bool visible{},confirming{};
    unsigned selected{};
    uint64_t revision{};
    TuningMenuView tuning;
    ManualHud manual;
    GearPanel gears;
    DiffPanel diff;
    TyrePanel tyres;
    BrakePanel brakes;
    SuspensionPanel suspension;
    GaragePanel garage;
    EnginePanel engine;
    WeightPanel weight;
    AeroPanel aero;
    CentrePanel centre;
    AidPanel aids;
    // Drawn on the garage's own pages.
    FiguresPanel figures;
};
// Whether a garage page or one of the settings pages under it is up. The one
// list of them: the overlay draws by it and holds the game's keys by it.
inline bool setup_page_visible(const MenuPanel& p) noexcept {
    return p.gears.visible||p.diff.visible||p.tyres.visible||p.brakes.visible||p.suspension.visible||
        p.engine.visible||p.weight.visible||p.aero.visible||p.centre.visible||p.aids.visible||p.garage.visible;
}
// Small, original menu: negative raw-unit adjustments only, guarded sessions.
// An independent second press requires the confirmation frame
// to have been shown and the exact vehicle snapshot to still match.
class HandlingMenu {
public:
    static constexpr auto deltas=preset_deltas;
    MenuCommand update(TuningTrial::Time,MenuKey,bool foreground,bool overlay_fresh,bool parked,
                       const TuningMenuView&,uint64_t rendered_revision) noexcept;
    [[nodiscard]] const MenuPanel& panel() const noexcept { return panel_; }
    void reset() noexcept { panel_={}; confirmation_.reset(); expires_={}; }
private:
    void invalidate_confirmation() noexcept;
    void change() noexcept { ++panel_.revision; }
    MenuPanel panel_{};
    std::optional<MenuRequest> confirmation_;
    TuningTrial::Time expires_{};
};
}


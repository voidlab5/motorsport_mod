#pragma once
// The engine settings page: the power limiter, with what the fitted parts give.
// Changes need the car parked and the page on screen, as on the other pages.
#include "engine_parts.hpp"
#include "gear_menu.hpp"

namespace motorsport {
struct EngineView {
    bool available{},parked{},applied{},file_ok{true};
    // The title's code is not what was expected, so nothing is changed.
    bool failed{};
    uint64_t model{};
    EngineSetup setup{};
    // The fitted parts' figures, and how many parts they come from.
    TorqueFigures torque{};
    int parts{};
    // The turbocharger or supercharger on the car.
    Forced forced{};
    // The nitrous tank fitted, in seconds, and the additive, in percent.
    int nitrous_s{},additive{};
    // The car has a nitrous tank to fire: the game's part is on it.
    bool tank{};
    // Peak power of the swept curve, without and with the mod; 0 before a sweep.
    float stock_hp{},fitted_hp{};
    bool locked{};
    bool operator==(const EngineView&) const noexcept=default;
};
struct EnginePanel {
    bool visible{};
    uint64_t revision{};
    EngineView view;
};
struct EngineChange {uint64_t model{};EngineSetup setup;};
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t engine_revisions=1ull<<56;
class EngineMenu {
public:
    std::optional<EngineChange> update(MenuKey key,bool foreground,bool shown,const EngineView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){panel_.view=view;change();}
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model||!view.parked||!shown||view.locked)return {};
        EngineSetup next=view.setup;
        if(key==MenuKey::left)next.limiter=std::max(next.limiter-1,limiter_min);
        else if(key==MenuKey::right)next.limiter=std::min(next.limiter+1,limiter_max);
        else if(key==MenuKey::reset_row||key==MenuKey::reset_all)next={};
        else return {};
        if(next==view.setup)return {};
        return EngineChange{view.model,next};
    }
    [[nodiscard]] const EnginePanel& panel() const noexcept {return panel_;}
    void open() noexcept {if(!panel_.visible){panel_.visible=true;change();}}
    void close() noexcept {if(panel_.visible){panel_.visible=false;change();}}
private:
    void change() noexcept {panel_.revision=engine_revisions|((panel_.revision+1)&(engine_revisions-1));}
    EnginePanel panel_{};
};
}

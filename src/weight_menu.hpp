#pragma once
// The weight settings page: the reference's ballast, with what the car weighs. Changes
// need the car parked and the page on screen, as on the other pages.
#include "gear_menu.hpp"
#include "weight.hpp"

namespace motorsport {
struct WeightView {
    bool available{},parked{},file_ok{true};
    // What keeping the car at its weight came to.
    WeightState state{WeightState::off};
    uint64_t model{};
    WeightSetup setup{};
    WeightBuild build{};
    // The car's own mass and with the parts and ballast, kg; 0 until read.
    float stock{},mass{};
    // How many weight parts are on.
    int parts{};
    bool operator==(const WeightView&) const noexcept=default;
};
struct WeightPanel {
    bool visible{};
    uint64_t revision{};
    WeightView view;
};
struct WeightChange {uint64_t model{};WeightSetup setup;};
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t weight_revisions=1ull<<55;
class WeightMenu {
public:
    std::optional<WeightChange> update(MenuKey key,bool foreground,bool shown,const WeightView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){panel_.view=view;change();}
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model||!view.parked||!shown)return {};
        WeightSetup next=view.setup;
        if(key==MenuKey::left)next.ballast=std::max(next.ballast-ballast_step,0);
        else if(key==MenuKey::right)next.ballast=std::min(next.ballast+ballast_step,ballast_max);
        else if(key==MenuKey::reset_row||key==MenuKey::reset_all)next={};
        else return {};
        if(next==view.setup)return {};
        return WeightChange{view.model,next};
    }
    [[nodiscard]] const WeightPanel& panel() const noexcept {return panel_;}
    void open() noexcept {if(!panel_.visible){panel_.visible=true;change();}}
    void close() noexcept {if(panel_.visible){panel_.visible=false;change();}}
private:
    void change() noexcept {panel_.revision=weight_revisions|((panel_.revision+1)&(weight_revisions-1));}
    WeightPanel panel_{};
};
}

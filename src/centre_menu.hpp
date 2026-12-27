#pragma once
// The four wheel drive page: the front's share of the drive, the reference's centre
// differential. Changes need the car parked and the page on screen, as on the
// other pages.
#include "centre.hpp"
#include "gear_menu.hpp"

namespace motorsport {
struct CentreView {
    bool available{},parked{},file_ok{true};
    // What keeping the car's shares came to.
    CentreState state{CentreState::off};
    uint64_t model{};
    CentreSetup setup{};
    // The car's own front share, percent; 0 until read.
    int own_front{};
    bool locked{};
    bool operator==(const CentreView&) const noexcept=default;
};
struct CentrePanel {
    bool visible{};
    uint64_t revision{};
    CentreView view;
};
struct CentreChange {uint64_t model{};CentreSetup setup;};
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t centre_revisions=1ull<<53;
class CentreMenu {
public:
    std::optional<CentreChange> update(MenuKey key,bool foreground,bool shown,const CentreView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){panel_.view=view;change();}
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model||!view.parked||!shown||view.locked)return {};
        CentreSetup next=view.setup;
        if(key==MenuKey::left)next.front=std::max(next.front-1,centre_min);
        else if(key==MenuKey::right)next.front=std::min(next.front+1,centre_max);
        else if(key==MenuKey::reset_row||key==MenuKey::reset_all)next={};
        else return {};
        if(next==view.setup)return {};
        return CentreChange{view.model,next};
    }
    [[nodiscard]] const CentrePanel& panel() const noexcept {return panel_;}
    void open() noexcept {if(!panel_.visible){panel_.visible=true;change();}}
    void close() noexcept {if(panel_.visible){panel_.visible=false;change();}}
private:
    void change() noexcept {panel_.revision=centre_revisions|((panel_.revision+1)&(centre_revisions-1));}
    CentrePanel panel_{};
};
}

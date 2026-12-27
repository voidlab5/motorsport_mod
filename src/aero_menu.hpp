#pragma once
// The aero settings page: the reference's downforce, front and rear. A row is locked until
// its part is on the car. Changes need the car parked and the page on screen, as
// on the other pages.
#include "aero.hpp"
#include "gear_menu.hpp"

namespace motorsport {
struct AeroView {
    bool available{},parked{},applied{},file_ok{true};
    // The title's code is not what was expected, so nothing is changed.
    bool failed{};
    // The front kit and the rear wing are on the car.
    bool front_part{},rear_part{};
    uint64_t model{};
    AeroSetup setup{};
    bool operator==(const AeroView&) const noexcept=default;
};
struct AeroPanel {
    bool visible{};
    unsigned selected{};
    uint64_t revision{};
    AeroView view;
};
struct AeroChange {uint64_t model{};AeroSetup setup;};
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t aero_revisions=1ull<<54;
class AeroMenu {
public:
    std::optional<AeroChange> update(MenuKey key,bool foreground,bool shown,const AeroView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){
            if(panel_.view.model!=view.model)panel_.selected=0;
            panel_.view=view;change();
        }
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model)return {};
        if(key==MenuKey::previous||key==MenuKey::next){panel_.selected^=1u;change();return {};}
        if(!view.parked||!shown)return {};
        const bool rear=panel_.selected==1;
        if(!(rear?view.rear_part:view.front_part))return {};
        AeroSetup next=view.setup;
        int& value=rear?next.rear:next.front;
        const int standard=rear?rear_downforce_default:front_downforce_default;
        if(key==MenuKey::left)value=std::max(value-1,downforce_min);
        else if(key==MenuKey::right)value=std::min(value+1,downforce_max);
        else if(key==MenuKey::reset_row)value=standard;
        else if(key==MenuKey::reset_all)next={};
        else return {};
        if(next==view.setup)return {};
        return AeroChange{view.model,next};
    }
    [[nodiscard]] const AeroPanel& panel() const noexcept {return panel_;}
    void open() noexcept {if(!panel_.visible){panel_.visible=true;panel_.selected=0;change();}}
    void close() noexcept {if(panel_.visible){panel_.visible=false;change();}}
private:
    void change() noexcept {panel_.revision=aero_revisions|((panel_.revision+1)&(aero_revisions-1));}
    AeroPanel panel_{};
};
}

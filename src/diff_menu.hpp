#pragma once
#include "differential.hpp"
#include "gear_menu.hpp"

// The differential settings page, the second page of the setup key. Changes
// need the car parked and the page on screen, as on the gearbox page.
namespace motorsport {
struct DiffView {
    bool available{},parked{},applied{},file_ok{true};
    // The title's code is not what was expected, so nothing is changed.
    bool failed{};
    bool front_driven{},rear_driven{};
    uint64_t model{};
    // The saved setup, or one with both axles the car's own.
    DiffSetup setup{};
    // The part that opens these settings is not on the car.
    bool locked{};
    bool operator==(const DiffView&) const noexcept=default;
};
struct DiffPanel {
    bool visible{};
    unsigned selected{};
    uint64_t revision{};
    DiffView view;
};
// A setup with neither axle custom is forgotten.
struct DiffChange {uint64_t model{};DiffSetup setup;};
enum class DiffField { mode, initial, accel, brake };
struct DiffRow {int axle{};DiffField field{};};
// The rows that can be picked: each driven axle, and its three settings while
// it is custom. Returns how many.
inline unsigned diff_rows(const DiffView& v,std::array<DiffRow,8>& rows) noexcept {
    unsigned n=0;
    for(int axle=0;axle<2;++axle){
        if(!(axle?v.rear_driven:v.front_driven))continue;
        rows[n++]={axle,DiffField::mode};
        if((axle?v.setup.rear:v.setup.front).custom)
            for(const auto field:{DiffField::initial,DiffField::accel,DiffField::brake})rows[n++]={axle,field};
    }
    return n;
}
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t diff_revisions=1ull<<61;
class DiffMenu {
public:
    std::optional<DiffChange> update(MenuKey key,bool foreground,bool shown,const DiffView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){
            if(panel_.view.model!=view.model)panel_.selected=0;
            panel_.view=view;change();
        }
        if(key==MenuKey::gears){panel_.visible=!panel_.visible;change();return {};}
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model)return {};
        std::array<DiffRow,8> rows{};
        const unsigned count=diff_rows(view,rows);
        if(!count)return {};
        if(panel_.selected>=count){panel_.selected=count-1;change();}
        if(key==MenuKey::previous||key==MenuKey::next){
            panel_.selected=(panel_.selected+(key==MenuKey::next?1u:count-1u))%count;change();return {};
        }
        if(!view.parked||!shown||view.locked)return {};
        DiffSetup next=view.setup;
        const auto row=rows[panel_.selected];
        AxleSetup& axle=row.axle?next.rear:next.front;
        if(key==MenuKey::reset_all)next={};
        else if(key==MenuKey::reset_row)axle={};
        else if(key==MenuKey::left||key==MenuKey::right){
            const int step=key==MenuKey::right?1:-1;
            switch(row.field){
            case DiffField::mode: axle.custom=step>0;break;
            case DiffField::initial: axle.initial=std::clamp(axle.initial+step,0,diff_max);break;
            case DiffField::accel: axle.accel=std::clamp(axle.accel+step,0,diff_max);break;
            case DiffField::brake: axle.brake=std::clamp(axle.brake+step,0,diff_max);break;
            }
        }else return {};
        if(next==view.setup)return {};
        return DiffChange{view.model,next};
    }
    [[nodiscard]] const DiffPanel& panel() const noexcept {return panel_;}
    void open() noexcept {if(!panel_.visible){panel_.visible=true;change();}}
    void close() noexcept {if(panel_.visible){panel_.visible=false;change();}}
private:
    void change() noexcept {panel_.revision=diff_revisions|((panel_.revision+1)&(diff_revisions-1));}
    DiffPanel panel_{};
};
}

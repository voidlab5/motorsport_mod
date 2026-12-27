#pragma once
#include "suspension.hpp"
#include "gear_menu.hpp"

// The suspension page, the fifth page of the setup key. Changes need the car
// parked and the page on screen, as on the other pages.
namespace motorsport {
struct SuspensionView {
    bool available{},parked{},applied{},file_ok{true};
    // The title's code is not what was expected, so nothing is changed.
    bool failed{};
    uint64_t model{};
    // The sheet's settings as the kit has them.
    SuspensionSetup setup{};
    // The kit on the car. The full one unless the garage says otherwise.
    SuspensionKit kit{full_kit()};
    // The car's own spring rates, kgf/mm, once the step has been seen.
    float own_front_rate{},own_rear_rate{};
    // The car has no anti-roll bar on either axle, so a level gives it one.
    bool no_bar{};
    // The part that opens these settings is not on the car.
    bool locked{};
    // Toe and steering can be written (marker enable-experimental-alignment),
    // and how far the car's own front wheels turn, degrees.
    bool alignment{true};
    float own_lock_degrees{};
    bool operator==(const SuspensionView&) const noexcept=default;
};
struct SuspensionPanel {
    bool visible{};
    unsigned selected{};
    uint64_t revision{};
    SuspensionView view;
};
// A setup that is not custom is forgotten.
struct SuspensionChange {uint64_t model{};SuspensionSetup setup;};
// The cells: whose suspension, then front and rear of each setting, then the
// front's steering angle. The settings are listed on the car's own too, and
// moving one makes it custom.
inline constexpr unsigned suspension_cells=2u+unsigned(suspension_fields)*2u;
inline constexpr unsigned lock_cell=suspension_cells-1;
// Whether a cell can be changed with what is on the car.
inline bool cell_open(const SuspensionView& v,unsigned cell) noexcept {
    if(v.kit.kind==SuspensionKind::none)return false;
    if(!cell)return v.kit.kind!=SuspensionKind::sports;
    if(cell==lock_cell)return v.kit.kind==SuspensionKind::full&&v.alignment;
    const int setting=int((cell-1)/2);
    if(setting==toe_field&&!v.alignment)return false;
    return kit_opens(v.kit.kind,setting);
}
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t suspension_revisions=1ull<<58;
class SuspensionMenu {
public:
    std::optional<SuspensionChange> update(MenuKey key,bool foreground,bool shown,const SuspensionView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){
            if(panel_.view.model!=view.model)panel_.selected=0;
            panel_.view=view;change();
        }
        if(key==MenuKey::gears){panel_.visible=!panel_.visible;change();return {};}
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model)return {};
        constexpr unsigned count=suspension_cells;
        if(key==MenuKey::previous||key==MenuKey::next){
            panel_.selected=(panel_.selected+(key==MenuKey::next?1u:count-1u))%count;change();return {};
        }
        if(!view.parked||!shown||view.locked)return {};
        SuspensionSetup next=view.setup;
        const unsigned cell=panel_.selected;
        const int setting=cell&&cell!=lock_cell?int((cell-1)/2):0;
        AxleSuspension& axle=cell&&!((cell-1)%2)?next.front:next.rear;
        if(key==MenuKey::reset_all)next={};
        else if(!cell_open(view,cell))return {};
        else if(key==MenuKey::reset_row){
            if(!cell)next={};
            else if(cell==lock_cell)next.lock=0;
            else field(axle,setting)=field_ranges[size_t(setting)].own;
        }else if(key==MenuKey::left||key==MenuKey::right){
            const int step=key==MenuKey::right?1:-1;
            if(!cell){
                if(step>0)next.custom=true;
                else next={};
            }else if(cell==lock_cell){
                const int moved=std::clamp(next.lock+step,-lock_max,lock_max);
                if(moved==next.lock)return {};
                next.lock=moved;next.custom=true;
            }else{
                const auto range=kit_range(view.kit,setting);
                int& value=field(axle,setting);
                const int moved=std::clamp(value+step*range.step,range.low,range.high);
                if(moved==value)return {};
                value=moved;next.custom=true;
            }
        }else return {};
        if(next==view.setup)return {};
        return SuspensionChange{view.model,next};
    }
    [[nodiscard]] const SuspensionPanel& panel() const noexcept {return panel_;}
    void open() noexcept {if(!panel_.visible){panel_.visible=true;change();}}
    void close() noexcept {if(panel_.visible){panel_.visible=false;change();}}
private:
    void change() noexcept {panel_.revision=suspension_revisions|((panel_.revision+1)&(suspension_revisions-1));}
    SuspensionPanel panel_{};
};
}

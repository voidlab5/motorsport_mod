#pragma once
#include "brakes.hpp"
#include "gear_menu.hpp"

// The brake page, the fourth page of the setup key. Changes need the car
// parked and the page on screen, as on the other pages.
namespace motorsport {
struct BrakeView {
    bool available{},parked{},applied{},file_ok{true};
    // The title's code is not what was expected, so nothing is changed.
    bool failed{};
    // Wheels with and without anti-lock.
    int abs_wheels{},wheels{};
    uint64_t model{};
    BrakeSetup setup{};
    // The title's brake force for the car, and the reference's per wheel of each axle.
    float own_force{},front_force{},rear_force{};
    // The part that opens these settings is not on the car.
    bool locked{};
    bool operator==(const BrakeView&) const noexcept=default;
};
struct BrakePanel {
    bool visible{};
    unsigned selected{};
    uint64_t revision{};
    BrakeView view;
};
// A setup that is not the reference's is forgotten.
struct BrakeChange {uint64_t model{};BrakeSetup setup;};
// The rows: whose brakes, and with the reference's the two balances and, on a car with
// anti-lock, the anti-lock.
inline unsigned brake_rows(const BrakeView& v) noexcept {return v.setup.ref?(v.abs_wheels>0?4u:3u):1u;}
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t brake_revisions=1ull<<59;
class BrakeMenu {
public:
    std::optional<BrakeChange> update(MenuKey key,bool foreground,bool shown,const BrakeView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){
            if(panel_.view.model!=view.model)panel_.selected=0;
            panel_.view=view;change();
        }
        if(key==MenuKey::gears){panel_.visible=!panel_.visible;change();return {};}
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model)return {};
        const unsigned count=brake_rows(view);
        if(panel_.selected>=count){panel_.selected=count-1;change();}
        if(key==MenuKey::previous||key==MenuKey::next){
            panel_.selected=(panel_.selected+(key==MenuKey::next?1u:count-1u))%count;change();return {};
        }
        if(!view.parked||!shown||view.locked)return {};
        BrakeSetup next=view.setup;
        const unsigned row=panel_.selected;
        if(key==MenuKey::reset_all)next={};
        else if(key==MenuKey::reset_row){
            if(row==0)next={};
            else if(row==3)next.abs_off=false;
            else (row==1?next.front:next.rear)=brake_balance_default;
        }else if(key==MenuKey::left||key==MenuKey::right){
            const int step=key==MenuKey::right?1:-1;
            if(row==0){
                if(step>0)next.ref=true;
                else next={};
            }else if(row==3){
                next.abs_off=step<0;
            }else{
                int& balance=row==1?next.front:next.rear;
                balance=std::clamp(balance+step,0,brake_balance_max);
            }
        }else return {};
        if(next==view.setup)return {};
        return BrakeChange{view.model,next};
    }
    [[nodiscard]] const BrakePanel& panel() const noexcept {return panel_;}
    void open() noexcept {if(!panel_.visible){panel_.visible=true;change();}}
    void close() noexcept {if(panel_.visible){panel_.visible=false;change();}}
private:
    void change() noexcept {panel_.revision=brake_revisions|((panel_.revision+1)&(brake_revisions-1));}
    BrakePanel panel_{};
};
}

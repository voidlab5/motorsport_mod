#pragma once
// The driving options page: the reference's traction control and stability management,
// and tyre wear and fuel use. They need no part. Changes need the car parked and the page on screen, as on
// the other pages.
#include "aids.hpp"
#include "gear_menu.hpp"

namespace motorsport {
struct AidView {
    bool available{},parked{},file_ok{true};
    // The title's code is not what was expected, so nothing is changed.
    bool failed{};
    // Traction control can act (engine hook), stability management (brake hook),
    // tyre wear (tyre hook), fuel use (the car's tank is found).
    bool traction{true},stability{true},wearing{true},fuelling{true};
    uint64_t model{};
    AidSetup setup{};
    // The most worn tyre of each axle, 0 new to 1; the tank and what is in it,
    // litres, 0 while unknown.
    float front_wear{},rear_wear{},fuel_litres{},tank_litres{};
    bool operator==(const AidView&) const noexcept=default;
};
struct AidPanel {
    bool visible{};
    unsigned selected{};
    uint64_t revision{};
    AidView view;
};
struct AidChange {uint64_t model{};AidSetup setup;};
inline constexpr unsigned aid_rows=5;
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t aid_revisions=1ull<<53;
class AidMenu {
public:
    std::optional<AidChange> update(MenuKey key,bool foreground,bool shown,const AidView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){
            if(panel_.view.model!=view.model)panel_.selected=0;
            panel_.view=view;change();
        }
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model)return {};
        if(key==MenuKey::previous||key==MenuKey::next){
            panel_.selected=(panel_.selected+(key==MenuKey::next?1u:aid_rows-1u))%aid_rows;change();return {};
        }
        if(!view.parked||!shown)return {};
        AidSetup next=view.setup;
        int* const values[aid_rows]{&next.tcs,&next.oversteer,&next.understeer,&next.wear,&next.fuel};
        const bool opens[aid_rows]{view.traction,view.stability,view.stability,view.wearing,view.fuelling};
        int& value=*values[panel_.selected];
        const bool open=opens[panel_.selected];
        const int most=panel_.selected<3?aid_max:use_levels;
        if(key==MenuKey::reset_all)next={};
        else if(!open)return {};
        else if(key==MenuKey::left)value=std::max(value-1,0);
        else if(key==MenuKey::right)value=std::min(value+1,most);
        else if(key==MenuKey::reset_row)value=0;
        else return {};
        if(next==view.setup)return {};
        return AidChange{view.model,next};
    }
    [[nodiscard]] const AidPanel& panel() const noexcept {return panel_;}
    void open() noexcept {if(!panel_.visible){panel_.visible=true;panel_.selected=0;change();}}
    void close() noexcept {if(panel_.visible){panel_.visible=false;change();}}
private:
    void change() noexcept {panel_.revision=aid_revisions|((panel_.revision+1)&(aid_revisions-1));}
    AidPanel panel_{};
};
}

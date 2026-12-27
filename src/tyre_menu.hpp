#pragma once
#include "tyres.hpp"
#include "gear_menu.hpp"
#include <algorithm>

// The tyre page, the third page of the setup key. Changes need the car parked
// and the page on screen, as on the other two.
namespace motorsport {
struct TyreView {
    bool available{},parked{},applied{},file_ok{true};
    // The title's code is not what was expected, so nothing is changed.
    bool failed{};
    uint64_t model{};
    TyreSetup setup{};
    float own_front{},own_rear{},long_front{},long_rear{},brake_force{};
    // No tyre has been bought for the car.
    bool locked{};
    // A bit for each grade the car owns, by its number.
    uint32_t owned{0xffe};
    bool operator==(const TyreView&) const noexcept=default;
};
struct TyrePanel {
    bool visible{};
    unsigned selected{};
    uint64_t revision{};
    TyreView view;
};
// A setup with both axles the car's own is forgotten.
struct TyreChange {uint64_t model{};TyreSetup setup;};
// The rows: both axles together, then each.
inline constexpr unsigned tyre_rows=3;
// The next grade the car has in that direction, softer to the right, the car's
// own before the hardest; the grade itself at either end.
inline int next_grade(uint32_t owned,int grade,int step) noexcept {
    int at=0;
    while(at<=tyre_grades&&tyre_order[size_t(at)]!=grade)++at;
    for(int i=at+step;i>=0&&i<=tyre_grades;i+=step){
        const int g=tyre_order[size_t(i)];
        if(!g||((owned>>g)&1u))return g;
    }
    return grade;
}
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t tyre_revisions=1ull<<60;
class TyreMenu {
public:
    std::optional<TyreChange> update(MenuKey key,bool foreground,bool shown,const TyreView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){
            if(panel_.view.model!=view.model)panel_.selected=0;
            panel_.view=view;change();
        }
        if(key==MenuKey::gears){panel_.visible=!panel_.visible;change();return {};}
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model)return {};
        if(key==MenuKey::previous||key==MenuKey::next){
            panel_.selected=(panel_.selected+(key==MenuKey::next?1u:tyre_rows-1u))%tyre_rows;change();return {};
        }
        if(!view.parked||!shown||view.locked)return {};
        TyreSetup next=view.setup;
        const unsigned row=panel_.selected;
        if(key==MenuKey::reset_all)next={};
        else if(key==MenuKey::reset_row){
            if(row!=2)next.front=0;
            if(row!=1)next.rear=0;
        }else if(key==MenuKey::left||key==MenuKey::right){
            const int step=key==MenuKey::right?1:-1;
            int& grade=row==2?next.rear:next.front;
            grade=next_grade(view.owned,grade,step);
            // The first row moves both, starting from the front's.
            if(!row)next.rear=next.front;
        }else return {};
        if(next==view.setup)return {};
        return TyreChange{view.model,next};
    }
    [[nodiscard]] const TyrePanel& panel() const noexcept {return panel_;}
    void open() noexcept {if(!panel_.visible){panel_.visible=true;change();}}
    void close() noexcept {if(panel_.visible){panel_.visible=false;change();}}
private:
    void change() noexcept {panel_.revision=tyre_revisions|((panel_.revision+1)&(tyre_revisions-1));}
    TyrePanel panel_{};
};
}

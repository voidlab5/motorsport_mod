#pragma once
#include "gear_graph.hpp"

// The gearbox settings page: forward gears and the final gear of the car the
// player sits in, and the graph of them. Changes need the car parked and the
// page on screen.
namespace motorsport {
enum class MenuKey { none, open, previous, next, accept, back, save, load, gears, left, right, reset_row, reset_all };
struct GearView {
    bool available{},parked{},applied{},file_ok{true};
    uint64_t model{};
    GearStock stock{};
    std::optional<GearSetup> setup;
    // For the graph: the engine's limit and the driven wheels' radius (m).
    float redline_rad{},wheel_radius{};
    // The part that opens these settings is not on the car.
    bool locked{};
    // The reference's close-ratio box: its ratios are shown and cannot be changed.
    bool close{};
    bool operator==(const GearView&) const noexcept=default;
};
struct GearPanel {
    bool visible{};
    unsigned selected{};
    uint64_t revision{};
    GearView view;
};
// No setup means the car goes back to its own gearing.
struct GearChange {uint64_t model{};std::optional<GearSetup> setup;};
// The mouse on the graph's picture, in that picture's pixels. `pressed` is set
// once for each press of the button, with where it happened.
struct GraphPointer {
    int width{},height{};
    float x{},y{},press_x{},press_y{};
    bool down{},pressed{};
};
inline GearSetup shown_setup(const GearView& v) noexcept {
    return v.setup&&setup_fits(v.stock,*v.setup)?*v.setup:stock_setup(v.stock);
}
inline GraphData graph_data(const GearPanel& p) noexcept {
    GraphData g{};
    if(!p.view.available)return g;
    g.stock=p.view.stock;g.current=shown_setup(p.view);
    g.redline_rad=p.view.redline_rad;g.wheel_radius=p.view.wheel_radius;
    g.selected=static_cast<int>(p.selected);
    return g;
}
// Keeps its revisions apart from the handling panel's.
inline constexpr uint64_t gear_revisions=1ull<<62;
class GearMenu {
public:
    std::optional<GearChange> update(MenuKey key,bool foreground,bool shown,const GearView& view) noexcept {
        if(!foreground){close();return {};}
        if(panel_.view!=view){
            if(panel_.view.model!=view.model){panel_.selected=0;release();}
            panel_.view=view;change();
        }
        if(key==MenuKey::gears){panel_.visible=!panel_.visible;release();change();return {};}
        if(!panel_.visible)return {};
        if(key==MenuKey::back){close();return {};}
        if(!view.available||!view.model||!valid_stock(view.stock))return {};
        const GearSetup current=shown_setup(view);
        const unsigned rows=static_cast<unsigned>(current.gears)+1;
        if(panel_.selected>=rows){panel_.selected=rows-1;change();}
        if(key==MenuKey::previous||key==MenuKey::next){
            panel_.selected=(panel_.selected+(key==MenuKey::next?1u:rows-1u))%rows;change();return {};
        }
        if(!view.parked||!shown||view.locked||view.close)return {};
        const int row=static_cast<int>(panel_.selected);
        GearSetup next=current;
        if(key==MenuKey::left)next=adjust_gear(view.stock,current,row,-gear_step);
        else if(key==MenuKey::right)next=adjust_gear(view.stock,current,row,gear_step);
        else if(key==MenuKey::reset_row)next=reset_gear(view.stock,current,row);
        else if(key==MenuKey::reset_all){
            // Also clears a saved setup made for a different number of gears.
            if(!view.setup)return {};
            return GearChange{view.model,std::nullopt};
        }else return {};
        return changed(view,current,next);
    }
    // A press on the graph picks what is under it; holding drags it. Picking
    // works at any time, dragging only while parked.
    std::optional<GearChange> pointer(const GraphPointer& p,const GearView& view) noexcept {
        if(!panel_.visible||!view.available||!view.model||p.width<=0){release();return {};}
        GearPanel now=panel_;now.view=view;
        GraphData g=graph_data(now);
        if(!graph_drawable(g)){release();return {};}
        const float scale=p.width/graph_width;
        if(p.pressed){
            release();
            const auto hit=graph_hit(g,p.press_x/scale,p.press_y/scale);
            if(hit.row>=0){
                if(panel_.selected!=static_cast<unsigned>(hit.row)){panel_.selected=static_cast<unsigned>(hit.row);change();}
                if(view.parked&&!view.locked&&!view.close){held_=hit;change();}
            }
        }
        if(held_.row<0)return {};
        if(!view.parked||view.locked||view.close){release();return {};}
        std::optional<GearChange> out;
        // A click that does not move changes nothing.
        const bool moved=std::hypot(p.x-p.press_x,p.y-p.press_y)>2.f*scale;
        dragged_=dragged_||moved;
        if(dragged_)out=changed(view,g.current,graph_drag(g,held_,p.x/scale,p.y/scale));
        if(!p.down)release();
        return out;
    }
    // Takes a newer reading of the same car, so the graph follows a drag at once.
    void refresh(const GearView& view) noexcept {
        if(panel_.view!=view&&view.model==panel_.view.model){panel_.view=view;change();}
    }
    [[nodiscard]] const GearPanel& panel() const noexcept {return panel_;}
    [[nodiscard]] bool holding() const noexcept {return held_.row>=0;}
    void open() noexcept {if(!panel_.visible){release();panel_.visible=true;change();}}
    void close() noexcept {release();if(panel_.visible){panel_.visible=false;change();}}
private:
    static std::optional<GearChange> changed(const GearView& view,const GearSetup& current,const GearSetup& next) noexcept {
        if(next==current)return {};
        if(same_as_stock(view.stock,next))return GearChange{view.model,std::nullopt};
        return GearChange{view.model,next};
    }
    void release() noexcept {held_={};dragged_=false;}
    void change() noexcept {panel_.revision=gear_revisions|((panel_.revision+1)&(gear_revisions-1));}
    GearPanel panel_{};
    GraphHit held_{};
    bool dragged_{};
};
}

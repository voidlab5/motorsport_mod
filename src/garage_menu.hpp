#pragma once
// The garage's pages, opened by the setup key: the Tuning Shop, GT Auto and the
// Car Settings list. A system's own settings page (gearbox, differential, tyres,
// brakes, suspension, engine, weight, aero) is reached from the list. Navigation only; drawing is in
// host_overlay_client.cpp.
#include "garage.hpp"
#include "gear_menu.hpp"
#include "gt_auto.hpp"
#include <memory>

namespace motorsport {
enum class GaragePage { closed, hub, categories, parts, settings, system, auto_menu, auto_items };
struct GarageView {
    // The player sits in a car; it stands still.
    bool available{},parked{},file_ok{true};
    // Both ends of the car are driven.
    bool four_wheel{};
    // Not a car: no tuning part is sold for it.
    bool no_parts{};
    uint64_t model{};
    // The systems switched on by their marker files, a bit for each System.
    unsigned systems{};
    CarRecord car{};
    // Set while things cost money: the reference's prices, what the player can pay with
    // and what the reference game would call the car's price.
    std::shared_ptr<const money::Prices> prices;
    money::Balance balance{};
    int car_value{};
    // GT Auto's lists for this car, once read.
    std::shared_ptr<const gtauto::Offer> offer;
    // What the title has in each of GT Auto's slots on the car.
    std::map<uint32_t,uint32_t> fitted_items;
    bool dirty{},engine_hurt{},body_hurt{};
    // Why the last thing asked for was not done, or what was.
    std::string message;
    bool operator==(const GarageView&) const noexcept=default;
};
struct GaragePanel {
    bool visible{};
    GaragePage page{GaragePage::closed};
    // The row picked, and on the parts page the shop category shown.
    unsigned selected{},category{};
    uint64_t revision{};
    GarageView view;
};
struct GarageChange {
    enum class Kind { part, sheet, wash, repair, look } kind{};
    uint64_t model{};
    // The part's place in the catalog, the sheet, or GT Auto's shelf.
    int value{};
    // A look: the choice's row, 0 for the car's own.
    int row{};
};
// GT Auto's place in the systems bits.
inline constexpr unsigned gt_auto_bit=1u<<17;
inline constexpr unsigned auto_page_step=10;
inline bool system_on(unsigned systems,System system) noexcept {return (systems>>unsigned(system))&1u;}
// The systems of the Car Settings list, in its order: those with a page.
inline std::vector<System> settings_systems(unsigned systems) {
    std::vector<System> out;
    for(int i=0;i<system_count;++i)if(system_on(systems,System(i))&&System(i)!=System::drivetrain)out.push_back(System(i));
    return out;
}
// Set in `systems` when the reference's suspension kit figures are there: without them
// the sports and height-adjustable kits would do nothing, so they are not sold.
inline constexpr unsigned kit_figures_bit=1u<<16;
inline bool sold(const Part& part,unsigned systems) noexcept {
    if(part.kit==int(SuspensionKind::sports)||part.kit==int(SuspensionKind::height))
        if(!(systems&kit_figures_bit))return false;
    return system_on(systems,part.opens);
}
// The shop's categories that have a part for a system switched on.
inline std::vector<std::string_view> shop_categories(unsigned systems) {
    std::vector<std::string_view> out;
    for(const auto& part:catalog)
        if(sold(part,systems)&&std::find(out.begin(),out.end(),part.category)==out.end())out.push_back(part.category);
    return out;
}
inline std::vector<size_t> category_parts(std::string_view category,unsigned systems) {
    std::vector<size_t> out;
    for(size_t i=0;i<catalog.size();++i)
        if(catalog[i].category==category&&sold(catalog[i],systems))out.push_back(i);
    return out;
}
// Keeps its revisions apart from the other pages'.
inline constexpr uint64_t garage_revisions=1ull<<57;
class GarageMenu {
public:
    // `shown` says the page is on screen: nothing is bought, fitted or switched
    // before that, nor while the car moves.
    std::optional<GarageChange> update(MenuKey key,bool foreground,bool shown,const GarageView& view) noexcept {
        try {return step(key,foreground,shown,view);}catch(...){close();return {};}
    }
    [[nodiscard]] const GaragePanel& panel() const noexcept {return panel_;}
    [[nodiscard]] bool open() const noexcept {return panel_.page!=GaragePage::closed;}
    // The system whose settings page is up.
    [[nodiscard]] std::optional<System> system_page() const noexcept {
        if(panel_.page!=GaragePage::system)return {};
        return system_;
    }
    void close() noexcept {if(open())go(GaragePage::closed,0);}
    // The choice highlighted on a GT Auto list, to be tried on the car: its
    // shelf and row. Row 0, the car's own, tries nothing.
    [[nodiscard]] std::optional<std::pair<unsigned,unsigned>> preview() const noexcept {
        if(panel_.page!=GaragePage::auto_items||!panel_.selected)return {};
        return std::pair{panel_.category,panel_.selected};
    }
private:
    std::optional<GarageChange> step(MenuKey key,bool foreground,bool shown,const GarageView& view) {
        if(!foreground){close();return {};}
        if(panel_.view!=view){panel_.view=view;change();}
        // Another car: its own pages from the start.
        if(view.model&&view.model!=car_){
            if(car_&&open())go(GaragePage::hub,0);
            car_=view.model;
        }
        if(key==MenuKey::gears){
            if(open())close();
            else if(view.systems){hub_=0;go(GaragePage::hub,0);}
            return {};
        }
        if(!open())return {};
        if(!view.systems){close();return {};}
        if(key==MenuKey::back){back();return {};}
        if(panel_.page==GaragePage::system){
            if(!system_on(view.systems,system_))go(GaragePage::settings,0);
            return {};
        }
        const unsigned count=rows(view);
        if(!count){go(GaragePage::hub,0);return {};}
        if(panel_.selected>=count){panel_.selected=count-1;change();}
        if(key==MenuKey::previous||key==MenuKey::next){
            panel_.selected=(panel_.selected+(key==MenuKey::next?1u:count-1u))%count;change();return {};
        }
        if(!view.available||!view.model)return {};
        const bool may_change=view.parked&&shown;
        if(panel_.page==GaragePage::auto_items&&(key==MenuKey::left||key==MenuKey::right)){
            panel_.selected=key==MenuKey::right?std::min(panel_.selected+auto_page_step,count-1):
                panel_.selected>auto_page_step?panel_.selected-auto_page_step:0;
            change();return {};
        }
        const bool sheet_row=(panel_.page==GaragePage::hub&&panel_.selected==2)||(panel_.page==GaragePage::settings&&panel_.selected==0);
        if(sheet_row&&(key==MenuKey::left||key==MenuKey::right)){
            const int next=view.car.sheet+(key==MenuKey::right?1:-1);
            if(!may_change||next<0||next>=sheet_count)return {};
            return GarageChange{GarageChange::Kind::sheet,view.model,next};
        }
        if(key!=MenuKey::accept)return {};
        switch(panel_.page){
        case GaragePage::hub:
            if(panel_.selected==0){hub_=0;go(GaragePage::categories,0);}
            else if(panel_.selected==1){hub_=1;go(GaragePage::settings,0);}
            else if(panel_.selected==3&&view.offer){hub_=3;go(GaragePage::auto_menu,0);}
            return {};
        case GaragePage::auto_menu:{
            const auto& shelf=view.offer->shelves[panel_.selected];
            const auto kind=gtauto::categories[shelf.category].kind;
            if(kind==gtauto::Kind::wash||kind==gtauto::Kind::repair){
                if(!may_change)return {};
                return GarageChange{kind==gtauto::Kind::wash?GarageChange::Kind::wash:GarageChange::Kind::repair,view.model};
            }
            panel_.category=panel_.selected;
            // The list opens on what GT Auto last put on the car.
            unsigned at=0;
            if(const auto look=view.car.looks.find(gtauto::categories[shelf.category].slot);look!=view.car.looks.end())
                for(size_t i=0;i<shelf.choices.size();++i)if(shelf.choices[i].item==look->second.item)at=unsigned(i+1);
            go(GaragePage::auto_items,at);
            return {};
        }
        case GaragePage::auto_items:
            if(!may_change)return {};
            return GarageChange{GarageChange::Kind::look,view.model,int(panel_.category),int(panel_.selected)};
        case GaragePage::categories:
            panel_.category=panel_.selected;go(GaragePage::parts,0);
            return {};
        case GaragePage::settings:
            if(panel_.selected){
                const auto systems=settings_systems(view.systems);
                system_=systems[panel_.selected-1];row_=panel_.selected;
                go(GaragePage::system,panel_.selected);
            }
            return {};
        case GaragePage::parts:{
            if(!may_change)return {};
            const auto parts=category_parts(shop_categories(view.systems)[panel_.category],view.systems);
            // A part for four wheel drive only goes on no other car; it can always come off.
            const size_t picked=parts[panel_.selected];
            if(catalog[picked].four_wheel&&!view.four_wheel&&!(view.car.fitted&part_bit(picked)))return {};
            // Nothing is sold to a vehicle that is not a car; what it has can
            // still go on and off.
            if(view.no_parts&&!(view.car.owned&part_bit(picked)))return {};
            return GarageChange{GarageChange::Kind::part,view.model,int(picked)};
        }
        default: return {};
        }
    }
    // How many rows the page on screen has to pick from.
    unsigned rows(const GarageView& view) {
        switch(panel_.page){
        case GaragePage::hub: return view.offer?4:3;
        case GaragePage::auto_menu: return view.offer?unsigned(view.offer->shelves.size()):0;
        case GaragePage::auto_items:
            if(!view.offer||panel_.category>=view.offer->shelves.size())return 0;
            return 1+unsigned(view.offer->shelves[panel_.category].choices.size());
        case GaragePage::categories: return unsigned(shop_categories(view.systems).size());
        case GaragePage::parts:{
            const auto categories=shop_categories(view.systems);
            if(panel_.category>=categories.size())return 0;
            return unsigned(category_parts(categories[panel_.category],view.systems).size());
        }
        case GaragePage::settings: return 1+unsigned(settings_systems(view.systems).size());
        default: return 0;
        }
    }
    void back() noexcept {
        switch(panel_.page){
        case GaragePage::system: go(GaragePage::settings,row_);break;
        case GaragePage::parts: go(GaragePage::categories,panel_.category);break;
        case GaragePage::categories: case GaragePage::settings: case GaragePage::auto_menu: go(GaragePage::hub,hub_);break;
        case GaragePage::auto_items: go(GaragePage::auto_menu,panel_.category);break;
        default: close();break;
        }
    }
    void go(GaragePage page,unsigned selected) noexcept {
        panel_.page=page;panel_.selected=selected;
        panel_.visible=page!=GaragePage::closed&&page!=GaragePage::system;
        change();
    }
    void change() noexcept {panel_.revision=garage_revisions|((panel_.revision+1)&(garage_revisions-1));}
    GaragePanel panel_{};
    System system_{};
    // Where to return to: the hub's row, and the settings list's.
    unsigned hub_{},row_{};
    // The car last seen.
    uint64_t car_{};
};
}

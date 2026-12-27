#pragma once
// A made-up car in a made-up shop, for the tests, the stills and the in-game
// font test. Names and prices of the title's parts here are samples.
#include "shop_screens.hpp"
#include <memory>

namespace shopsample {
using namespace motorsport;
using namespace motorsport::shopui;
inline const char* price_text="motorsport-ref-prices-v1\necu-sports 1000\nna-stage-1 2500\nna-stage-2 15000\nna-stage-3 30000\nair-sports 250\nair-racing 450\n"
    "intake-manifold 2500\nexhaust-sports 1500\nexhaust-semi 7500\nexhaust-racing 10000\nexhaust-manifold 3500\ncat-sports 500\ncat-racing 4000\n"
    "turbo-low 4500\nturbo-mid 10000\nturbo-high 20000\nturbo-super 100000\nturbo-ultra 120000\nsupercharger 17500\n"
    "nitro-5 500\nnitro-10 1000\nnitro-20 2000\nnitro-30 3000\nnitro-60 6000\nnitro-90 12000\nnitro-120 15000\nadditive-1 1000\nadditive-2 2000\nadditive-3 5000\n"
    "gearbox-full 20000\ngearbox-close 6000\nclutch-single 1500\nclutch-twin 2500\nclutch-triple 5000\nflywheel-sports 650\nflywheel-semi 1500\nflywheel-racing 4000\n"
    "propshaft-carbon 4500\nlsd 7500\ncentre-diff 15000\nsuspension-sports 3000\nsuspension-height 4500\nsuspension-full 15000\nbrake-balance 10000\n"
    "tyre-comfort-hard 1200\ntyre-comfort-medium 1400\ntyre-comfort-soft 1600\ntyre-sports-hard 6000\ntyre-sports-medium 7000\ntyre-sports-soft 8000\ntyre-sports-super-soft 10000\n"
    "tyre-racing-hard 15000\ntyre-racing-medium 25000\ntyre-racing-soft 36000\ntyre-racing-super-soft 50000\nweight-1 5000\nweight-2 10000\nweight-3 20000\ncarbon-bonnet 5000\nlight-windows 3000\n"
    "wash 50\npaint-body 2000\npaint-wheels 2000\nwheels 3500\naero-front 8 500\naero-rear 7 500\naero-side 1 200\naero-wing 5 500\n";
inline constexpr uint32_t rims=0x5fbd8e4d,spoiler=0x8cb81681,colour_slot=0x45080836,finish_slot=0x1b060a0c,livery_slot=0x805d8f10,hood=0x659da09b;
inline constexpr uint64_t model=7;

inline void own(CarRecord& car,std::initializer_list<const char*> ids,bool fit=true) {
    for(const char* id:ids){const auto p=find_part(id);if(!p)continue;car.owned|=part_bit(*p);if(fit&&!motorsport::catalog[*p].grade)car.fitted|=part_bit(*p);}
}
inline std::vector<shop::Part> game_parts() {
    std::vector<shop::Part> out;
    const auto add=[&out](uint32_t slot,uint32_t item,const char* name,int price,bool sold=true){
        shop::Part p{};p.slot=slot;p.item=item;p.name=name;p.price=price;p.sold=sold;out.push_back(p);
    };
    add(spoiler,0x101,"ASP Spoiler",305);add(spoiler,0x102,"Aggressive Drag Wing",410);add(spoiler,0x103,"Aggressive Ducktail",290);
    add(spoiler,0x104,"Aggressive Top Mounted Wing",1410);add(spoiler,0x105,"Not sold",0,false);
    add(hood,0x201,"",185);add(hood,0x202,"",240);
    const char* makers[]{"Atomic","Cheetah","Deep","Retro","Split"};
    for(int i=0;i<60;++i){
        static std::vector<std::string> names;names.reserve(60);
        names.push_back(std::string(makers[i%5])+" "+std::to_string(5+i/5)+" Spoke Rims");
        add(rims,0x300u+uint32_t(i),names.back().c_str(),300+i*25);
    }
    const std::pair<const char*,int> finishes[]{{"Gloss",300},{"Smooth Gloss",375},{"Solid Matte",450},{"Solid Satin",525},{"Solid Metallic",725},
        {"Premium Metallic",800},{"Pearlescent",3700},{"Flip",4800},{"Brushed Metal",6700},{"Chrome",9900}};
    for(uint32_t i=0;i<10;++i){
        add(finish_slot,0x600u+i,finishes[i].first,finishes[i].second);
        out.back().children={0xa00u+i};out.back().finish=swatches::Finish{0x100u+i,swatches::Blend::soft,1.f,0.f};
    }
    // One the title sells but does not list by name.
    add(finish_slot,0x640,"",300);out.back().children={0xa40};
    // Each family: its category, a hue and how strong it is; every colour a
    // bundle of three paints.
    struct Family {uint32_t category;float hue,strength;int count;const char* name;};
    const Family families[]{{0x28929730,-1.f,0.7f,40,"Signature"},{0xbb4207ae,220.f,0.12f,13,"Coal"},{0xdffcc89e,210.f,0.08f,25,"Steel"},
        {0x5a041f5b,45.f,0.05f,5,"Snow"},{0x3ad345a6,2.f,0.9f,22,"Flame"},{0xec109d7b,215.f,0.8f,52,"Harbor"},{0x68ecc221,130.f,0.65f,39,"Moss"},
        {0x671af6a5,330.f,0.55f,18,"Rose"},{0xec4aa596,280.f,0.6f,8,"Plum"},{0x9380c1c3,25.f,0.95f,10,"Ember"},{0xc0629569,50.f,0.9f,13,"Lemon"},
        {0xf1b2d85b,28.f,0.6f,29,"Umber"},{0xc2f34da2,38.f,0.3f,16,"Sand"}};
    uint32_t item=0x400;
    for(const auto& f:families)for(int i=0;i<f.count;++i,++item){
        const float share=f.count>1?float(i)/float(f.count-1):0.5f,hue=f.hue<0.f?share*330.f:f.hue+(share-0.5f)*24.f+360.f;
        const bool dark=f.category==0xbb4207ae,light=f.category==0x5a041f5b;
        const float v=dark?0.03f+0.17f*share:light?0.86f+0.12f*share:0.22f+0.7f*(f.hue<0.f?0.9f:share);
        const auto wave=[&](float shift){
            const float t=std::fmod(hue+shift,360.f)/60.f,full=std::clamp(std::abs(t-3.f)-1.f,0.f,1.f);
            return uint32_t(255.f*v*(1.f-f.strength+f.strength*full));};
        shop::Part p{};p.slot=colour_slot;p.item=item;p.name=std::string(f.name)+" "+std::to_string(i+1);p.price=100;p.sold=p.coloured=true;p.category=f.category;
        p.paint=0xff000000u|wave(0.f)|(wave(240.f)<<8)|(wave(120.f)<<16);p.children={item+0x1000,item+0x2000,item+0x3000};out.push_back(std::move(p));
    }
    add(livery_slot,0x901,"Street Racer",1450);
    // Every car shop's common list sells them.
    for(auto& p:out)p.sellers=1ull<<11;
    return out;
}
inline ShopView sample() {
    ShopView v{};
    auto& g=v.garage;
    g.available=g.parked=true;g.model=model;g.systems=0x7ffu|kit_figures_bit|gt_auto_bit;
    g.prices=std::make_shared<const money::Prices>(*money::read_prices(price_text));
    g.balance={7620,90383};g.car_value=42500;
    own(g.car,{"ecu-sports","na-stage-2","air-racing","supercharger","suspension-full","gearbox-full","lsd","tyre-sports-soft","tyre-sports-hard","brake-balance","aero-front"});
    own(g.car,{"na-stage-1"},false);
    auto& sheet=g.car.sheets[0];
    sheet.tyres={6,6};sheet.suspension.custom=true;sheet.suspension.front.height=-10;sheet.suspension.front.spring=110;sheet.suspension.front.camber=-3;
    v.can_rev=true;v.shop="Vice Auto Customs";v.maker="Vapid";v.car="'70 Ganado";
    v.parts=std::make_shared<const std::vector<shop::Part>>(game_parts());
    g.fitted_items={{spoiler,0x103},{rims,0x304}};
    g.car.looks[rims]={0x304,0x1};g.car.paid.push_back({item_key(0x304),500});g.car.paid.push_back({item_key(0x302),350});
    v.figures.now=CarFigures{301.f,548.f,1560.f,62.7f,412.f};
    v.bars=Bars{{4.9f,5.5f,3.6f,4.5f,3.0f},{382,414}};
    auto& s=v.setup;
    s.tyres.available=s.tyres.parked=true;s.tyres.model=model;s.tyres.setup=sheet.tyres;s.tyres.owned=owned_grades(g.car);
    s.aero.available=s.aero.parked=true;s.aero.model=model;s.aero.front_part=true;
    s.suspension.available=s.suspension.parked=true;s.suspension.model=model;s.suspension.setup=sheet.suspension;s.suspension.own_lock_degrees=38.f;
    s.diff.available=s.diff.parked=s.diff.rear_driven=true;s.diff.model=model;
    s.centre.available=s.centre.parked=true;s.centre.model=model;
    s.gears.available=s.gears.parked=true;s.gears.model=model;s.gears.redline_rad=602.f;s.gears.wheel_radius=0.34f;
    s.gears.stock.count=6;s.gears.stock.first=1;s.gears.stock.final_drive=3.2f;s.gears.stock.ratios={-3.f,3.1f,2.0f,1.45f,1.12f,0.88f};
    s.brakes.available=s.brakes.parked=true;s.brakes.model=model;s.brakes.abs_wheels=s.brakes.wheels=4;
    s.engine.available=s.engine.parked=true;s.engine.model=model;
    s.weight.available=s.weight.parked=true;s.weight.model=model;
    s.aids.available=s.aids.parked=true;s.aids.model=model;
    return v;
}
// One of the sample's screens by name; false for a name there is not.
inline bool paint_page(std::string_view name,ui::Canvas& canvas) {
    auto v=sample();
    Screen s{};
    const char* title=name=="tab"||name=="part"||name=="confirm"?"Turbo":name=="setup"?"Suspension":name=="gears"?"Transmission":name=="paint"||name=="families"?"Respray":nullptr;
    if(!title)return false;
    s.tab=name=="setup"||name=="gears"?Tab::setup:name=="paint"||name=="families"?Tab::cosmetics:Tab::performance;
    if(name=="part"||name=="confirm"){v.figures.with=CarFigures{339.f,561.f,1560.f,65.4f,435.f};v.bars_with=Bars{{5.2f,5.9f,3.6f,4.5f,3.0f},{391,420}};}
    const auto c=make_catalog(v);
    const auto list=c.of(s.tab);
    for(size_t i=0;i<list.size();++i)if(c.sections[list[i]].title==title)s.rows[size_t(s.tab)]=int(i);
    const auto keys=[&](std::initializer_list<Action> all){for(const Action a:all)(void)step(s,a,c);};
    if(name!="tab")keys({Action::select});
    if(name=="part"||name=="confirm")keys({Action::up,Action::up,Action::up});
    if(name=="confirm")keys({Action::select});
    if(name=="setup")keys({Action::down});
    if(name=="gears")keys({Action::down,Action::down});
    if(name=="paint")keys({Action::down,Action::down,Action::select,Action::right,Action::down});
    paint(s,c,{},canvas);
    return true;
}
}

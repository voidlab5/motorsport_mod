#pragma once
// Everything the shop can show for one car: tabs, their sections and what is in
// each, with every item's price and state. Built from the garage, the title's
// parts for the car and the settings, whenever one of them changes. Plain data
// and rules; shop_screens.* walks and paints it. Order and names follow the
// title's own menu (docs/SHOP_MENU_TREE.md).
#include "car_facts.hpp"
#include "figures.hpp"
#include "shop_setup.hpp"
#include <memory>
#include <tuple>

namespace motorsport::shopui {
enum class Tab { pro_builds, cosmetics, bodywork, performance, wheels, interior, setup, service };
inline constexpr int tab_count=8;
inline constexpr std::array<const char*,tab_count> tab_names{
    "PRO BUILDS","COSMETICS","BODYWORK","PERFORMANCE","WHEELS","INTERIOR","SETUP","SERVICE"};
enum class Camera { overview, front, side, rear, plate, wheel, engine, inside, high, hood };
enum class Show { list, swatches };

// Where each of the title's part slots goes. Rows of one section are together;
// a group with no name lists its parts on the section's page itself.
enum class For : uint8_t { cars, bikes, both };
// The curated liveries are one slot and four places in the title's menu, told
// apart by the part's category.
enum class Split : uint8_t { none, bespoke, paint_jobs, wraps, willies };
inline constexpr Split split_of(uint32_t category) noexcept {
    switch(category){
    case 0xe9fa1b9e:return Split::wraps;
    case 0xd1418c5a:return Split::willies;
    case 0xd2eab0ed:case 0x033ff937:case 0x8601a913:case 0x34d2f3fc:case 0x8efbf1c2:case 0x164a5954:case 0x6c98d5bd:case 0x809e92be:return Split::paint_jobs;
    default:return Split::bespoke;
    }
}
struct Place {
    Tab tab;
    const char *section,*group;
    uint32_t slot;
    Camera camera;
    Show show{Show::list};
    For who{For::both};
    Split split{Split::none};
};
inline constexpr std::array places{
    Place{Tab::pro_builds,"Full Kits","",0x9bbfb64c,Camera::overview},
    Place{Tab::pro_builds,"Wheel Kits","",0x8a4a3454,Camera::wheel},
    Place{Tab::cosmetics,"Respray","Paint Type",gtauto::body_finish,Camera::overview,Show::swatches},
    Place{Tab::cosmetics,"Respray","",0x45080836,Camera::overview,Show::swatches},
    Place{Tab::cosmetics,"Paint Jobs","",0x805d8f10,Camera::overview,Show::list,For::both,Split::paint_jobs},
    Place{Tab::cosmetics,"Curated Wraps","",0x805d8f10,Camera::overview,Show::list,For::both,Split::wraps},
    Place{Tab::cosmetics,"Customizable Liveries","",0x46268fee,Camera::overview},
    Place{Tab::cosmetics,"Curated Liveries","",0x805d8f10,Camera::overview,Show::list,For::both,Split::bespoke},
    Place{Tab::cosmetics,"Willie's Creations","",0x805d8f10,Camera::overview,Show::list,For::both,Split::willies},
    Place{Tab::cosmetics,"Decals","Front Window",0xae6293fd,Camera::front},
    Place{Tab::cosmetics,"Decals","Sunstrip",0x6ae72f96,Camera::front},
    Place{Tab::cosmetics,"Decals","Rear Window",0x574ac2cd,Camera::rear},
    Place{Tab::cosmetics,"Underglow","Front",0x52b492a1,Camera::front},
    Place{Tab::cosmetics,"Underglow","Side",0xd0a6f538,Camera::side},
    Place{Tab::cosmetics,"Underglow","Back",0x15ceb2aa,Camera::rear},
    Place{Tab::cosmetics,"Plate Style","",0xa239ac32,Camera::plate},
    Place{Tab::cosmetics,"Plates","Plate Mount",0xe6190438,Camera::plate},
    Place{Tab::cosmetics,"Plates","Plate Position",0xefb569f5,Camera::plate},
    Place{Tab::bodywork,"Hood","Style",0x659da09b,Camera::hood},
    Place{Tab::bodywork,"Hood","Material",0xad04b881,Camera::hood},
    Place{Tab::bodywork,"Hood","Hood Catches",0x0796d948,Camera::hood},
    Place{Tab::bodywork,"Spoiler","Style",0x8cb81681,Camera::rear},
    Place{Tab::bodywork,"Spoiler","Material",0x1b5879f1,Camera::rear},
    Place{Tab::bodywork,"Front Bumper","Style",0xe7a4b1f5,Camera::front},
    Place{Tab::bodywork,"Front Bumper","Material",0x0c11ae5a,Camera::front},
    Place{Tab::bodywork,"Front Bumper","Canards",0xb32aea33,Camera::front},
    Place{Tab::bodywork,"Front Bumper","Splitters",0x473ddc0c,Camera::front},
    Place{Tab::bodywork,"Front Bumper","Bull Bars",0x7057084c,Camera::front},
    Place{Tab::bodywork,"Front Bumper","Skid Plate",0x731d1927,Camera::front},
    Place{Tab::bodywork,"Front Bumper","Tow Hook",0x2d2f5cab,Camera::front},
    Place{Tab::bodywork,"Rear Bumper","Style",0x8d48fd33,Camera::rear},
    Place{Tab::bodywork,"Rear Bumper","Material",0x18ec47fb,Camera::rear},
    Place{Tab::bodywork,"Rear Bumper","Diffuser",0xe646752c,Camera::rear},
    Place{Tab::bodywork,"Towing","",0x8d608ff1,Camera::rear},
    Place{Tab::bodywork,"Mirrors","Style",0x170c3d78,Camera::front},
    Place{Tab::bodywork,"Mirrors","Material",0x0d18aab9,Camera::front},
    Place{Tab::bodywork,"Windows","Window Tints",0x8fa5bfc6,Camera::side},
    Place{Tab::bodywork,"Rear Bed","Style",0x1c9dd6fe,Camera::rear},
    Place{Tab::bodywork,"Rear Bed","Spare Wheel",0x626a2997,Camera::rear},
    Place{Tab::bodywork,"Rear Bed","Material",0x315ddfc7,Camera::rear},
    Place{Tab::bodywork,"Rear Bed","Accessories",0x86795afc,Camera::rear},
    Place{Tab::bodywork,"Roof","Style",0xbc96a7e5,Camera::high},
    Place{Tab::bodywork,"Roof","Material",0x138dff3f,Camera::high},
    Place{Tab::bodywork,"Roof","Spoiler",0xbe7ef588,Camera::high},
    Place{Tab::bodywork,"Roof","Scoop",0xa44b452a,Camera::high},
    Place{Tab::bodywork,"Roof","Roof Attachments",0xff4fb4a6,Camera::high},
    Place{Tab::bodywork,"Roof","Accessories",0x707a6c65,Camera::high},
    Place{Tab::bodywork,"Trim","",0xd2d6addc,Camera::front},
    Place{Tab::bodywork,"Lights","Headlights",0xdba01671,Camera::front},
    Place{Tab::bodywork,"Lights","Tints",0x1ead7c99,Camera::front},
    Place{Tab::bodywork,"Lights","Front Lights",0x1e614435,Camera::front},
    Place{Tab::bodywork,"Lights","Fog Lights",0x4149e54f,Camera::front},
    Place{Tab::bodywork,"Lights","Roof Lights",0x253270ab,Camera::high},
    Place{Tab::bodywork,"Side Skirts","Style",0xa0e3ab7f,Camera::side},
    Place{Tab::bodywork,"Side Skirts","Skirt Splitter",0x5a4394ab,Camera::side},
    Place{Tab::bodywork,"Side Steps","",0x47f5fa25,Camera::side},
    Place{Tab::bodywork,"Exhaust","Style",0x80116e55,Camera::rear},
    Place{Tab::bodywork,"Exhaust","Material",0xa4148d12,Camera::rear},
    Place{Tab::bodywork,"Exhaust","Detail",0xa111027a,Camera::rear},
    Place{Tab::bodywork,"Snorkel","",0x661831ad,Camera::front},
    Place{Tab::bodywork,"Snorkel","Body",0xd3933991,Camera::front},
    Place{Tab::bodywork,"Accessories","Aerials",0xee6777a4,Camera::side},
    Place{Tab::bodywork,"Accessories","Spare Wheels",0xf55a8915,Camera::rear},
    Place{Tab::bodywork,"Accessories","Dangles",0x050257b2,Camera::rear},
    Place{Tab::bodywork,"Accessories","Curb Feelers",0x6a3db192,Camera::side},
    Place{Tab::bodywork,"Accessories","Wheelie Bar",0x2012e970,Camera::rear},
    Place{Tab::bodywork,"Accessories","Drag Chute",0x11e06ead,Camera::rear},
    Place{Tab::bodywork,"Accessories","Cargo",0xf225a922,Camera::rear},
    Place{Tab::bodywork,"Handguards","",0x5b2d3e8a,Camera::front},
    Place{Tab::bodywork,"Handlebars","",0xf28477ce,Camera::front},
    Place{Tab::bodywork,"Windshield","",0x06def7cd,Camera::front},
    Place{Tab::bodywork,"Front Fairing","",0x2c78798f,Camera::front},
    Place{Tab::bodywork,"Forks","Style",0x0b6be600,Camera::front},
    Place{Tab::bodywork,"Forks","Fork Material",0x1fa08033,Camera::front},
    Place{Tab::bodywork,"Mudguards","Front",0xf8b27977,Camera::front},
    Place{Tab::bodywork,"Mudguards","Rear",0x487b1907,Camera::rear},
    Place{Tab::bodywork,"Frame Materials","",0x58ebcb76,Camera::side,Show::list,For::bikes},
    Place{Tab::bodywork,"Gas Cap","",0x278dd8a3,Camera::high},
    Place{Tab::bodywork,"Engine Material","",0xf7ba2819,Camera::side},
    Place{Tab::bodywork,"Body Trim","",0x19b52ca7,Camera::side},
    Place{Tab::bodywork,"Sump Guards","",0x11480fe5,Camera::side},
    Place{Tab::bodywork,"Sissy Bar","",0x7bd41e6f,Camera::rear},
    Place{Tab::bodywork,"Nerf Guards","",0x4e618bce,Camera::side},
    Place{Tab::bodywork,"Rear Accessories","",0x983ba8fd,Camera::rear},
    Place{Tab::bodywork,"Rear Fairing","",0x54376a3c,Camera::rear},
    // The engine's and the transmission's own upgrades are not listed: their
    // effect is left out (native_pairs.hpp), and ours fit them.
    Place{Tab::performance,"Intake","Appearance",0xba5dedee,Camera::engine},
    Place{Tab::performance,"Exhaust","Flame Colours",0x2a1b3fe0,Camera::rear,Show::swatches},
    Place{Tab::performance,"Turbo","Appearance",0xda2aa669,Camera::engine},
    Place{Tab::performance,"Nitrous","Appearance",0xcf237743,Camera::engine},
    Place{Tab::performance,"Brakes","Appearance",0x814a6407,Camera::wheel},
    Place{Tab::wheels,"Tire Style","",0x90c4ff07,Camera::wheel},
    Place{Tab::wheels,"Decal","",0x1e262ed5,Camera::wheel},
    Place{Tab::wheels,"Rim Style","",0x5fbd8e4d,Camera::wheel},
    Place{Tab::wheels,"Rim Size","",0x39d5e253,Camera::side},
    Place{Tab::wheels,"Rim Colors","Layout",0x9377c44b,Camera::wheel},
    Place{Tab::wheels,"Rim Colors","Paint Type",gtauto::rim_finish,Camera::wheel,Show::swatches},
    Place{Tab::wheels,"Rim Colors","",0xe3bfb1ac,Camera::wheel,Show::swatches},
    Place{Tab::wheels,"Rim Colors","Details",0x58ebcb76,Camera::wheel,Show::list,For::cars},
    Place{Tab::wheels,"Calipers","",0x1713bfaf,Camera::wheel},
    Place{Tab::wheels,"Covers","",0xae729cc4,Camera::wheel},
    Place{Tab::wheels,"Sprocket","",0xf9cd9857,Camera::wheel},
    Place{Tab::interior,"Steering Wheel","",0x74d5e091,Camera::inside},
    Place{Tab::interior,"Shifter","",0x3997fad5,Camera::inside},
    Place{Tab::interior,"Seats","",0xf977af0d,Camera::inside},
    Place{Tab::interior,"Roll Cage","",0x75705483,Camera::inside},
    Place{Tab::interior,"Plaque","",0xa49e0f7d,Camera::inside},
    Place{Tab::interior,"Upholstery Layouts","",0x3957be3f,Camera::inside},
    Place{Tab::interior,"Upholstery Material","",0x07e6c5f6,Camera::inside},
    Place{Tab::interior,"Upholstery Color","",0x7e462aec,Camera::inside,Show::swatches},
    Place{Tab::interior,"Layout","",0x2e3acce1,Camera::inside},
    Place{Tab::interior,"Stitching","",0x25a87527,Camera::inside,Show::swatches},
    Place{Tab::interior,"Trim","",0xfee28844,Camera::inside}};
inline std::set<uint32_t> placed_slots() {
    std::set<uint32_t> out;
    for(const auto& p:places)out.insert(p.slot);
    return out;
}
// The slots the pages read beside their own: where a restore is fitted, and the
// trims that say what a bumper stands for.
inline std::set<uint32_t> restore_slots() {
    std::set<uint32_t> out{0x75939b79};
    for(const auto& restore:shop::restores)out.insert(restore.slot);
    return out;
}
// Where liveries and stickers go.
inline constexpr std::array<uint32_t,6> livery_slots{gtauto::curated_livery,gtauto::vinyl_livery,0xae6293fd,0x6ae72f96,0x574ac2cd,0x1e262ed5};
// The plain designs every car has, which are no livery.
inline constexpr bool plain_design(uint32_t item) noexcept {return item==0xfeb98e92||item==0x35755ab6;}
// The title's groups inside a section, in its menu's order.
struct PartGroup {uint32_t slot,category;const char* name;};
inline constexpr std::array part_groups{
    PartGroup{0x5fbd8e4d,0x06e8c766,"Alloy"},PartGroup{0x5fbd8e4d,0x28267d5e,"Disc"},PartGroup{0x5fbd8e4d,0xf3926255,"Spoked"},
    PartGroup{0x5fbd8e4d,0x066ada73,"Multispoke"},PartGroup{0x5fbd8e4d,0x4dae1ef2,"2 Piece"},PartGroup{0x5fbd8e4d,0x336b99a6,"Forged"},
    PartGroup{0x5fbd8e4d,0xff69e16c,"Snowflake"},PartGroup{0x5fbd8e4d,0xbf5f57f4,"Turbofan"},PartGroup{0x5fbd8e4d,0x88f449fd,"Stamped"},
    PartGroup{0x5fbd8e4d,0xd6ed0023,"Classic"},PartGroup{0x5fbd8e4d,0x724930e0,"Mag"},PartGroup{0x5fbd8e4d,0xe5735937,"Billet"},
    PartGroup{0x5fbd8e4d,0x25e3bff7,"Plain Spinner"},PartGroup{0x5fbd8e4d,0x55fe5a5b,"2 Wing Spinner"},PartGroup{0x5fbd8e4d,0x7186283c,"3 Wing Spinner"},
    PartGroup{0x5fbd8e4d,0x27688e83,"Heavy Duty"},PartGroup{0x5fbd8e4d,0x7dd0192b,"Beadlock"},PartGroup{0x5fbd8e4d,0x4419f529,"Gravel"},
    PartGroup{0x5fbd8e4d,0x27d0885c,"Custom"},
    PartGroup{0x90c4ff07,0x73108365,"Rally"},PartGroup{0x90c4ff07,0x04c75367,"Standard"},PartGroup{0x90c4ff07,0x92685d92,"Drag"},
    PartGroup{0x90c4ff07,0x45527998,"Drift"},PartGroup{0x90c4ff07,0x357af9ff,"Lowrider"},PartGroup{0x90c4ff07,0xb2498c2d,"Muscle"},
    PartGroup{0x90c4ff07,0x0cf0fefa,"Off-Road"},PartGroup{0x90c4ff07,0xaa32ab68,"Performance"},PartGroup{0x90c4ff07,0xa2bae778,"Sport"},
    PartGroup{0x90c4ff07,0x6a94cb15,"Vintage"},PartGroup{0x90c4ff07,0x72090e87,"Track"},PartGroup{0x90c4ff07,0x4c27357e,"All-Terrain"},
    PartGroup{0x90c4ff07,0x421d2881,"Extreme"},PartGroup{0x90c4ff07,0x773105ac,"Sand"},PartGroup{0x90c4ff07,0x2ed1cd39,"Paddle"},
    PartGroup{0x90c4ff07,0x51c34e72,"Racing"},PartGroup{0x90c4ff07,0x998c5181,"Racing"},PartGroup{0x90c4ff07,0x88612e9d,"Motorbike"},
    PartGroup{0x805d8f10,0xd2eab0ed,"Color"},PartGroup{0x805d8f10,0x033ff937,"Color"},PartGroup{0x805d8f10,0x8601a913,"Chrome"},
    PartGroup{0x805d8f10,0x34d2f3fc,"Gloss"},PartGroup{0x805d8f10,0x8efbf1c2,"Matte"},PartGroup{0x805d8f10,0x164a5954,"Metallic"},
    PartGroup{0x805d8f10,0x6c98d5bd,"Pattern"},PartGroup{0x805d8f10,0x809e92be,"Fade"},
    PartGroup{0xa239ac32,0xad9217d3,"Standard"},PartGroup{0xa239ac32,0x13820832,"Conspiracy"},PartGroup{0xa239ac32,0x89a2d8b9,"Service"},
    PartGroup{0xa239ac32,0xacb9fceb,"School"},PartGroup{0xa239ac32,0x09518f69,"Interests"},PartGroup{0xa239ac32,0x18aa404b,"Sport"},
    PartGroup{0xa239ac32,0x35950d56,"Wildlife"},
    PartGroup{0x07e6c5f6,0x25b56b5f,"Leather"},PartGroup{0x07e6c5f6,0x1a406ab4,"Cloth"},PartGroup{0x07e6c5f6,0xeacfec9c,"Suede"},
    PartGroup{0x07e6c5f6,0x5b584de2,"Velvet"},PartGroup{0x07e6c5f6,0x4674c4e0,"Velvet Flip"}};

// Our own sections: which of the reference's shop categories each holds.
struct OurSection {
    Tab tab;
    const char *title,*icon,*help;
    std::string_view first,second;
    Camera camera;
};
inline constexpr std::array our_sections{
    OurSection{Tab::performance,"Engine","perf_engine","Sports ECU and engine tuning.","Engine","",Camera::engine},
    OurSection{Tab::performance,"Intake","perf_intake","Air filters and intake manifold.","Intake","",Camera::engine},
    OurSection{Tab::performance,"Exhaust","perf_exhaust","Exhausts, manifold and catalytic converters. Looks are under Bodywork.","Exhaust","",Camera::rear},
    OurSection{Tab::performance,"Turbo","perf_turbo","Turbo kits by rev range, or a supercharger. One at a time.","Turbo","",Camera::engine},
    OurSection{Tab::performance,"Nitrous","perf_nitrous","Tanks by how long they last, and power additives.","Nitrous","Additives",Camera::engine},
    OurSection{Tab::performance,"Transmission","perf_transmission","Close ratios, or every gear yours to set.","Transmission","",Camera::side},
    OurSection{Tab::performance,"Drivetrain","perf_drivetrain","Clutch, flywheel, propeller shaft and differentials.","Drivetrain","",Camera::side},
    OurSection{Tab::performance,"Suspension","perf_suspension","Three kits: fixed, height-adjustable, fully customisable.","Suspension","",Camera::side},
    OurSection{Tab::performance,"Brakes","perf_brakes","Brakes sized to the tyres, with a balance you set.","Brakes","",Camera::wheel},
    OurSection{Tab::performance,"Weight","perf_weight","Weight reduction, carbon bonnet and lighter windows.","Body","",Camera::side},
    OurSection{Tab::performance,"Aero","perf_aero","Downforce, front and rear.","Aero","",Camera::side},
    OurSection{Tab::wheels,"Tyre Grade","set_tyres","The grip of the tyres. How they look is under Tire Style.","Tyres","",Camera::wheel}};

enum class Have { none, owned, fitted, came_with };
struct Item {
    enum class Kind { part, look, own_look, wash, repair, put_back, restore, strip };
    Kind kind{};
    // Ours: the place in the garage's catalog. The title's: its slot and hash.
    size_t part{};
    uint32_t slot{},item{};
    std::string name,help,icon;
    // What choosing it costs now, and what it costs new.
    int price{},list_price{};
    Have have{};
    // Why it cannot be had at all.
    std::string blocked;
    uint32_t colour{},category{};
    // With them the title's swatch: what a Flip turns to, and the finish.
    uint32_t second{};
    std::optional<swatches::Finish> finish;
    // A colour's own value, by which the rims' match the body's.
    std::optional<uint32_t> raw{};
    // What taking a look off again costs.
    int back{};
    // A restore its tab asks for before this can be bought: its price and part.
    int restore{};
    uint32_t restore_slot{},restore_item{};
    // To be read before saying yes.
    std::string note{};
    // What is taken off the car: liveries and stickers, or sprayed paint.
    std::vector<uint32_t> strip{};
    // A colour bought in another paint type than the car has: the type goes on
    // with it, and its price is in `price`.
    uint32_t extra_slot{},extra_item{};
    int extra_price{};
};
struct Group {
    std::string title;
    Show show{};
    Camera camera{};
    std::vector<Item> items;
};
struct Section {
    Tab tab{};
    std::string title,help,icon,summary;
    Camera camera{};
    Show show{};
    // The section's page: its own items, then a row for each group.
    std::vector<Item> items;
    std::vector<Group> groups;
    // Colour pages: which paint this is (0 the body's, 1 the rims'), the paint
    // type the colours are shown and sold in, and how many there are.
    int paint{-1},type{},types{};
    std::string type_name;
    // Setup: the settings it opens. Service: what choosing it does.
    std::optional<SetupGroup> setup;
    std::optional<Item> action;
};
// The title's five bars, out of 10, and its two ratings; asked of the title.
struct Bars {
    std::array<float,5> bar{};
    std::array<int,2> rating{};
    bool operator==(const Bars&) const noexcept=default;
};
inline constexpr std::array<const char*,5> bar_names{"SPEED","ACCELERATION","ASPHALT HANDLING","OFF-ROAD HANDLING","STRENGTH"};

// What the shop is told each tick.
struct ShopView {
    GarageView garage;
    SetupViews setup;
    std::string shop,maker,car;
    // What the shop is for, as its sign says.
    std::string specialty;
    // The rows of the title's own card for the car.
    facts::CarFacts facts;
    // The title's parts for this car, in the slots of `places`; null until read.
    std::shared_ptr<const std::vector<shop::Part>> parts;
    // Where each finish is in the picture made of them; null without it.
    std::shared_ptr<const swatches::Pictures> finishes;
    // Every part on the car: a colour is known only by the parts it fitted.
    std::set<uint32_t> on_car;
    // The kind of the title's shop the car is in; away from one, all is sold.
    std::optional<int> kind;
    // Why the shop will not have the car; empty when it will.
    std::string refused;
    // What was read with the parts, and the title's discounts that are on now.
    std::shared_ptr<const shop::Extras> extras;
    std::set<uint32_t> discounts;
    // The restores' slots that hold something worn.
    std::set<uint32_t> worn_slots;
    // The paint type picked for the body's colours and the rims'; -1 until one
    // is, and the pages then show the car's own.
    std::array<int,2> paint_type{-1,-1};
    // What the part being looked at took off the car and brought with it, as
    // slots.
    struct Tried {uint32_t item{};std::vector<uint32_t> removes,adds;bool operator==(const Tried&) const noexcept=default;};
    Tried tried;
    // What the title would charge for a repair now, and the worn parts in it.
    int repair{},worn{};
    bool bike{};
    // The manual gearbox: whether it can be switched on here, whether it is, and
    // the key that does it while driving.
    bool manual_available{},manual_on{};
    std::string manual_key{"F2"};
    // Opened away from a shop: only Setup.
    bool setup_only{};
    // The accelerator revs the engine: the car is held by the title's shop.
    bool can_rev{};
    // The title is still applying a change.
    bool busy{};
    FiguresPanel figures;
    std::optional<Bars> bars,bars_with;
};
struct Catalog {
    ShopView view;
    std::vector<Section> sections;
    // The tabs that have something, in order.
    std::vector<Tab> tabs;
    [[nodiscard]] std::vector<size_t> of(Tab tab) const {
        std::vector<size_t> out;
        for(size_t i=0;i<sections.size();++i)if(sections[i].tab==tab)out.push_back(i);
        return out;
    }
};

// The cars' names for the card: "<model hex> <maker>|<name>" a line, written by
// tools/shop_names.py. A line that makes no sense is left out.
inline constexpr size_t max_name_file=65536;
inline std::map<uint64_t,std::pair<std::string,std::string>> read_car_names(std::string_view text) {
    std::map<uint64_t,std::pair<std::string,std::string>> out;
    while(!text.empty()){
        auto line=money::detail::line_of(text);
        uint64_t model{};
        const auto key=money::detail::word_of(line);
        const auto bar=line.find('|');
        if(bar==std::string_view::npos||bar+1>=line.size()||!money::detail::number(key,model,16)||!model)continue;
        out[model]={std::string(line.substr(0,bar)),std::string(line.substr(bar+1))};
    }
    return out;
}

namespace detail {
// A price with the title's discounts that are on.
inline int discounted(int price,const std::vector<uint32_t>& rules,const ShopView& v) {
    if(!v.extras)return price;
    for(const uint32_t rule:rules){
        const auto factor=v.extras->discounts.find(rule);
        if(factor!=v.extras->discounts.end()&&v.discounts.count(rule))price=int(std::lround(double(price)*double(factor->second)));
    }
    return price;
}
// What taking a slot back to stock, or to nothing, costs.
inline int back_price(uint32_t slot,const ShopView& v) {
    if(!v.extras)return 0;
    const auto row=v.extras->stock.find(slot);
    return row==v.extras->stock.end()?0:discounted(row->second.price,row->second.rules,v);
}
inline const shop::Part* part_of(uint32_t item,const ShopView& v) {
    if(!v.parts||!item)return nullptr;
    for(const auto& p:*v.parts)if(p.item==item)return &p;
    return nullptr;
}
inline uint32_t on_slot(uint32_t slot,const ShopView& v) {
    const auto at=v.garage.fitted_items.find(slot);
    return at==v.garage.fitted_items.end()?0u:at->second;
}
// A livery or sticker on the car that no shop sells: once off, it is gone.
inline bool unique_on(uint32_t slot,const ShopView& v) {
    const auto* part=part_of(on_slot(slot,v),v);
    return part&&!plain_design(part->item)&&!shop::in_mod_shop(*part);
}
// What a slot's section is called.
inline std::string section_name(uint32_t slot) {
    for(const auto& p:places)if(p.slot==slot)return *p.group&&std::string_view(p.group)!="Style"&&std::string_view(p.group)!="Appearance"?
        std::string(p.section)+" "+p.group:std::string(p.section);
    return {};
}
inline Item part_item(size_t i,const ShopView& v) {
    const auto& p=motorsport::catalog[i];
    const auto& g=v.garage;
    Item out{};
    out.kind=Item::Kind::part;out.part=i;out.name=p.name;out.help=p.effect;
    out.have=part_on(g.car,i)?Have::fitted:(g.car.owned&part_bit(i))?Have::owned:Have::none;
    if(p.grade){
        out.icon=p.id.starts_with("tyre-comfort")?"tyre_comfort":p.id.starts_with("tyre-sports")?"tyre_sports":"tyre_racing";
    }
    if(out.have==Have::none){
        if(g.prices){
            if(const auto price=money::part_price(*g.prices,p.id,g.car_value))out.price=out.list_price=*price;
            else out.blocked="Not available: its price is missing";
        }
        if(g.no_parts)out.blocked="Cars only";
    }
    // It can always come off.
    if(p.four_wheel&&!g.four_wheel&&out.have!=Have::fitted)out.blocked="Four wheel drive cars only";
    return out;
}
inline uint32_t light(uint32_t c) noexcept {return (c&0xff)*3+(c>>8&0xff)*6+(c>>16&0xff);}
// The bundle of a slot that is on the car: what was bought, else of those whose
// parts are all on it the one that says most.
inline const shop::Part* bundle_on(uint32_t slot,const ShopView& v) {
    if(!v.parts)return nullptr;
    const auto look=v.garage.car.looks.find(slot);
    const shop::Part* out=nullptr;
    for(const auto& p:*v.parts){
        if(p.slot!=slot)continue;
        if(look!=v.garage.car.looks.end()){if(p.item==look->second.item)return &p;continue;}
        if(!p.children.empty()&&(!out||p.children.size()>out->children.size())&&
           std::all_of(p.children.begin(),p.children.end(),[&v](uint32_t c){return v.on_car.count(c)!=0;}))out=&p;
    }
    return out;
}
// A colour is shown in the finish the car has, and a finish on the car's colour.
struct Paint {uint32_t tint{},second{};std::optional<swatches::Finish> finish;};
inline Paint paint_of(uint32_t slot,const ShopView& v) {
    const bool body=slot==gtauto::body_colour||slot==gtauto::body_finish,rims=slot==gtauto::rim_colour||slot==gtauto::rim_finish;
    // A plain grey, for a colour that cannot be told.
    Paint out{0xff808080u,0xff404040u,{}};
    if(!v.parts||(!body&&!rims))return out;
    const uint32_t finishes=body?gtauto::body_finish:gtauto::rim_finish;
    if(const auto* colour=bundle_on(body?gtauto::body_colour:gtauto::rim_colour,v);colour&&colour->coloured){
        out.tint=colour->paint;out.second=colour->second;
    }else if(const auto own=v.garage.fitted_items.find(gtauto::first_paint);body&&own!=v.garage.fitted_items.end()){
        const auto at=std::find_if(v.parts->begin(),v.parts->end(),[&own](const shop::Part& p){return p.item==own->second;});
        if(at!=v.parts->end()&&at->coloured)out.tint=out.second=at->paint;
    }
    const auto* finish=bundle_on(finishes,v);
    // Gloss, the cheapest, where the car's own is none of those for sale.
    if(!finish||!finish->finish)for(const auto& p:*v.parts)
        if(p.slot==finishes&&p.finish&&!p.name.empty()&&(!finish||!finish->finish||p.price<finish->price))finish=&p;
    if(finish)out.finish=finish->finish;
    return out;
}
// The parts of one slot, the car's own first.
inline bool in_split(const Place& place,const shop::Part& p) noexcept {
    return place.split==Split::none||split_of(p.category)==place.split;
}
inline std::vector<Item> look_items(const Place& place,const ShopView& v) {
    std::vector<Item> out;
    if(!v.parts)return out;
    const auto& g=v.garage;
    const auto on=g.fitted_items.find(place.slot);
    const uint32_t fitted=on!=g.fitted_items.end()?on->second:0;
    const auto look=g.car.looks.find(place.slot);
    const bool ours=look!=g.car.looks.end();
    const auto* matched=bundle_on(place.slot,v);
    const bool named=std::any_of(v.parts->begin(),v.parts->end(),[&place](const shop::Part& p){return p.slot==place.slot&&!p.name.empty();});
    const uint32_t bundle=ours?look->second.item:matched?matched->item:0;
    const Paint paint=paint_of(place.slot,v);
    const bool finishes=place.slot==gtauto::body_finish||place.slot==gtauto::rim_finish;
    // The title gives several rim layouts one name.
    std::map<std::string,int> same;
    // A new colour uncovers itself (along_with).
    const bool uncovers=!gtauto::along_with(place.slot,{g.fitted_items.begin(),g.fitted_items.end()}).remove.empty();
    std::set<std::tuple<uint32_t,std::string,uint32_t>> seen;
    int nameless=0;
    const bool unique=std::find(livery_slots.begin(),livery_slots.end(),place.slot)!=livery_slots.end()?unique_on(place.slot,v):
        place.slot==gtauto::body_colour&&unique_on(gtauto::curated_livery,v);
    for(const auto& p:*v.parts){
        // Only what a mod shop sells, and the title would list.
        if(p.slot!=place.slot||!p.sold||!shop::in_mod_shop(p)||!in_split(place,p)||(v.kind&&!shop::sold_here(p,*v.kind)))continue;
        if(!gtauto::on_menu(p,named))continue;
        const bool here=fitted?fitted==p.item:bundle==p.item;
        const bool paid=has_paid(g.car,item_key(p.item));
        if(!p.shown&&!here&&!paid)continue;
        if(gtauto::in_families(p.slot)&&!here&&!seen.insert({p.category,p.name,p.paint}).second)continue;
        Item item{};
        item.kind=Item::Kind::look;item.slot=p.slot;item.item=p.item;item.name=gtauto::plain(p.name);
        item.colour=p.coloured?p.paint:0;item.category=p.category;item.second=p.second;item.finish=p.finish;item.raw=p.raw;
        if(finishes){item.colour=paint.tint;item.second=paint.second;}
        else if(paint.finish)item.finish=paint.finish;
        // Three parts are the colour; more bring a finish with it.
        if(place.slot==gtauto::body_colour&&p.children.size()>3)item.help="Brings a paint type of its own.";
        if(place.slot==0x9377c44b){
            if(item.name=="Color fill")item.help="The whole rim in the color.";
            else if(item.name.find("accent")!=std::string::npos)item.help="The color on the rim's accents.";
            if(const int n=++same[item.name];n>1)item.name+=" "+std::to_string(n);
        }
        item.list_price=discounted(p.price,p.rules,v);item.back=back_price(place.slot,v);
        item.have=here?(ours?Have::fitted:Have::came_with):paid?Have::owned:Have::none;
        if(uncovers&&!here)item.help="Takes off the livery that would cover it.";
        if(unique&&!here)item.note="Replaces a unique livery that can't be bought again";
        if(item.have==Have::none){
            item.price=item.list_price;
            if(!p.price)item.blocked="Not available: its price is missing";
            else if(p.locked){
                std::string goal;
                if(v.extras)if(const auto at=v.extras->goal_texts.find(shop::goal_of(p.key));at!=v.extras->goal_texts.end())goal=gtauto::plain(at->second);
                item.blocked="Locked: "+(goal.empty()?std::string("win races or stunts"):goal);
            }
        }
        if(item.name.empty())item.name=std::string(*place.group?place.group:place.section)+" "+std::to_string(++nameless);
        out.push_back(std::move(item));
    }
    if(out.empty())return out;
    std::stable_sort(out.begin(),out.end(),[](const Item& a,const Item& b){
        return a.list_price!=b.list_price?a.list_price<b.list_price:a.name<b.name;});
    Item own{};
    own.kind=Item::Kind::own_look;own.slot=place.slot;own.name="Stock";own.help="What the car came with.";
    own.have=ours?Have::owned:Have::fitted;
    // Going back is charged as the title's own row is.
    if(ours)own.price=back_price(place.slot,v);
    out.insert(out.begin(),std::move(own));
    return out;
}
// Too many to walk through: by the first word of the name, the rest together.
inline constexpr size_t most_rows=40;
inline std::vector<Group> by_first_word(std::vector<Item> items,Camera camera) {
    std::map<std::string,std::vector<Item>> words;
    for(size_t i=1;i<items.size();++i)words[items[i].name.substr(0,items[i].name.find(' '))].push_back(std::move(items[i]));
    std::vector<Group> out;
    Group rest{"Others",Show::list,camera,{}};
    for(auto& [word,list]:words){
        if(list.size()<3){for(auto& i:list)rest.items.push_back(std::move(i));continue;}
        out.push_back({word,Show::list,camera,std::move(list)});
    }
    if(!rest.items.empty())out.push_back(std::move(rest));
    return out;
}
// The title's colours by family, each from dark to light.
inline std::vector<Group> by_family(std::vector<Item> items,Camera camera) {
    std::vector<Group> out;
    for(const char* family:gtauto::family_order){
        Group g{family,Show::swatches,camera,{}};
        for(size_t i=1;i<items.size();++i)if(std::string_view(gtauto::family_name(items[i].category))==family)g.items.push_back(items[i]);
        std::stable_sort(g.items.begin(),g.items.end(),[](const Item& a,const Item& b){
            return light(a.colour)<light(b.colour);});
        if(!g.items.empty())out.push_back(std::move(g));
    }
    return out;
}
// The title's groups, where it has them for a slot and the parts say which;
// what belongs to none comes last. Empty when no part says.
inline std::vector<Group> by_part_group(uint32_t slot,const std::vector<Item>& items,Camera camera) {
    std::vector<Group> out;
    std::vector<char> placed(items.size(),0);
    for(const auto& known:part_groups){
        if(known.slot!=slot||std::any_of(out.begin(),out.end(),[&known](const Group& g){return g.title==known.name;}))continue;
        Group g{known.name,Show::list,camera,{}};
        for(size_t i=1;i<items.size();++i){
            const bool in=std::any_of(part_groups.begin(),part_groups.end(),[&](const PartGroup& other){
                return other.slot==slot&&other.category==items[i].category&&std::string_view(other.name)==known.name;});
            if(in){g.items.push_back(items[i]);placed[i]=1;}
        }
        if(!g.items.empty())out.push_back(std::move(g));
    }
    if(out.empty())return out;
    Group rest{"Others",Show::list,camera,{}};
    for(size_t i=1;i<items.size();++i)if(!placed[i])rest.items.push_back(items[i]);
    if(!rest.items.empty())out.push_back(std::move(rest));
    return out;
}
// The rims' colour that is the body's, to the value (f1_6fcd22).
inline std::optional<Item> match_body(const std::vector<Item>& rims,const ShopView& v) {
    const auto* body=part_of(on_slot(gtauto::first_paint,v),v);
    if(!body||!body->raw)return {};
    for(const auto& i:rims)if(i.kind==Item::Kind::look&&i.raw==body->raw){
        Item out=i;out.name="Match Body Color";out.help="The rims in the body's own color: "+i.name+".";
        return out;
    }
    return {};
}
inline void add_looks(Catalog& out,const ShopView& v,Tab tab) {
    for(const auto& place:places){
        if(place.tab!=tab||(place.who!=For::both&&(place.who==For::bikes)!=v.bike))continue;
        auto items=look_items(place,v);
        if(items.empty())continue;
        auto at=std::find_if(out.sections.begin(),out.sections.end(),[&](const Section& s){return s.tab==tab&&s.title==place.section;});
        if(at==out.sections.end()){
            Section s{};s.tab=tab;s.title=place.section;s.camera=place.camera;
            s.show=gtauto::in_families(place.slot)?Show::list:place.show;
            out.sections.push_back(std::move(s));at=out.sections.end()-1;
        }
        if(*place.group){at->groups.push_back({place.group,place.show,place.camera,std::move(items)});continue;}
        if(gtauto::in_families(place.slot)){
            items.front().name="Stock Color";
            at->items.push_back(items.front());
            if(place.slot==gtauto::rim_colour)if(auto match=match_body(items,v))at->items.push_back(std::move(*match));
            for(auto& family:by_family(std::move(items),place.camera))at->groups.push_back(std::move(family));
        }else if(auto grouped=by_part_group(place.slot,items,place.camera);!grouped.empty()){
            at->items.push_back(items.front());
            at->groups=std::move(grouped);
        }else if(items.size()>most_rows&&place.show==Show::list){
            at->items.push_back(items.front());
            at->groups=by_first_word(std::move(items),place.camera);
        }else at->items=std::move(items);
    }
}
// A part's name without what its section already says: "Fully Customisable".
inline std::string short_name(std::string name,std::string_view section) {
    for(const auto word:{section,std::string_view("Kit")}){
        const auto at=name.rfind(word);
        if(at!=std::string::npos&&at>1&&at+word.size()==name.size())name.resize(at-1);
    }
    return name;
}
inline void add_ours(Catalog& out,const ShopView& v,Tab tab) {
    for(const auto& ours:our_sections){
        if(ours.tab!=tab)continue;
        Section s{};s.tab=tab;s.title=ours.title;s.icon=ours.icon;s.help=ours.help;s.camera=ours.camera;
        for(const auto category:{ours.first,ours.second}){
            if(category.empty())continue;
            for(const size_t i:category_parts(category,v.garage.systems))s.items.push_back(part_item(i,v));
        }
        if(s.items.empty())continue;
        if(tab==Tab::wheels)
            // From the hardest to the softest, as they are stepped through in Setup.
            std::stable_sort(s.items.begin(),s.items.end(),[](const Item& a,const Item& b){
                const auto place=[](const Item& i){return std::find(tyre_order.begin(),tyre_order.end(),motorsport::catalog[i.part].grade);};
                return place(a)<place(b);});
        int fitted=0;const Item* one=nullptr;
        for(const auto& i:s.items)if(i.have==Have::fitted){++fitted;one=&i;}
        if(fitted==1)s.summary=short_name(one->name,s.title);
        else if(fitted)s.summary=std::to_string(fitted)+" fitted";
        out.sections.push_back(std::move(s));
    }
}
inline std::optional<shop::Area> area_of(Tab tab) noexcept {
    switch(tab){
    case Tab::bodywork:return shop::Area::bodywork;
    case Tab::interior:return shop::Area::interior;
    case Tab::wheels:return shop::Area::wheels;
    case Tab::performance:return shop::Area::performance;
    default:return {};
    }
}
// The part that restores a slot, on this car, and what it costs; nothing when
// it is not sold or nothing there is worn.
inline std::optional<std::pair<uint32_t,int>> restore_for(const shop::Restore& restore,const ShopView& v) {
    if(!v.worn_slots.count(restore.slot)||!v.parts||!v.extras)return {};
    const auto price=v.extras->restores.find(restore.slot);
    if(price==v.extras->restores.end())return {};
    for(const auto& p:*v.parts)if(p.slot==restore.slot&&p.key==restore.key)return std::pair{p.item,price->second};
    return {};
}
// Each tab's worn things, to be made new.
inline void add_restores(Catalog& out,const ShopView& v,Tab tab) {
    const auto area=area_of(tab);
    if(!area)return;
    Section s{};s.tab=tab;s.title="Restore";s.icon="svc_engine";s.help="Makes what is worn on the car new again.";s.camera=Camera::overview;
    for(const auto& restore:shop::restores){
        if(restore.area!=*area)continue;
        const auto found=restore_for(restore,v);
        if(!found)continue;
        Item i{};i.kind=Item::Kind::restore;i.name=restore.name;i.help=s.help;i.slot=restore.slot;i.item=found->first;i.price=i.list_price=found->second;
        s.items.push_back(std::move(i));
    }
    if(!s.items.empty())out.sections.push_back(std::move(s));
}
// A colour in a paint type, as the title sells them: the two prices together,
// the type going on with the colour.
inline Item painted(const Item& colour,const Item& type,bool picked) {
    Item out=colour;out.finish=type.finish;
    const auto on=[](const Item& i){return i.have==Have::fitted||i.have==Have::came_with;};
    if(on(type))return out;
    if(on(colour)){
        // The car's own colour is left as it is until a type is picked.
        if(!picked)return out;
        Item only=type;only.name=colour.name+", "+type.name;only.colour=colour.colour;only.second=colour.second;only.raw=colour.raw;
        only.category=colour.category;only.note=colour.note;
        return only;
    }
    out.name=colour.name+", "+type.name;
    out.extra_slot=type.slot;out.extra_item=type.item;out.extra_price=type.have==Have::owned?0:type.price;
    out.price=(colour.have==Have::owned?0:colour.price)+out.extra_price;out.list_price=colour.list_price+type.list_price;
    if(out.blocked.empty())out.blocked=type.blocked;
    return out;
}
// The colour pages in the paint type picked, or the car's own.
inline void add_paint(Catalog& out,const ShopView& v) {
    for(auto& section:out.sections){
        const auto types=std::find_if(section.groups.begin(),section.groups.end(),[](const Group& g){return g.title=="Paint Type";});
        if(types==section.groups.end())continue;
        const int paint=section.tab==Tab::cosmetics?0:1;
        // The group's first row is the car's own.
        const std::vector<Item> kinds(types->items.begin()+(types->items.empty()?0:1),types->items.end());
        if(kinds.empty())continue;
        const int count=int(kinds.size()),picked=v.paint_type[size_t(paint)];
        int at=picked;
        if(at<0||at>=count){
            at=0;
            for(int i=0;i<count;++i)if(kinds[size_t(i)].have==Have::fitted||kinds[size_t(i)].have==Have::came_with){at=i;break;}
        }
        section.paint=paint;section.type=at;section.types=count;section.type_name=kinds[size_t(at)].name;
        const auto each=[&](Item& i){
            if(i.kind==Item::Kind::look&&(i.slot==gtauto::body_colour||i.slot==gtauto::rim_colour))i=painted(i,kinds[size_t(at)],picked>=0);
        };
        for(auto& i:section.items)each(i);
        for(auto& g:section.groups)if(g.title!="Paint Type")for(auto& i:g.items)each(i);
    }
}
// What the shop asks of every purchase: a sound car first, a worn tab restored
// with it, and word of what a part takes off.
inline void apply_rules(Catalog& out,const ShopView& v) {
    const bool damaged=v.kind&&v.garage.prices&&v.repair>0;
    for(auto& section:out.sections){
        std::optional<std::pair<uint32_t,int>> forced;
        const shop::Restore* whole=nullptr;
        if(const auto area=area_of(section.tab))for(const auto& restore:shop::restores)
            if(restore.whole&&restore.area==*area)if(auto found=restore_for(restore,v)){forced=found;whole=&restore;}
        const auto each=[&](Item& i){
            const bool look=i.kind==Item::Kind::look||i.kind==Item::Kind::own_look;
            if(!look&&i.kind!=Item::Kind::part)return;
            if(i.have==Have::fitted||i.have==Have::came_with)return;
            if(damaged&&i.blocked.empty()){i.blocked="Repair the car first";return;}
            if(!look)return;
            if(forced&&i.price>0){
                i.restore=forced->second;i.restore_item=forced->first;i.restore_slot=whole->slot;
                i.note=std::string("Includes ")+whole->name+", "+money::text_of(forced->second);
            }
            if(i.item&&v.tried.item==i.item){
                std::string removes,adds;
                for(const auto& [slots,text]:{std::pair{&v.tried.removes,&removes},std::pair{&v.tried.adds,&adds}})
                    for(const uint32_t slot:*slots){
                        const auto name=section_name(slot);
                        if(name.empty()||text->find(name)!=std::string::npos)continue;
                        if(!text->empty())*text+=", ";
                        *text+=name;
                    }
                const auto say=[&i](const std::string& what){if(!i.note.empty())i.note+=". ";i.note+=what;};
                if(!removes.empty())say("Installing this will remove "+removes);
                if(!adds.empty())say("Comes with "+adds);
            }
        };
        if(auto& a=section.action;damaged&&a&&a->blocked.empty()&&(a->kind==Item::Kind::put_back||a->kind==Item::Kind::strip))
            a->blocked="Repair the car first";
        for(auto& i:section.items)each(i);
        for(auto& g:section.groups)for(auto& i:g.items)each(i);
    }
}
// Liveries and stickers off, and paint sprayed on at a Pay 'n' Spray.
template<class Add> void add_removals(const ShopView& v,Add&& add) {
    if(!v.parts||!v.extras)return;
    Item off{};off.kind=Item::Kind::strip;off.price=discounted(v.extras->none.price,v.extras->none.rules,v);
    bool unique=false;
    for(const uint32_t slot:livery_slots){
        const auto* part=part_of(on_slot(slot,v),v);
        if(!part||plain_design(part->item)||(part->name.empty()&&shop::in_mod_shop(*part)))continue;
        off.strip.push_back(part->item);unique|=!shop::in_mod_shop(*part);
    }
    if(off.strip.empty())off.blocked="Nothing on the car";
    if(unique)off.note="A unique livery can't be bought again if removed";
    add("Remove Livery & Stickers","svc_putback","Takes every livery, wrap and sticker off the car.",std::move(off));
    const auto* colour=bundle_on(gtauto::body_colour,v);
    if(!colour||shop::in_mod_shop(*colour)||!(colour->sellers&shop::spray_kind))return;
    Item spray{};spray.kind=Item::Kind::strip;spray.price=discounted(v.extras->finish.price,v.extras->finish.rules,v);
    for(const uint32_t child:colour->children)if(v.on_car.count(child))spray.strip.push_back(child);
    if(spray.strip.empty())return;
    add("Restore Paint Job","svc_wash","Takes off the Pay 'n' Spray paint.",std::move(spray));
}
inline void add_setup(Catalog& out,const ShopView& v) {
    for(int i=0;i<setup_groups;++i){
        const auto g=SetupGroup(i);
        if(!system_on(v.garage.systems,info(g).system)||(g==SetupGroup::centre&&!v.garage.four_wheel&&!group_open(g,v.garage.car)))continue;
        Section s{};s.tab=Tab::setup;s.title=info(g).title;s.icon=info(g).icon;s.help=info(g).help;s.camera=Camera::side;s.setup=g;
        out.sections.push_back(std::move(s));
    }
}
inline void add_service(Catalog& out,const ShopView& v) {
    const auto& g=v.garage;
    const auto add=[&out](const char* title,const char* icon,const std::string& help,Item item){
        Section s{};s.tab=Tab::service;s.title=title;s.icon=icon;s.help=help;s.camera=Camera::overview;
        item.name=title;item.help=help;s.action=std::move(item);
        out.sections.push_back(std::move(s));
    };
    // GT Auto's services come with its lists.
    if(g.systems&gt_auto_bit){
        Item fix{};fix.kind=Item::Kind::repair;
        fix.price=g.prices?v.repair:0;
        if(!g.body_hurt&&!g.engine_hurt&&!v.repair&&!v.worn)fix.blocked="Not damaged";
        std::string what=g.engine_hurt&&!g.body_hurt?"Restores the engine.":g.engine_hurt?"Restores the bodywork, glass and engine.":"Restores the bodywork and glass.";
        if(v.worn)what+=v.worn==1?" A worn part comes off.":" "+std::to_string(v.worn)+" worn parts come off.";
        // The title mends a scratch for nothing.
        const bool free=fix.blocked.empty()&&g.prices&&!v.repair;
        add("Repair","svc_engine",what,std::move(fix));
        if(free)out.sections.back().summary="Free";
        Item wash{};wash.kind=Item::Kind::wash;wash.price=g.prices?g.prices->wash:0;
        if(!g.dirty)wash.blocked="Clean";
        add("Car Wash","svc_wash","Takes off dirt, mud and water.",std::move(wash));
        Item back{};back.kind=Item::Kind::put_back;
        if(g.car.looks.empty())back.blocked="Nothing changed";
        for(const auto& [slot,look]:g.car.looks)back.price+=back_price(slot,v);
        add("Put It Back","svc_putback","The looks the car came with. What you bought stays yours.",std::move(back));
        add_removals(v,add);
    }
}
}
inline Catalog make_catalog(ShopView view) {
    Catalog out{};
    const auto& v=view;
    // A shop that will not have the car leaves only Setup.
    if(!v.refused.empty())view.setup_only=true;
    if(v.garage.available&&v.garage.model){
        if(!v.setup_only)for(const Tab tab:{Tab::pro_builds,Tab::cosmetics,Tab::bodywork,Tab::performance,Tab::wheels,Tab::interior}){
            // Ours first, so the title's looks join their sections.
            if(!v.bike)detail::add_ours(out,v,tab);
            detail::add_looks(out,v,tab);
            detail::add_restores(out,v,tab);
        }
        if(!v.bike)detail::add_setup(out,v);
        if(!v.setup_only)detail::add_service(out,v);
        detail::add_paint(out,v);
        detail::apply_rules(out,v);
    }
    for(int i=0;i<tab_count;++i)
        if(std::any_of(out.sections.begin(),out.sections.end(),[i](const Section& s){return s.tab==Tab(i);}))out.tabs.push_back(Tab(i));
    out.view=std::move(view);
    return out;
}

// The settings group a part of ours opens; nothing for a part with none.
inline std::optional<SetupGroup> opens_setup(const Item& item) noexcept {
    if(item.kind!=Item::Kind::part)return {};
    const auto& p=motorsport::catalog[item.part];
    if(p.id=="gearbox-close"||p.kit==int(SuspensionKind::sports))return {};
    switch(p.opens){
    case System::gears:return SetupGroup::gears;
    case System::differential:return SetupGroup::differential;
    case System::tyres:return SetupGroup::tyres;
    case System::brakes:return SetupGroup::brakes;
    case System::suspension:return SetupGroup::suspension;
    case System::aero:return SetupGroup::aero;
    case System::centre:return SetupGroup::centre;
    default:return {};
    }
}
// What the status line says of an item, and whether choosing it does anything.
struct Status {std::string text;bool bad{},can{};};
inline Status status_of(const Item& item,const ShopView& v) {
    const auto& g=v.garage;
    if(v.busy)return {"Changing the car...",false,false};
    if(!item.blocked.empty())return {item.blocked,true,false};
    if(!g.parked)return {"Park to change",true,false};
    switch(item.have){
    case Have::came_with:return {"Came with the car",false,false};
    case Have::fitted:return {"Fitted",false,false};
    case Have::owned:if(!item.price&&!item.restore)return {item.kind==Item::Kind::own_look?"":"Owned",false,true};break;
    default:break;
    }
    // The part and a restore are paid one after the other, each by the title's
    // rule.
    if(g.prices){
        auto left=g.balance;
        for(const int price:{item.price,item.restore}){
            const auto paid=money::shop_payment(left,price);
            if(!paid)return {money::from_bank(price)?"Not enough BuckMe funds":"Not enough cash",true,false};
            left.cash-=paid->cash;left.bank-=paid->bank;
        }
    }
    return {"",false,true};
}
// Taking it off: our part, or a look back to the car's own.
inline bool can_remove(const Item& item,const ShopView& v) noexcept {
    return !v.busy&&v.garage.parked&&item.have==Have::fitted&&(item.kind==Item::Kind::part||item.kind==Item::Kind::look);
}
}

#pragma once
// GT Auto: the services the reference game sells there, paired with the title's own parts
// (docs/REFERENCE_SHOP.md), and the list each offers for one car. Plain data and
// rules; the parts are read by shop_data.hpp and fitted by gt_auto_control.
#include "gt_auto_undo.hpp"
#include "money.hpp"
#include "shop_data.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace motorsport::gtauto {
// What the reference game charges it as.
enum class Kind { wash, repair, wheels, paint_wheels, paint_body, front, rear, side, wing };
inline constexpr uint32_t rim_colour=0xe3bfb1ac,upholstery_colour=0x7e462aec,roof_colour=0x1966440b,first_paint=0xfdb508cb,paint_part=0x6111a819,body_finish=0x1b060a0c,rim_finish=0x69916bd7;
struct Category {
    const char* name;
    Kind kind;
    // The title's part slot; 0 for washing and repair.
    uint32_t slot;
};
inline constexpr std::array<Category,17> categories{{
    {"Car Wash",Kind::wash,0},{"Repair",Kind::repair,0},
    {"Wheels",Kind::wheels,0x5fbd8e4d},{"Rim Size",Kind::wheels,0x39d5e253},
    {"Rim Colour",Kind::paint_wheels,rim_colour},{"Rim Paint Type",Kind::paint_wheels,0x69916bd7},
    {"Rim Colour Layout",Kind::paint_wheels,0x9377c44b},
    {"Paint",Kind::paint_body,body_colour},{"Paint Type",Kind::paint_body,0x1b060a0c},
    {"Front Bumper",Kind::front,0xe7a4b1f5},{"Front Splitter",Kind::front,0x473ddc0c},
    {"Rear Bumper",Kind::rear,0x8d48fd33},{"Diffuser",Kind::rear,0xe646752c},
    {"Side Skirts",Kind::side,0x5a4394ab},{"Skirt Trim",Kind::side,0xa0e3ab7f},{"Side Steps",Kind::side,0x47f5fa25},
    {"Spoiler",Kind::wing,0x8cb81681}}};
// GT Auto's own page charges by what is damaged. The new shop charges what the
// title's shops do, below.
inline constexpr int repair_bodywork=200,repair_engine=200;
// How damaged the title says a car is.
struct Damage {
    float engine{},body{},parts{};
    bool windows{};
};
// The title's price for a repair (f1_7749e1 and f1_7e8e3a, docs/SHOP_CODE.md):
// by the damage and the square root of the car's price, 1,000 for a car that
// has none, with 125 for each worn part it takes off. 25 or less is free.
inline int repair_price(const Damage& damage,int car_value,int worn) noexcept {
    const float hurt=(damage.engine*1.5f+damage.body+damage.parts*5.f+(damage.windows?0.2f:0.f))/0.77f;
    if(!std::isfinite(hurt)||worn<0)return 0;
    float price=std::sqrt(float(car_value>0?car_value:1000))*std::max(hurt,0.f);
    const float extra=125.f*float(worn);
    if(price<2.f*extra)price=extra+price/2.f;
    const int whole=int(std::min(std::ceil(price),20000.f));
    return whole<=25?0:whole/5*5;
}
inline std::set<uint32_t> part_slots() {
    std::set<uint32_t> out;
    for(const auto& c:categories)if(c.slot)out.insert(c.slot);
    // The car keeps no colour, only the parts of one: what it came with is in
    // the first, what is bought in the second.
    out.insert(first_paint);out.insert(paint_part);
    return out;
}
// What one change in a category costs; the repair's price goes by the damage.
inline int price_of(const money::Prices& prices,Kind kind,int car_value) noexcept {
    switch(kind){
    case Kind::wash: return prices.wash;
    case Kind::wheels: return prices.wheels;
    case Kind::paint_wheels: return prices.paint_wheels;
    case Kind::paint_body: return prices.paint_body;
    case Kind::front: return money::share_price(prices.front,car_value);
    case Kind::rear: return money::share_price(prices.rear,car_value);
    case Kind::side: return money::share_price(prices.side,car_value);
    case Kind::wing: return money::share_price(prices.wing,car_value);
    default: return 0;
    }
}
// A plain name from a colour's value, for one whose own name is not loaded.
inline std::string colour_name(uint32_t rgba) {
    const int r=int(rgba&0xff),g=int((rgba>>8)&0xff),b=int((rgba>>16)&0xff);
    const int high=std::max({r,g,b}),low=std::min({r,g,b}),mid=(high+low)/2;
    const char* hue="Grey";
    if(high-low<=24){
        hue=mid<40?"Black":mid<95?"Dark Grey":mid<160?"Grey":mid<215?"Silver":"White";
    }else{
        const float span=float(high-low);
        float angle=high==r?float(g-b)/span:high==g?2.f+float(b-r)/span:4.f+float(r-g)/span;
        angle*=60.f;if(angle<0.f)angle+=360.f;
        const bool brown=angle<45.f&&angle>=12.f&&mid<90;
        hue=brown?"Brown":angle<12.f?"Red":angle<40.f?"Orange":angle<68.f?"Yellow":angle<165.f?"Green":
            angle<200.f?"Teal":angle<255.f?"Blue":angle<290.f?"Purple":angle<345.f?"Pink":"Red";
    }
    const char* tone="";
    if(high-low>24)tone=mid<55?"Deep ":mid<100?"Dark ":mid>185?"Light ":"";
    char code[8];
    static constexpr char digits[]="0123456789ABCDEF";
    const int parts[3]{r,g,b};
    for(int i=0;i<3;++i){code[i*2]=digits[parts[i]>>4];code[i*2+1]=digits[parts[i]&15];}
    code[6]=0;
    return std::string(tone)+hue+" #"+code;
}
struct Choice {
    uint32_t item{};
    std::string name;
};
struct Shelf {
    size_t category{};
    std::vector<Choice> choices;
};
// What GT Auto offers one car.
struct Offer {
    uint64_t model{};
    uint32_t kit{};
    // Washing and repair first, then the categories the car has choices in.
    std::vector<Shelf> shelves;
    // No part's name could be read: the title's text is not loaded yet.
    bool unnamed{};
};
// The title's names carry markup such as ~case_lower~, and the panel draws
// plain ASCII only.
inline std::string plain(std::string_view text) {
    std::string out;
    bool tag=false;
    for(const char c:text){
        if(c=='~'){tag=!tag;continue;}
        if(!tag&&c>=' '&&c<127)out+=c;
    }
    return out;
}
// The colours have hundreds each, in families: the title's menu groups them by
// their category (research/shop/scripts/menu_tree.txt), in this order.
inline bool in_families(uint32_t slot) noexcept {return slot==body_colour||slot==rim_colour||slot==upholstery_colour;}
inline constexpr std::array<const char*,17> family_order{"Recommended","Premium","Basic","Black","Gray","White","Red","Blue","Green",
    "Pink","Purple","Orange","Yellow","Brown","Beige","Cream","Others"};
inline const char* family_name(uint32_t category) noexcept {
    switch(category){
    case 0x28929730:return "Recommended";
    case 0xb259621f:return "Premium";
    case 0xd6408f9e:return "Basic";
    case 0xbb4207ae:case 0x5c30bf7a:case 0xddc60f41:return "Black";
    case 0xdffcc89e:case 0x9ab1f56b:case 0x55ca42e4:case 0xb441535b:return "Gray";
    case 0x5a041f5b:case 0x81eee6db:case 0xa708a922:return "White";
    case 0x3ad345a6:case 0x56401001:case 0x8b692fb0:return "Red";
    case 0xec109d7b:case 0xd2c5ee5a:case 0xffcdc78b:return "Blue";
    case 0x68ecc221:case 0x3e711800:case 0x02d8d6bd:return "Green";
    case 0x671af6a5:case 0xc659cf48:case 0x24f64e5b:return "Pink";
    case 0xec4aa596:case 0x03ad00a0:case 0xa47964a7:return "Purple";
    case 0x9380c1c3:case 0x750272f3:case 0x07110fa0:return "Orange";
    case 0xc0629569:case 0x0fe3cee3:case 0xb83bad62:return "Yellow";
    case 0xf1b2d85b:case 0x8fbf53b1:case 0xbc83e783:return "Brown";
    case 0xc2f34da2:case 0xd8135d2f:case 0x2390733e:return "Beige";
    case 0x0cd806df:return "Cream";
    default:return "Others";
    }
}
// Whether the title's menu lists a bundle: one without a name is not, unless
// nothing in its slot has one, as while the text is loading.
inline bool on_menu(const shop::Part& p,bool slot_named) noexcept {return p.children.empty()||!p.name.empty()||!slot_named;}
// Only what the title itself sells. Its colours come by family.
inline Offer make_offer(uint64_t model,uint32_t kit,std::vector<shop::Part> parts) {
    Offer out{model,kit,{},false};
    bool named=false,listed=false;
    for(size_t c=0;c<categories.size();++c){
        const auto& category=categories[c];
        Shelf shelf{c,{}};
        if(!category.slot){out.shelves.push_back(std::move(shelf));continue;}
        std::vector<std::pair<uint32_t,const shop::Part*>> found;
        for(const auto& part:parts)
            if(part.slot==category.slot&&part.sold)found.push_back({part.item,&part});
        if(found.empty())continue;
        const bool slot_named=std::any_of(found.begin(),found.end(),[](const auto& p){return !p.second->name.empty();});
        const bool families=in_families(category.slot);
        std::set<std::string> colours;
        std::vector<Choice> nameless;
        for(const auto& [item,part]:found){
            if(!on_menu(*part,slot_named))continue;
            if(families&&!part->name.empty()){
                const auto name=std::string(family_name(part->category))+": "+plain(part->name);
                if(colours.insert(name).second)shelf.choices.push_back({item,name});
                listed=named=true;
            }else{
                listed=true;
                const auto name=plain(part->name);
                if(name.empty())nameless.push_back({item,{}});
                else {shelf.choices.push_back({item,name});named=true;}
            }
        }
        const auto place=[families](const Choice& c){
            return families?std::find_if(family_order.begin(),family_order.end(),[&c](std::string_view f){return c.name.starts_with(f);})-family_order.begin():0;
        };
        std::sort(shelf.choices.begin(),shelf.choices.end(),[&place](const Choice& a,const Choice& b){
            const auto x=place(a),y=place(b);
            return x!=y?x<y:a.name!=b.name?a.name<b.name:a.item<b.item;});
        // The title sells some parts it gives no name; they come last.
        std::sort(nameless.begin(),nameless.end(),[](const Choice& a,const Choice& b){return a.item<b.item;});
        for(size_t i=0;i<nameless.size();++i)shelf.choices.push_back({nameless[i].item,"Unnamed "+std::to_string(i+1)});
        out.shelves.push_back(std::move(shelf));
    }
    out.unnamed=listed&&!named;
    return out;
}
}

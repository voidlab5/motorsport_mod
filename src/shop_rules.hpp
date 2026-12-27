#pragma once
// What the title's mod shops are and the few tables of theirs that are not read
// from memory: where each shop stands, the price rows of its menu, its restores
// and what each locked part waits for. Ids and positions only; found as
// docs/SHOP_MAP.md says.
#include <array>
#include <cstdint>
#include <utility>

namespace motorsport::shop {
struct Place14 {
    const char *name,*specialty;
    int kind;
    float x,y;
    bool bikes;
};
inline constexpr std::array<Place14,14> mod_shops{{
    {"Vice Auto Customs","Tuner",10,-1612.f,398.f,false},{"Euroform Automotive","Luxury",2,-1158.f,-138.f,false},
    {"Capri Classic","Muscle",5,-6640.f,-134.f,false},{"Stockyard Speedshop","Hot Rods",3,-250.f,1950.f,false},
    {"Lowballers Customs","Lowriders",4,-2243.f,302.f,false},{"Coastal Auto Care","Vintage",9,-3093.f,-6608.f,false},
    {"Whisler Motorsport","Racing",7,-6417.f,2586.f,false},{"Wasteland Off-Road","Off-Road",6,-6306.f,4216.f,false},
    {"Vice Vinyl","Wraps and Liveries",40,-397.f,1687.f,false},{"Rideout Customs","Donks",0,-863.f,962.f,false},
    {"One-Eyed Willie's","Hand-Painted",41,-1850.f,5649.f,false},{"Ledford Motorcycle Workshop","Choppers",12,-5518.f,6949.f,true},
    {"Dirt Merchants","Dirt Bikes",13,-6403.f,2788.f,true},{"Two Wheel Fury","Sports Bikes",14,-2068.f,-2103.f,true}}};
// How close to a shop's place on the map counts as being in it, in metres.
inline constexpr float shop_reach=40.f;
// The shop at a position; null away from all of them.
inline const Place14* shop_at(float x,float y) noexcept {
    for(const auto& s:mod_shops)if((s.x-x)*(s.x-x)+(s.y-y)*(s.y-y)<shop_reach*shop_reach)return &s;
    return nullptr;
}
// The kinds a mod shop can be, and the two common lists. A part with none of
// these among its sellers is in no mod shop.
inline constexpr uint64_t mod_shop_kinds=[]{
    uint64_t out=0;
    for(const int k:{0,2,3,4,5,6,7,9,10,11,12,13,14,16,40,41})out|=uint64_t{1}<<k;
    return out;
}();
inline constexpr uint64_t spray_kind=uint64_t{1}<<38;
// A vehicle suits the kinds its kit is marked with.
inline const char* specialty_of(int kind) noexcept {
    for(const auto& s:mod_shops)if(s.kind==kind)return s.specialty;
    return nullptr;
}

// The row of the title's menu that takes a slot back to stock, or to nothing:
// (slot, the row's price key). Its price is the row's own.
inline constexpr std::array<std::pair<uint32_t,uint32_t>,72> stock_rows{{
    {0x03bc4fb4,0x14a41567}, {0x050257b2,0x8b16ff0d}, {0x06def7cd,0x03599c84}, {0x0796d948,0x8b16ff0d},
    {0x0b6be600,0x8520a37d}, {0x11480fe5,0xe27bb947}, {0x11e06ead,0x8b16ff0d}, {0x1324c9da,0xbdc9481a},
    {0x15ceb2aa,0xf0f9dc27}, {0x170c3d78,0x9919d7e9}, {0x1c9dd6fe,0x16b8dff6}, {0x1e262ed5,0x3438cbe8},
    {0x1e614435,0x8b16ff0d}, {0x2012e970,0x8b16ff0d}, {0x253270ab,0x8b16ff0d}, {0x278dd8a3,0x8aafda95},
    {0x2a1b3fe0,0x5c5aeac4}, {0x2c78798f,0x8b16ff0d}, {0x2d2f5cab,0x8b16ff0d}, {0x3997fad5,0x58e1c15d},
    {0x4149e54f,0x8b16ff0d}, {0x47f5fa25,0x1e22ca2c}, {0x487b1907,0xd7630774}, {0x4e618bce,0x8b16ff0d},
    {0x52b492a1,0xf0f9dc27}, {0x54376a3c,0x8b16ff0d}, {0x574ac2cd,0x3438cbe8}, {0x5a4394ab,0xf650b39e},
    {0x5b2d3e8a,0x8b16ff0d}, {0x626a2997,0x8b16ff0d}, {0x659da09b,0xcbd4da26}, {0x661831ad,0x8b16ff0d},
    {0x6a3db192,0x8b16ff0d}, {0x6ae72f96,0x3438cbe8}, {0x7057084c,0x8b16ff0d}, {0x707a6c65,0x8b16ff0d},
    {0x731d1927,0x8b16ff0d}, {0x74d5e091,0x68381150}, {0x75705483,0x8b16ff0d}, {0x7bd41e6f,0x8b16ff0d},
    {0x80116e55,0x7566e519}, {0x814a6407,0x999e7300}, {0x86795afc,0x8b16ff0d}, {0x8a4a3454,0x698c1f45},
    {0x8cb81681,0xec82e09c}, {0x8d48fd33,0x5d7a4223}, {0x8d608ff1,0x8b16ff0d}, {0x8fa5bfc6,0x83d5b05a},
    {0x983ba8fd,0xbc7aa395}, {0xa0e3ab7f,0xf650b39e}, {0xa44b452a,0x2cac18b5}, {0xa49e0f7d,0x8b16ff0d},
    {0xae6293fd,0x3438cbe8}, {0xae729cc4,0x8b16ff0d}, {0xb32aea33,0x8b16ff0d}, {0xba5dedee,0x373f1533},
    {0xbc96a7e5,0x4bc297a5}, {0xbe7ef588,0x8b16ff0d}, {0xd0a6f538,0xf0f9dc27}, {0xd2d6addc,0xb3307883},
    {0xda2aa669,0x05932fb6}, {0xdba01671,0xfe5b0ed2}, {0xe646752c,0x8b16ff0d}, {0xe7a4b1f5,0xa2648dbe},
    {0xee6777a4,0x11635890}, {0xf28477ce,0x3d873bc6}, {0xf55a8915,0x8b16ff0d}, {0xf8b27977,0xd7630774},
    {0xf977af0d,0xa65cf78f}, {0xf9cd9857,0x314879b7}, {0xfee28844,0xb3307883}, {0xff4fb4a6,0x8b16ff0d}}};
inline constexpr uint32_t stock_row(uint32_t slot) noexcept {
    for(const auto& [at,key]:stock_rows)if(at==slot)return key;
    return 0;
}
// Taking one livery or sticker off is priced as the title's "None" row.
inline constexpr uint32_t none_row=0x8b16ff0d;
// Taking Pay 'n' Spray paint off is priced as restoring the finish.
inline constexpr uint32_t restore_finish_row=0x7f6e2856;

// The title's restores: each is a part of its own slot, fitted to make what is
// worn there new again (f1_19af43, f1_5494de).
enum class Area { bodywork, interior, wheels, performance };
struct Restore {
    uint32_t slot,key;
    const char* name;
    Area area;
    // The one its tab asks for before anything else can be bought there.
    bool whole;
};
inline constexpr std::array<Restore,17> restores{{
    {0xfde34ad2,0x7521f812,"Restore Bodywork",Area::bodywork,true},{0xc4b2fb37,0x2d2b039b,"Restore Hood",Area::bodywork,false},
    {0x76cb71b7,0xe7651026,"Restore Front Bumper",Area::bodywork,false},{0xa308ca35,0x78e15eea,"Restore Rear Bumper",Area::bodywork,false},
    {0x8a121327,0x7b14686a,"Restore Doors",Area::bodywork,false},{0x8dc31efa,0xa36ec746,"Restore Roof",Area::bodywork,false},
    {0xfca9414c,0x1a834702,"Restore Trunk",Area::bodywork,false},{0xd8e5283b,0x5d323bbc,"Restore Wings",Area::bodywork,false},
    {0x5016c2c5,0xe6bae456,"Restore Skirts",Area::bodywork,false},{0x4ad94f0d,0x2b5f6c55,"Restore Trim",Area::bodywork,false},
    {0x3715e740,0x2c2e0f77,"Restore Grill",Area::bodywork,false},{0x082beb2b,0xf6d8fc32,"Restore Exhaust",Area::bodywork,false},
    {0x542b6530,0xd43ad209,"Restore Interior",Area::interior,true},{0x369585aa,0x9b13bceb,"Restore Wheels",Area::wheels,true},
    {0x2c29ea96,0x7e417c7c,"Restore Tires",Area::wheels,false},{0xba158183,0x83cab5f0,"Restore Engine Bay",Area::performance,true},
    {0x2a69584d,0xf976a238,"Restore Engine",Area::performance,false}}};

// The locked parts (price key) and the label of the goal each waits for
// (f1_62d507).
inline constexpr std::array<std::pair<uint32_t,uint32_t>,52> goals{{
    {0x014a16f1,0x828dd041}, {0x04a698bf,0x828dd041}, {0x0656b16a,0x828dd041}, {0x0df55686,0x828dd041},
    {0x11f9f537,0x096302b8}, {0x1357bca8,0xcb6d845b}, {0x197e072a,0xcd377bcd}, {0x1a07a6e1,0x700f6231},
    {0x1d860200,0x3bc81769}, {0x21d08936,0x828dd041}, {0x28c03920,0x991f54e0}, {0x3c01fc05,0x846f6e68},
    {0x42b7407e,0x828dd041}, {0x491594e7,0x828dd041}, {0x492c8380,0x5fdc85b1}, {0x4e1fe40b,0x828dd041},
    {0x524e3f96,0x4231c26b}, {0x57df0168,0x828dd041}, {0x58cb417a,0x828dd041}, {0x59d0f97f,0x828dd041},
    {0x5fd19d8e,0xe1a78228}, {0x620d14e8,0xb68143f8}, {0x6652b187,0xc138aadc}, {0x6955cc0c,0x5fdc85b1},
    {0x72e8e620,0xc40e37da}, {0x7488c6fc,0xe1a78228}, {0x76f3d24b,0x828dd041}, {0x85845214,0x828dd041},
    {0x912bea08,0xedcb68f8}, {0x936332f8,0x828dd041}, {0x954f4555,0x828dd041}, {0x9d8a2e73,0xec191fb7},
    {0xaa6b979b,0xfddccacf}, {0xac463720,0xe5b24f22}, {0xad79cc74,0x828dd041}, {0xb384b3f9,0xd1d1f432},
    {0xb688940e,0x828dd041}, {0xb99ff5e0,0x828dd041}, {0xba7353ea,0x874b51fc}, {0xbc236ab7,0x8bc95ae8},
    {0xbca615d0,0xab0beba7}, {0xc07d2ca4,0xb68143f8}, {0xc41af4b6,0x85637714}, {0xc4e8af8f,0x828dd041},
    {0xcbb3299d,0x88310279}, {0xd085b395,0x2bc3e6ef}, {0xd5321f35,0x5fdc85b1}, {0xe4c78d56,0x828dd041},
    {0xecb0aaa5,0x919496ed}, {0xf106bb58,0x828dd041}, {0xf17101b3,0xcd8f3f11}, {0xfb670fa9,0x828dd041}}};
inline constexpr uint32_t goal_of(uint32_t key) noexcept {
    for(const auto& [at,label]:goals)if(at==key)return label;
    return 0;
}

// The title's discounts that reach parts (ITEMDATABASE price modifiers). One is
// on only in one shop: the key that shop gives the title when it asks.
inline constexpr uint32_t livery_discount=0x475b9dfc,livery_discount_shop=0x67237dcb;
}

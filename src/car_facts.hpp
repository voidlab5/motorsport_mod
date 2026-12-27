#pragma once
// The rows of the title's card for the car (f1_156e38), by the title's rules:
// its class, its era, its seats and the state of its body.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <utility>

namespace motorsport::facts {
// What the card says of a car. An empty string or no seats is not shown.
struct CarFacts {
    std::string type,era,condition;
    int seats{};
};
// The class named by the first of the car's tags that is one (f1_4235a). A
// class's tag is the label of its name.
inline const char* class_name(uint32_t tag) noexcept {
    static constexpr std::pair<uint32_t,const char*> names[]{
        {0x0504ac68,"Pickup"},{0x0c5ed8de,"Quad Bike"},{0x0ec93b76,"Powerboat"},{0x1a96abfe,"Off-Road"},{0x1eca823c,"Superbike"},
        {0x2571215b,"Sport Classic"},{0x274d14f6,"Misc"},{0x2a117b00,"Van"},{0x2b2e7451,"Bicycle"},{0x380aeaa6,"Truck"},{0x389a1d6a,"SUV"},
        {0x42baa594,"Speedboat"},{0x503898da,"Yacht"},{0x586d7d8e,"Sport"},{0x58d5a45b,"Jet"},{0x5ba9602c,"Dirtbike"},{0x5c1a0ce8,"Sedan"},
        {0x683c8f2e,"Riverboat"},{0x6999a47c,"Military"},{0x71951a8c,"Super"},{0x772201b8,"Transport"},{0x79d9f935,"Coupe"},
        {0x7b447dd1,"Helicopter"},{0x9fc0dcc8,"Workboat"},{0xb144d462,"Plane"},{0xb7b874f9,"Industrial"},{0xd0bbc886,"Scooter"},
        {0xdb3f6097,"Chopper"},{0xe6444fbb,"Muscle"},{0xe6de6b0e,"Emergency"},{0xf02ad8ab,"Utility"},{0xf33c44ac,"Personal Watercraft"},
        {0xf441a965,"Sportsbike"}};
    for(const auto& [of,name]:names)if(of==tag)return name;
    return nullptr;
}
// "2000s Modern": the decade of the model's year, then its market's segment.
inline std::string era(int year,uint32_t segment) {
    const char* name=segment==0x97d12f8f?"Classic":segment==0x07ba1386?"Modern":segment==0x139b2589?"Vintage":
        segment==0x3199c528?"Current":segment==0x6de9287d?"Antique":nullptr;
    std::string out=year>0?std::to_string(year/10)+"0s":std::string{};
    if(name)out+=(out.empty()?"":" ")+std::string(name);
    return out;
}
// The grade and weight the title gives each part of the six slots its score of
// a car's upkeep reads (f1_406b8 and f1_40b06).
struct Worn {uint32_t item;int grade,weight;};
inline constexpr uint32_t upkeep_slots[]{0xfde34ad2,0x75939b79,0x2a69584d,0x2c29ea96,0x369585aa,0x542b6530};
inline int upkeep_of(uint32_t item) noexcept {
    static constexpr Worn parts[]{
        {0x008b11db,5,5},{0x00fce4ab,2,1},{0x0baf33d1,5,7},{0x0e5202d6,1,3},{0x0e5af301,2,5},
        {0x1296d630,5,2},{0x15a00281,0,7},{0x16f1ee64,4,1},{0x1a082a9e,2,3},{0x1adba7cf,1,7},
        {0x1b4f4a9e,2,2},{0x253b20f8,2,5},{0x2559eccb,0,5},{0x2b2c47f5,4,2},{0x2b974003,3,5},
        {0x312fcc96,3,1},{0x3b7d4d7c,2,5},{0x49ca24e4,1,2},{0x4cc73b1c,3,3},{0x4f3402e4,2,2},
        {0x6147eac3,0,1},{0x6ba50e80,2,7},{0x6e35b2f8,2,5},{0x6e7f91b3,3,7},{0x6e9491e1,3,7},
        {0x6f2fdc35,4,7},{0x73070847,4,3},{0x7984f91e,3,2},{0x7af55e8b,1,5},{0x853bb5c3,0,2},
        {0x860437f9,0,3},{0x8832c79b,2,7},{0x8ee67f1f,1,2},{0x94b4b4bc,5,2},{0x94dd81f3,5,1},
        {0x95ff6334,2,7},{0xa32522b1,0,2},{0xa3d6fc65,3,7},{0xa61bd29c,1,1},{0xace2c29c,3,5},
        {0xbcae4d03,3,7},{0xc69b18cd,1,7},{0xcb1dff12,3,5},{0xdec53f71,2,7},{0xe04db9f2,4,2},
        {0xe82ac26a,1,7},{0xf3228b66,4,5},{0xf416da62,1,7},{0xf57eab20,3,5},{0xf9c270bb,5,3},
        {0xfa5a1089,3,2}};
    static constexpr int worth[]{0,1,1,3,5,5};
    for(const auto& p:parts)if(p.item==item)return worth[p.grade]*p.weight;
    return 0;
}
// 100 for a car with all of them at their best (f1_40f75).
inline int upkeep(std::span<const std::pair<uint32_t,uint32_t>> on) noexcept {
    int score=0;
    for(const auto& [slot,item]:on)
        if(std::find(std::begin(upkeep_slots),std::end(upkeep_slots),slot)!=std::end(upkeep_slots))score+=upkeep_of(item);
    return score;
}
// What the title reads of a car's damage.
struct Hurt {
    // Of 1.
    float health{1.f},deformation{};
    bool wheel_lost{},tyre_burst{},window_broken{},decals{};
};
// The card's Body Condition (f1_412a9).
inline const char* condition(int score,const Hurt& h) noexcept {
    if(h.wheel_lost)return "Scrap";
    const int marks=int(h.tyre_burst)+int(h.window_broken)+int(h.decals)+int(std::floor(std::max(h.deformation,0.f)/0.03f));
    // A hurt car is graded by its health alone, a whole one by both.
    int most=0;
    if(h.health<=0.9f)most=h.health>0.7f?1:h.health>0.5f?2:h.health>0.1f?3:4;
    if(most==4)return "Scrap";
    if(most<=0&&score>=97&&marks<1)return "Top";
    if(most<=1&&score>=80&&marks<2)return "Good";
    if(most<=2&&score>=50&&marks<3)return "Average";
    return score>=20?"Poor":"Scrap";
}
}

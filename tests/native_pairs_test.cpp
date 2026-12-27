// The pairs' rules and the effect list the figures are built from
// (docs/NATIVE_PARTS.md): a part only goes into an empty slot (the exhaust is
// swapped), only the mod's own comes off and the car's own comes back, and the
// sets of parts in the replaced slots are left out, one for each part naming
// one. Item and set numbers are the ones read on the probed car.
#include "native_pairs.hpp"
#include "standouts.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>

using namespace motorsport;
using namespace motorsport::parts;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
struct Memory {
    std::map<uintptr_t,std::vector<uint8_t>> blocks;
    std::vector<uint8_t>& block(uintptr_t at,size_t size){return blocks[at]=std::vector<uint8_t>(size);}
    bool operator()(uintptr_t at,void* out,size_t size) const {
        auto next=blocks.upper_bound(at);
        if(next==blocks.begin())return false;
        const auto& [base,bytes]=*--next;
        if(at-base>bytes.size()||size>bytes.size()-(at-base))return false;
        std::memcpy(out,bytes.data()+(at-base),size);
        return true;
    }
};
template<class T> void put(std::vector<uint8_t>& block,size_t at,T value){std::memcpy(block.data()+at,&value,sizeof(value));}
constexpr uintptr_t image=0x10000000;
// A fitted item in a slot, naming one effect set.
void item(Memory& m,uintptr_t at,uint32_t slot,uint32_t set){
    auto& record=m.block(at,0x80);
    put(record,0x10,at+0x100);put(record,0x19,uint8_t(1));put(record,0x20,uint32_t(at));
    put(record,0x2c,uint32_t(1));put(record,0x50,at+0x200);put(record,0x30,at+0x300);
    put(m.block(at+0x100,0x40),0x0c,slot);
    put(m.block(at+0x200,4),0,uint32_t(0x36));
    put(m.block(at+0x300,8),0,at+0x400);
    put(m.block(at+0x400,0x20),0x10,at+0x500);
    auto& object=m.block(at+0x500,trait_bytes);put(object,0,image+0x1000);put(object,0x10,set);
}
constexpr uint32_t engine_set=0xd1959412,turbo_set=0x6f9a7f9a,suspension_set=0xeafca5a1,exhaust_set=0xb65047a6;
}
int main(){
    Memory m;
    constexpr uintptr_t car=0x900000,list=0x910000,records=0x920000;
    auto& component=m.block(car,0x400);
    put(component,0x304,uint32_t(4));put(component,0x308,records);
    auto& pointers=m.block(records,32);
    const std::array<std::pair<uintptr_t,std::pair<uint32_t,uint32_t>>,4> fitted{{
        {0x1000000,{0x1324c9da,engine_set}},{0x2000000,{0xda2aa669,turbo_set}},
        {0x3000000,{0xe6de018f,suspension_set}},{0x4000000,{0x3850b474,exhaust_set}}}};
    for(size_t i=0;i<fitted.size();++i){put(pointers,i*8,fitted[i].first);item(m,fitted[i].first,fitted[i].second.first,fitted[i].second.second);}
    // The car's list, with the exhaust's set there twice over.
    const std::array<uint32_t,5> sets{engine_set,suspension_set,turbo_set,exhaust_set,exhaust_set};
    auto& keys=m.block(list,sizeof(sets));std::memcpy(keys.data(),sets.data(),sizeof(sets));
    const auto kept=[&](uint32_t pairs){
        std::array<uint32_t,max_listed> out{};
        const uint32_t n=kept_effects(m,image,car,pairs,reinterpret_cast<const uint32_t*>(list),5,out);
        return std::vector<uint32_t>(out.begin(),out.begin()+n);
    };
    require(kept(0)==std::vector<uint32_t>(sets.begin(),sets.end()),"nothing replaced, the list passes whole");
    require(kept(pair_bit(PartPair::engine))==std::vector<uint32_t>{suspension_set,turbo_set,exhaust_set,exhaust_set},"the engine part's set");
    require(kept(pair_bit(PartPair::induction)|pair_bit(PartPair::engine))==std::vector<uint32_t>{suspension_set,exhaust_set,exhaust_set},"two pairs");
    require(kept(pair_bit(PartPair::exhaust))==std::vector<uint32_t>{engine_set,suspension_set,turbo_set,exhaust_set},
        "the linked part's slot goes with the exhaust, one set for one part");
    require(kept(pair_bit(PartPair::intake)).size()==5,"a pair with nothing on the car");
    put(component,0x304,uint32_t(max_fitted+1));
    require(kept(pair_bit(PartPair::engine)).size()==5,"a car that cannot be read keeps its list");

    require(pair_of("turbo-mid")->pair==PartPair::induction&&pair_of("turbo-ultra")->rank==2&&pair_of("na-stage-2")->rank==1&&
        pair_of("air-racing")->pair==PartPair::intake&&pair_of("cat-racing")->pair==PartPair::exhaust,"our parts' pairs");
    require(pair_of("gearbox-full")->pair==PartPair::gearbox&&pair_of("gearbox-full")->rank==2,"the gearbox's pair");
    require(slot_in(0x03bc4fb4,all_pairs)&&!slot_in(0x03bc4fb4,pair_bit(PartPair::engine)),"the transmission slot");
    require(!pair_of("ecu-sports")&&!pair_of("lsd"),"parts without a counterpart");
    // Nitrous: the title's part is fitted for its tank, and its set stays in.
    require(pair_of("nitro-5")->pair==PartPair::nitrous&&pair_of("nitro-120")->pair==PartPair::nitrous&&!pair_of("additive-1")&&
        slot_in(0xcf237743,all_pairs)&&!slot_in(0xcf237743,left_out_pairs(true,true)),"our tanks pair with the title's nitrous");
    {
        const PairBook book{{{5,PartPair::nitrous},{basic_nitrous,0}},{{5,rebuild_key},{1,0}}};
        const auto text=write_pairs(book);
        require(text.find("nitrous 5 587b20f4 0\n")!=std::string::npos&&read_pairs(text)==book,"its record is kept by name");
    }
    require(pair_of("brake-balance")->pair==PartPair::calipers&&looks_only(PartPair::discs)&&!looks_only(PartPair::engine)&&
        !(left_out_pairs(true,true)&(pair_bit(PartPair::discs)|pair_bit(PartPair::calipers)))&&
        choose_part({{7,0.f,false},{9,0.f,false}},0,0,false)==7,"brake looks are fitted and nothing is left out for them");
    require(!pair_of("tyre-racing-soft")&&(left_out_pairs(true,false)&pair_bit(PartPair::tyres))&&!(left_out_pairs(false,false)&pair_bit(PartPair::tyres))&&
        slot_in(0x40665bb5,left_out_pairs(true,false))&&!slot_in(0x40665bb5,left_out_pairs(false,false))&&
        !(left_out_pairs(true,true)&pair_bit(PartPair::exhaust)),
        "the compound goes only while a grade is on");
    // Aero: our kit and wing bring the title's splitter and spoiler for looks, and
    // while the mod's downforce is on the title's aero parts count for nothing:
    // SPOILER, SPLITTER, DIFFUSER and AERO.
    require(pair_of("aero-front")->pair==PartPair::splitter&&pair_of("aero-wing")->pair==PartPair::spoiler&&
        looks_only(PartPair::splitter)&&looks_only(PartPair::spoiler),"our aero parts' looks");
    for(const uint32_t slot:{0x8cb81681u,0x473ddc0cu,0xe646752cu,0xf6a0ea1cu})
        require(slot_in(slot,left_out_pairs(false,true))&&!slot_in(slot,left_out_pairs(true,false)),"the title's aero effects");
    {
        const PairBook aero{{{5,PartPair::spoiler},{7,0}},{{5,PartPair::splitter},{0,9}},{{5,rebuild_key},{1,0}}};
        const auto text=write_pairs(aero);
        require(text.find("spoiler 5 7 0\n")!=std::string::npos&&text.find("splitter 5 0 9\n")!=std::string::npos&&read_pairs(text)==aero,
            "their records are kept by name");
    }
    {
        const std::vector<std::pair<uint32_t,float>> angles{{1,-0.3f},{2,-0.03f},{3,0.f},{4,0.03f},{5,0.3f}};
        require(choose_camber(angles,-10*0.03f)==1&&choose_camber(angles,0.03f)==4&&choose_camber(angles,10*0.03f)==5&&
            !choose_camber(angles,0.15f),"the camber part nearest the setting");
        require(is_camber(PartPair::camber_rear)&&swaps(PartPair::camber_front)&&!is_camber(PartPair::engine),"camber parts are swapped");
        std::optional<PairRecord> camber;
        require(pair_step(true,true,camber,{0,4,true}).fit==4,"on an empty slot");
        require(pair_step(true,true,camber,{4,5,true}).fit==5&&camber->added==5&&camber->original==0,"the setting moved");
        require(pair_step(false,true,camber,{5,0,true}).remove==5,"and off again");
        camber.reset();
        require(!pair_step(true,true,camber,{4,4,true}).fit&&camber->added==0,"the car has that part already");
        require(pair_step(true,true,camber,{4,5,true}).fit==5&&camber->original==4,"then another is wanted");
        require(pair_step(true,true,camber,{5,4,true}).fit==4&&!camber,"back to the car's own");
    }

    // The probed kit's engine parts: two of each level, one of each with linked parts.
    const std::vector<Offer> engines{{0x13910c13,40,false},{0x1d07c02c,40,true},{0x21d5a89c,80,false},{0xa06346e5,80,true},
        {0x93cc2db7,120,true},{0xeab2ba57,120,false},{0x390a5705,160,false},{0x83fd8e1a,160,true}};
    require(choose_part(engines,0,0,true)==0x1d07c02c,"the lowest level, the one with linked parts");
    require(choose_part(engines,1,0,true)==0x93cc2db7,"the middle level of four");
    require(choose_part(engines,2,0,true)==0x83fd8e1a,"the top level");
    const std::vector<Offer> exhausts{{0x450f1938,0,true},{0x50973278,0,true},{0xf849ce16,0,true}};
    require(choose_part(exhausts,0,0x50973278,false)==0x450f1938&&choose_part(exhausts,2,0x50973278,false)==0xf849ce16,
        "another exhaust than the car's");
    require(choose_part(exhausts,0,0,true)==0&&choose_part({},1,0,false)==0,"none to fit");

    // An empty slot: the kit's part goes on, and comes off again.
    std::optional<PairRecord> record;
    auto call=pair_step(true,false,record,{0,0x83fd8e1a,true});
    require(call.fit==0x83fd8e1a&&record&&record->added==0x83fd8e1a&&record->original==0,"fitted into an empty slot");
    require(pair_step(true,false,record,{0,0,true}).fit==0x83fd8e1a,"asked again until it is there");
    require(!pair_step(true,false,record,{0x83fd8e1a,0,true}).fit,"there");
    require(pair_step(false,false,record,{0x83fd8e1a,0,true}).remove==0x83fd8e1a,"ours off, the mod's part comes off");
    require(!pair_step(false,false,record,{0,0,true}).remove&&!record,"and is forgotten");

    // The car's own part stays and is never taken off.
    call=pair_step(true,false,record,{0x390a5705,0,true});
    require(!call.fit&&!call.remove&&record&&record->added==0&&record->original==0x390a5705,"the car's own stays");
    require(!pair_step(false,false,record,{0x390a5705,0,true}).remove&&!record,"never taken off");

    // The exhaust is swapped, and the car's own comes back.
    call=pair_step(true,true,record,{0x50973278,0x450f1938,true});
    require(call.fit==0x450f1938&&record->original==0x50973278,"swapped");
    require(pair_step(true,true,record,{0x50973278,0,true}).fit==0x450f1938,"asked again until it is there");
    pair_step(true,true,record,{0x450f1938,0,true});
    require(pair_step(false,true,record,{0x450f1938,0,true}).fit==0x50973278,"the car's own goes back");
    require(!pair_step(false,true,record,{0x50973278,0,true}).fit&&!record,"and nothing is left to do");

    // The player changes the part while ours is on: it is left as they chose.
    record=PairRecord{0x450f1938,0x50973278};
    require(!pair_step(true,true,record,{0xf849ce16,0,true}).fit&&!record,"the player's choice");
    record=PairRecord{0x450f1938,0x50973278};
    require(!pair_step(false,true,record,{0xf849ce16,0,true}).fit&&!record,"also with ours off");
    require(!pair_step(true,false,record,{0,0x83fd8e1a,false}).fit&&!record,"nothing while the title has something queued");

    // A part moved to have the figures built again: a spare goes on and off.
    bool turned=false;
    const PairRecord spare{0x337f59a5,0};
    require(rebuild_step(spare,false,turned).fit==0x337f59a5&&rebuild_step(spare,false,turned).fit==0x337f59a5,"the spare goes on");
    require(rebuild_step(spare,true,turned).remove==0x337f59a5,"and off");
    require(rebuild_step(spare,false,turned).done,"done once it is off");
    // Or one of the car's own comes off and goes back.
    turned=false;
    const PairRecord own{0,0x73b3a434};
    require(rebuild_step(own,true,turned).remove==0x73b3a434,"the car's own comes off");
    require(rebuild_step(own,false,turned).fit==0x73b3a434,"and goes back");
    require(rebuild_step(own,true,turned).done,"done once it is back");

    const PairBook book{{{0x17e47fd641c94862ull,rebuild_key},{0x337f59a5,0}},{{0x17e47fd641c94862ull,PartPair::exhaust},{0x450f1938,0x50973278}},
        {{0x17e47fd641c94862ull,PartPair::engine},{0,0x83fd8e1a}}};
    const auto back=read_pairs(write_pairs(book));
    require(back&&*back==book,"what is written reads back");
    require(read_pairs("motorsport-native-parts-v2\r\n")&&!read_pairs("motorsport-native-parts-v1\n"),"the header");
    require(!read_pairs("motorsport-native-parts-v2\nwheels 1 0 0\n")&&!read_pairs("motorsport-native-parts-v2\nengine 1 0\n"),
        "an unknown pair and a short line");
    // Standouts, with the probed muscle car's case: its own copy of a named
    // preset, most of whose parts and all that drive are on it.
    namespace st=motorsport::standouts;
    const std::vector<st::Preset> named{{0xc174e22c,{1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20}},
        {0x389fa419,{1,2,30,31,32,33,34,35,36,37}}};
    const auto slot_of=[](uint32_t item){return item==5?0x1324c9dau:item==30?0xda2aa669u:0x11111111u;};
    std::set<uint32_t> copy;for(uint32_t i=1;i<=18;++i)copy.insert(i);
    require(st::match(named,0xc88c943d,copy,slot_of)==0xc174e22c,"90% of its parts and its engine");
    require(st::match(named,0x389fa419,{},slot_of)==0x389fa419,"the preset the car carries, when it is a named one");
    copy.erase(18);copy.erase(17);
    require(st::match(named,0,copy,slot_of)==0,"under 85%: an ordinary car");
    copy.insert(17);copy.insert(18);copy.insert(19);copy.insert(20);copy.erase(5);
    require(st::match(named,0,copy,slot_of)==0,"without the engine it came with it is not that one");
    // The mod changed the engine it came with (item 5) for another (99), which
    // brought nothing: judged as it came, it is still that standout. Item 6
    // came with item 5 and left with it.
    std::set<uint32_t> changed;for(uint32_t i=1;i<=20;++i)changed.insert(i);
    changed.erase(5);changed.erase(6);changed.insert(99);
    require(st::match(named,0,changed,slot_of)==0,"the part it came with is gone");
    const std::vector<st::Swap> swaps{{99,5}};
    const std::map<uint32_t,std::vector<uint32_t>> linked{{5,{6}}};
    const auto judged=st::as_it_came(changed,swaps,linked);
    require(judged.count(5)&&judged.count(6)&&st::match(named,0,judged,slot_of)==0xc174e22c,"judged as it came");
    auto other=changed;other.erase(99);
    require(!st::as_it_came(other,swaps,linked).count(5),"not on a car that lacks the mod's part");
    require(st::as_it_came(changed,{{99,0}},linked)==changed,"a slot that was empty gives nothing back");
    require(st::car_key(0x17e47fd641c94862ull,0x701f3482)!=0x17e47fd641c94862ull&&
        st::car_key(0x17e47fd641c94862ull,0x701f3482)==st::car_key(0x17e47fd641c94862ull,0x701f3482)&&
        st::car_key(0x17e47fd641c94862ull,0x701f3482)!=st::car_key(0x17e47fd641c94862ull,0x701f3483),"a key of its own");
    // The muscle car's standout: engine level 3 and suspension; its exhaust,
    // nitrous and tyres have no reference part.
    const auto given=st::ref_parts({{0x1324c9da,120,0},{0xcf237743,0,0},{0x80116e55,0,0},{0x40665bb5,0,0},
        {0x5dabd1fe,0,0},{0xd2ba6a19,0,0}});
    require(given==std::vector<std::string_view>{"na-stage-3","suspension-full"},"its reference parts");
    require(st::ref_parts({{0x1324c9da,40,0},{0xda2aa669,0,0.1f},{0xba5dedee,15,0},{0x03bc4fb4,0,0}})==
        std::vector<std::string_view>{"na-stage-1","turbo-low","air-sports","gearbox-full"},"the smallest of each");
    require(st::ref_parts({{0x1324c9da,160,0},{0xda2aa669,0,0.35f},{0xba5dedee,20,0}})==
        std::vector<std::string_view>{"na-stage-3","turbo-super","air-racing"},"the largest");
    require(st::ref_parts({{0xda2aa669,0,0.15f}})==std::vector<std::string_view>{"turbo-mid"}&&
        st::ref_parts({{0xda2aa669,0,0}})==std::vector<std::string_view>{"turbo-mid"},"the middle turbo, and a boost one");
    require(st::ref_parts({{0x8cb81681,0,0},{0x473ddc0c,0,0},{0xe646752c,0,0}})==std::vector<std::string_view>{"aero-wing","aero-front"},
        "a spoiler is the reference's wing and a splitter the front kit");

    // The named presets of one model, from the catalog.
    Memory c;
    constexpr uintptr_t heap=0x200000,head=0x300000,offsets=0x310000;
    auto& anchor=c.block(image+motorsport::cars::presets_rva,8);put(anchor,0,head);
    put(c.block(image+parts::database_rva,8),0,heap);
    auto& h=c.block(head,0x40);put(h,0x14,uint32_t(2));put(h,0x18,offsets);
    auto& starts=c.block(offsets,8);put(starts,0,uint32_t(0x100));put(starts,4,uint32_t(0x200));
    const auto preset=[&c](uintptr_t at,uint32_t hash,uint32_t name){
        auto& r=c.block(at,0x40);put(r,0x10,at+0x1000);put(r,0x19,uint8_t(1));put(r,0x20,hash);put(r,0x28,uint64_t(77));
        auto& d=c.block(at+0x1000,0x40);put(d,0x0c,name);put(d,0x24,uint32_t(2));put(d,0x28,at+0x2000);
        auto& i=c.block(at+0x2000,8);put(i,0,uint32_t(5));put(i,4,uint32_t(6));
    };
    preset(heap+0x100,0xaaaa,0x1234);preset(heap+0x200,0xbbbb,0);
    const auto read_named=st::named_presets(c,image,77);
    require(read_named.size()==1&&read_named[0].hash==0xaaaa&&read_named[0].items==std::vector<uint32_t>{5,6},
        "only the preset with a name");
    require(st::named_presets(c,image,78).empty(),"another model has none");
    std::cout<<"native pairs tests passed\n";
}

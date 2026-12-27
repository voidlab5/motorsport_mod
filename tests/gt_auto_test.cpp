// Money and GT Auto: the reference's charges, paying from cash and bank, the garage's
// ledger, reading the title's shop from memory, and GT Auto's pages.
#include "garage_menu.hpp"
#include "gt_auto_control.hpp"
#include "handling_menu.hpp"
#include "host_overlay_client.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
const char* price_text="motorsport-ref-prices-v1\n# part credits\nna-stage-1 2500\nturbo-low 4500\n# fee credits\n"
    "wash 50\npaint-body 2000\npaint-wheels 2000\nwheels 3500\n# share percent-of-car-price lowest\n"
    "aero-front 8 500\naero-rear 7 500\naero-side 1 200\naero-wing 5 500\n";

// The reference's menu script: a share of the car's price, down to a multiple of 500
// above 500, never under the lowest charge.
void charges() {
    const auto prices=money::read_prices(price_text);
    require(prices&&prices->wash==50&&prices->wheels==3500&&prices->paint_body==2000,"Reference flat fees are read");
    require(money::share_price(prices->front,42500)==3000,"8% of 42,500 is 3,400, charged as 3,000");
    require(money::share_price(prices->rear,42500)==2500,"7% is 2,975, charged as 2,500");
    require(money::share_price(prices->side,42500)==425,"1% is 425: under 500 it is not rounded");
    require(money::share_price(prices->wing,42500)==2000,"5% is 2,125, charged as 2,000");
    require(money::share_price(prices->front,5000)==500&&money::share_price(prices->side,5000)==200,"the lowest charges");
    require(money::part_price(*prices,"na-stage-1",42500)==2500,"a part has the reference's price");
    require(money::part_price(*prices,"aero-front",42500)==3000&&money::part_price(*prices,"aero-wing",42500)==2000,
            "our aero parts are GT Auto's, charged by the car");
    require(!money::part_price(*prices,"lsd",42500),"no price, no charge claimed");
    require(!money::read_prices("motorsport-ref-prices-v1\nwash 50\n"),"a file short of fees is refused");
    require(!money::read_prices(std::string(price_text)+"na-stage-2 -1\n"),"a negative price is refused");
    require(!money::read_prices("other\n"),"another file is refused");
    const auto values=money::read_car_values("motorsport-car-values-v1\ndefault 30000\n81bdc927ee9c8d03 36000 1\n");
    require(values&&values->of(0x81bdc927ee9c8d03ull)==36000&&values->of(5)==30000,"a car's value, else the default");
    require(!money::read_car_values("motorsport-car-values-v1\n81bdc927ee9c8d03 36000 1\n"),"a file without a default");
}
void paying() {
    const money::Balance have{7620,90383};
    auto p=money::split(have,5000);
    require(p&&p->cash==5000&&p->bank==0,"cash first");
    p=money::split(have,20000);
    require(p&&p->cash==7620&&p->bank==12380,"the rest from the bank");
    p=money::split(have,98003);
    require(p&&p->cash==7620&&p->bank==90383,"everything there is");
    require(!money::split(have,98004),"one more than there is buys nothing");
    require(money::text_of(0)=="$0"&&money::text_of(950)=="$950"&&money::text_of(1234567)=="$1,234,567","money as text");
}
void ledger() {
    GarageBook cars;
    require(edit_car(cars,0x81bdc927ee9c8d03ull,[](CarRecord& car){
        record_charge(car,"na-stage-1",2500);
        record_charge(car,item_key(0x685f00ae),3500);
        car.looks[0x5fbd8e4d]={0x685f00ae,0x2fd68cb3};
    }),"a charge changes the record");
    const auto text=write_garage(cars);
    require(text.find("paid na-stage-1 2500\n")!=std::string::npos,"the ledger is in the file");
    require(text.find("paid item:685f00ae 3500\n")!=std::string::npos,"and what GT Auto sold");
    require(text.find("look 5fbd8e4d 685f00ae 2fd68cb3\n")!=std::string::npos,"and what is on, with what was there");
    require(read_garage(text)==cars,"read back as written");
    require(has_paid(cars.begin()->second,"item:685f00ae")&&!has_paid(cars.begin()->second,"item:00000001"),"bought stays bought");
    require(!read_garage("motorsport-garage-v1\ncar 1 A\npaid na-stage-1 -5\n"),"a negative charge is refused");
    require(!read_garage("motorsport-garage-v1\ncar 1 A\npaid Bad_Name 5\n"),"a strange name is refused");
    require(!read_garage("motorsport-garage-v1\ncar 1 A\nlook 0 1 0\n"),"a look without a slot is refused");
    CarRecord full{};
    for(size_t i=0;i<max_paid;++i)require(record_charge(full,i<2?"wash":item_key(uint32_t(i)),50),"room");
    require(record_charge(full,"item:aaaaaaaa",1)&&full.paid.size()==max_paid,"an old wash makes room");
    require(record_charge(full,"item:bbbbbbbb",1)&&!record_charge(full,"item:cccccccc",1),"parts are never dropped");
}
// The title's memory as far as these readers go.
struct Memory {
    std::map<uintptr_t,std::vector<uint8_t>> blocks;
    template<class T> void put(uintptr_t at,T value) {
        for(size_t i=0;i<sizeof(T);++i)bytes[at+i]=uint8_t((uint64_t(value)>>(8*i))&0xff);
    }
    std::map<uintptr_t,uint8_t> bytes;
    bool operator()(uintptr_t at,void* out,size_t size) const {
        auto* to=static_cast<uint8_t*>(out);
        // Unwritten bytes inside a record read as 0; nothing at all is a fault.
        bool any=false;
        for(size_t i=0;i<size;++i){
            const auto found=bytes.find(at+i);
            to[i]=found!=bytes.end()?found->second:0;any=any||found!=bytes.end();
        }
        return any;
    }
};
void reading() {
    Memory m;
    const uintptr_t image=0x10000000,database=0x200000,items=0x300000,costs=0x400000,manager=0x500000,names=0x600000,
                    entries=0x700000,values=0x800000;
    m.put<uint64_t>(image+shop::items_rva,database);
    m.put<uint64_t>(database+0x30,items);m.put<uint16_t>(database+0x38,3);
    // Sorted by hash, 40 bytes a record.
    const uint32_t keys[3]{100,200,300};
    for(int i=0;i<3;++i){m.put<uint32_t>(items+40*i,keys[i]);}
    m.put<uint64_t>(items+40+0x18,costs);m.put<uint16_t>(items+40+0x20,1);
    m.put<uint32_t>(costs,shop::cash_cost);
    require(shop::priced(m,image,200),"an item with a cash cost is sold");
    require(!shop::priced(m,image,100)&&!shop::priced(m,image,150)&&!shop::priced(m,image,0),"the rest are not");
    require(shop::price_of(m,image,200)==0,"sold, but what for cannot be read");
    // A cost lists items and how many of each; cash is the second here.
    const uintptr_t paid=0x480000;
    m.put<uint64_t>(costs+0x10,paid);m.put<uint16_t>(costs+0x18,2);
    m.put<uint32_t>(paid,0x11111111);m.put<uint32_t>(paid+4,7);
    m.put<uint32_t>(paid+8,shop::cash_item);m.put<uint32_t>(paid+12,2985);
    require(shop::price_of(m,image,200)==2985&&!shop::price_of(m,image,100),"the price in cash");
    m.put<uint64_t>(image+shop::names_rva,manager);
    m.put<uint64_t>(manager+0x110,names);m.put<uint16_t>(manager+0x118,1);
    m.put<uint32_t>(names,200);m.put<uint64_t>(names+0x10,entries);m.put<uint16_t>(names+0x18,1);
    m.put<uint32_t>(entries,shop::name_label);m.put<uint64_t>(entries+8,values);m.put<uint16_t>(entries+0x10,1);
    m.put<uint32_t>(values,0xabcdef01);
    require(shop::name_of(m,image,200)==0xabcdef01&&shop::name_of(m,image,100)==0,"an item's name label");
    // One text table of one group.
    const uintptr_t pool=image+shop::text_rva,data=0x900000,used=0xa00000,entry=0xb00000,table=0xc00000,group=0xd00000,
                    value=0xe00000,string=0xf00000;
    m.put<uint64_t>(pool+0x38,data);m.put<uint32_t>(pool+0x40,16);m.put<uint32_t>(pool+0x44,1);m.put<uint64_t>(pool+0x60,used);
    m.put<uint8_t>(used,1);m.put<uint64_t>(data,entry);m.put<uint64_t>(entry,table);
    m.put<uint32_t>(table,1);m.put<uint64_t>(table+8,group);
    for(int e=0;e<16;++e)m.put<uint8_t>(group+e,uint8_t(e?0x80:0x01));
    m.put<uint32_t>(group+0x10,0xabcdef01);m.put<uint64_t>(group+0x18,value);
    m.put<uint64_t>(value+8,string);
    const char* said="Retro Steelies";
    for(size_t i=0;i<=std::strlen(said);++i)m.put<uint8_t>(string+i,uint8_t(said[i]));
    const auto found=shop::texts(m,image,{0xabcdef01,0x12345678});
    require(found.size()==1&&found.at(0xabcdef01)=="Retro Steelies","a loaded label's text");
}
// Records in one of the title's tables, at offsets from one heap.
struct Table {
    Memory& m;uintptr_t image,heap,head,list;uint32_t count{};
    Table(Memory& to,uintptr_t at,uintptr_t rva,uintptr_t place,bool sorted):m(to),image(at),heap(0x20000000),head(place),list(place+0x100) {
        m.put<uint64_t>(image+parts::database_rva,heap);m.put<uint64_t>(image+rva,head);
        m.put<uint64_t>(head+0x18,list);m.put<uint32_t>(head+0x14,0);m.put<uint8_t>(head+0x20,uint8_t(sorted));m.put<uint8_t>(head+0x21,uint8_t(0));
    }
    // The record and its data.
    std::pair<uintptr_t,uintptr_t> add(uint32_t hash,uint32_t offset) {
        const uintptr_t record=heap+offset,meta=record+0x100;
        m.put<uint32_t>(list+4*count,offset);m.put<uint32_t>(head+0x14,++count);
        m.put<uint8_t>(record+0x19,uint8_t(1));m.put<uint32_t>(record+0x20,hash);m.put<uint64_t>(record+0x10,meta);
        m.put<uint32_t>(meta,1);
        return {record,meta};
    }
};
// A colour of the title's: a bundle, whose first part has the paint.
void bundles() {
    Memory m;const uintptr_t image=0x10000000;
    Table items(m,image,parts::catalog_rva,0x300000,true),paints(m,image,shop::paints_rva,0x310000,true),kits(m,image,parts::kits_rva,0x320000,false);
    const auto trait=[&m,image](uintptr_t record,uint32_t id){
        const uintptr_t ids=record+0x200,entries=record+0x220,entry=record+0x240,data=record+0x280;
        m.put<uint32_t>(record+0x2c,1);m.put<uint8_t>(record+0x70,uint8_t(0));m.put<uint8_t>(record+0x71,uint8_t(0));
        m.put<uint64_t>(record+0x50,ids);m.put<uint64_t>(record+0x30,entries);
        m.put<uint32_t>(ids,id);m.put<uint64_t>(entries,entry);m.put<uint64_t>(entry+0x10,data);m.put<uint64_t>(data,image+0x1000);
        m.put<uint64_t>(data+0x58,0);
        return data;
    };
    const auto [child,child_meta]=items.add(0x50,0x1000);
    m.put<uint32_t>(child_meta+0x0c,0xfdb508cb);
    m.put<uint32_t>(trait(child,shop::paint_trait)+0x18,0x77);
    const auto [colour,colour_meta]=items.add(0x90,0x2000);
    m.put<uint32_t>(colour_meta+0x0c,gtauto::body_colour);m.put<uint32_t>(colour_meta+0x18,0x3ad345a6);
    m.put<uint64_t>(colour_meta+0x40,0xffff000000010400ull);
    const uintptr_t bundle=trait(colour,shop::bundle_trait),children=0x330000;
    m.put<uint32_t>(bundle+0x14,2);m.put<uint64_t>(bundle+0x18,children);m.put<uint32_t>(children,0x50);m.put<uint32_t>(children+4,0x51);
    m.put<uint32_t>(paints.add(0x77,0x3000).second+0x14,0xff2010c0);
    // A kit that lists the colour alone.
    const auto [kit,kit_meta]=kits.add(9,0x4000);
    const uintptr_t array=0x340000;
    m.put<uint32_t>(kit+0x6c,1);m.put<uint64_t>(kit+0x70,array);m.put<uint64_t>(array,colour);
    const auto found=shop::kit_parts(m,image,9,{gtauto::body_colour});
    require(found.size()==1&&found[0].children==std::vector<uint32_t>{0x50,0x51},"a colour lists the parts it fits");
    require(found[0].coloured&&found[0].paint==0xff2010c0,"and shows as its first one's paint");
    require(found[0].category==0x3ad345a6&&found[0].sellers==0x10400,"its family, and the shops that sell it");
    require(parts::find_record(m,image,parts::catalog_rva,0x50)==child&&!parts::find_record(m,image,parts::catalog_rva,0x51),"found in a sorted table");
    require(parts::find_record(m,image,parts::kits_rva,9)==kit,"and in one that is not");
    // A colour that only names another one fits that one's parts, and one with a
    // swatch of its own shows that.
    const auto [other,other_meta]=items.add(0x95,0x2800);
    m.put<uint32_t>(other_meta+0x0c,gtauto::body_colour);m.put<uint32_t>(other_meta+0x10,0x1234);
    const uintptr_t alias=trait(other,shop::bundle_trait),named=0x338000;
    m.put<uint32_t>(alias+0x14,1);m.put<uint64_t>(alias+0x18,named);m.put<uint32_t>(named,0x90);
    m.put<uint64_t>(array,other);
    const uintptr_t swatch_tables=0x380000,colours=0x390000,finishes=0x3a0000;
    m.put<uint64_t>(image+swatches::tables_rva,swatch_tables);
    m.put<uint32_t>(swatch_tables,1);m.put<uint64_t>(swatch_tables+8,colours);m.put<uint32_t>(swatch_tables+16,1);m.put<uint64_t>(swatch_tables+24,finishes);
    for(int i=0;i<16;++i){m.put<uint8_t>(colours+i,uint8_t(i==5?0x34:0x80));m.put<uint8_t>(finishes+i,uint8_t(i==2?0x01:0x80));}
    m.put<uint8_t>(colours+16+0x28*16-1,uint8_t(0));m.put<uint8_t>(finishes+16+0x20*16-1,uint8_t(0));
    const uintptr_t mine=colours+16+5*0x28,gloss=finishes+16+2*0x20;
    m.put<uint32_t>(mine,0x1234);m.put<uint32_t>(mine+8,0xff112233);m.put<uint32_t>(mine+12,0x445566);m.put<uint32_t>(mine+0x20,0x4321);
    m.put<uint32_t>(gloss,0x4321);m.put<uint64_t>(gloss+8,0xabcdef0123456789ull);m.put<uint32_t>(gloss+0x10,3);m.put<uint32_t>(gloss+0x14,0x3f800000);
    const auto again=shop::kit_parts(m,image,9,{gtauto::body_colour});
    require(again.size()==1&&again[0].children==std::vector<uint32_t>{0x50,0x51},"a colour that names another fits its parts");
    require(again[0].paint==0xff112233&&again[0].second==0x445566,"its own swatch goes before its parts' paint");
    require(again[0].finish==swatches::Finish{0xabcdef0123456789ull,swatches::Blend::soft,1.f,0.f},"in the finish the swatch names");
    // The title's list of worn parts for each slot.
    Table kinds(m,image,shop::slot_kinds_rva,0x350000,false);
    const auto worn=kinds.add(shop::worn_kind,0x5000).second;
    const uintptr_t slots=0x360000,hashes=0x370000;
    m.put<uint32_t>(worn+0x14,2);m.put<uint64_t>(worn+0x18,slots);
    m.put<uint32_t>(slots+8,1);m.put<uint32_t>(slots+0x20+8,2);m.put<uint32_t>(slots+0x20+0x14,2);m.put<uint64_t>(slots+0x20+0x18,hashes);
    m.put<uint32_t>(hashes,0xa1);m.put<uint32_t>(hashes+4,0xa2);
    require(shop::kind_items(m,image,shop::worn_kind,2)==std::vector<uint32_t>{0xa1,0xa2}&&shop::kind_items(m,image,shop::worn_kind,1).empty()&&
            shop::kind_items(m,image,shop::worn_kind,3).empty(),"the worn parts of one slot");
}
// f1_54ac76 and its caller: a shop's own list and the two common ones.
void shops() {
    shop::Part p{};p.slot=0x8cb81681;
    const auto by=[&p](std::initializer_list<int> kinds){p.sellers=0;for(const int k:kinds)p.sellers|=1ull<<k;};
    by({10});require(shop::sold_here(p,10)&&!shop::sold_here(p,5)&&shop::sold_here(p,-1),"its own shop alone, or anywhere when there is no shop");
    by({11});require(shop::sold_here(p,5)&&!shop::sold_here(p,42),"a common list, but for kind 42");
    by({16});require(shop::sold_here(p,5)&&shop::sold_here(p,41),"the other common list");
    by({2});require(shop::sold_here(p,40)&&!shop::sold_here(p,41),"kind 40 has a third");
    p.slot=0x9bbfb64c;by({11,16,2});require(!shop::sold_here(p,40)&&!shop::sold_here(p,41)&&shop::sold_here(p,5),"kits in kinds 40 and 41 are their own only");
}
// The title's repair price, worked by hand from f1_7749e1 and f1_7e8e3a.
// What the title hides or locks, what it takes off a price, what it charges to
// go back, which car suits which shop and what counts as worn.
void the_rest() {
    Memory m;const uintptr_t image=0x10000000;
    // Unlock slots: a key and where its byte is.
    const uintptr_t unlocks=0x200000,slots=0x210000,bytes=0x220000;
    m.put<uint64_t>(image+shop::unlocks_rva,unlocks);m.put<uint32_t>(unlocks,4);m.put<uint64_t>(unlocks+8,slots);
    for(int i=0;i<4*16;++i)m.put<uint8_t>(slots+i,uint8_t(0));
    const uint32_t keys[3]{0x11,0x22,0x33};const uint8_t flags[3]{0x0f,0x0d,0x09};
    for(int i=0;i<3;++i){m.put<uint32_t>(slots+16*i,keys[i]);m.put<uint64_t>(slots+16*i+8,bytes+i);m.put<uint8_t>(bytes+i,flags[i]);}
    const auto found=shop::unlock_flags(m,image,{0x11,0x22,0x33,0x44});
    require(found&&found->size()==3&&(found->at(0x11)&shop::unlocked_bit)&&!(found->at(0x22)&shop::unlocked_bit)&&(found->at(0x22)&shop::visible_bit)&&
            !(found->at(0x33)&shop::visible_bit),"unlocked, locked and hidden");
    require(!shop::unlock_flags(m,image+0x1000,{0x11}),"nothing when the table cannot be read");
    // Item rows: a stock cost, and a discount that reaches one.
    const uintptr_t database=0x300000,items=0x310000,costs=0x320000,paid=0x330000,rules=0x340000,tagged=0x350000,kinds=0x360000,values=0x370000,list=0x380000;
    m.put<uint64_t>(image+shop::items_rva,database);
    m.put<uint64_t>(database+0x30,items);m.put<uint16_t>(database+0x38,1);m.put<uint32_t>(items,0x11);
    m.put<uint64_t>(items+0x18,costs);m.put<uint16_t>(items+0x20,1);
    m.put<uint32_t>(costs,shop::stock_cost);m.put<uint64_t>(costs+0x10,paid);m.put<uint16_t>(costs+0x18,1);
    m.put<uint32_t>(paid,shop::cash_item);m.put<uint32_t>(paid+4,150);
    require(shop::row_price(m,image,0x11)==150&&!shop::price_of(m,image,0x11),"going back has a price of its own kind");
    m.put<uint64_t>(database+0x78,rules);m.put<uint16_t>(database+0x80,1);
    m.put<uint32_t>(rules,0xd1);m.put<uint64_t>(rules+0x20,kinds);m.put<uint16_t>(rules+0x28,1);m.put<uint32_t>(kinds,shop::cash_cost);
    m.put<uint64_t>(rules+0x30,values);m.put<uint16_t>(rules+0x38,1);m.put<uint32_t>(values,shop::cash_item);m.put<uint32_t>(values+4,0x3f666666u);
    m.put<uint64_t>(database+0x90,tagged);m.put<uint16_t>(database+0x98,1);
    for(int i=0;i<0x20;++i)m.put<uint8_t>(tagged+i,uint8_t(0));
    m.put<uint32_t>(tagged,0x11);m.put<uint64_t>(tagged+0x10,list);m.put<uint16_t>(tagged+0x18,1);m.put<uint32_t>(list,0xd1);
    const auto off=shop::discounts(m,image,{0x11,0x22});
    require(off.factor.at(0xd1)==0.9f&&off.of.at(0x11)==std::vector<uint32_t>{0xd1}&&!off.of.count(0x22),"a tenth off, and what it reaches");
    shop::ShopData data{};data.extras.discounts=off.factor;data.extras.discounts[0xd2]=0.5f;
    data.parts.push_back({});data.parts.back().rules={0xd1};
    shop::prune_discounts(data);
    require(data.extras.discounts.size()==1&&data.extras.discounts.count(0xd1),"only the discounts that reach something are asked about");
    // A kit's kinds of shop.
    Table kits(m,image,parts::kits_rva,0x400000,false);
    m.put<uint64_t>(kits.add(9,0x4000).second+0xb8,0xffff000000000420ull);
    require(shop::kit_suits(m,image,9)==0x420&&!shop::kit_suits(m,image,8),"the shops a car suits");
    // Worn: listed as such, or graded above 1, itself or what it stands for.
    Table lists(m,image,shop::slot_kinds_rva,0x500000,false);
    const auto one=[&](uint32_t kind,uint32_t offset,uint32_t at,uint32_t holds){
        const auto meta=lists.add(kind,offset).second;
        const uintptr_t entry=meta+0x1000,hashes=meta+0x2000;
        m.put<uint32_t>(meta+0x14,1);m.put<uint64_t>(meta+0x18,entry);
        m.put<uint32_t>(entry+8,at);m.put<uint32_t>(entry+0x14,1);m.put<uint64_t>(entry+0x18,hashes);m.put<uint32_t>(hashes,holds);
    };
    one(shop::worn_list,0x10000,0xa0,0xb1);one(shop::grade_list,0x20000,0xb2,0x68090f3c);one(shop::stands_for_list,0x30000,0xc0,0xa0);
    require(shop::wear_grade(m,image,0xa0,0xb1)==3&&shop::wear_grade(m,image,0xa0,0xb2)==4&&shop::wear_grade(m,image,0xa0,0xb3)==-1,"the grades");
    require(shop::restorable(m,image,0xa0,{{0xa0,0xb1}})&&!shop::restorable(m,image,0xa0,{{0xa0,0xb3}})&&!shop::restorable(m,image,0xa0,{}),"worn, sound and empty");
    require(shop::restorable(m,image,0xc0,{{0xa0,0xb2}}),"a slot that stands for a worn one");
    // Which shop stands where.
    require(shop::shop_at(-1612.f,398.f)->kind==10&&shop::shop_at(-397.f,1700.f)->kind==40&&!shop::shop_at(0.f,0.f),"a shop by its place");
    require(shop::stock_row(0xe7a4b1f5)==0xa2648dbe&&!shop::stock_row(0x45080836),"the Stock rows");
}
// The title's own shop: whether its script runs, and the values on its card.
void title_shop() {
    Memory m;const uintptr_t image=0x10000000,threads=0x200000,thread=0x210000,heap=0x400000;
    m.put<uint32_t>(image+shop::thread_count_rva,2);m.put<uint64_t>(image+shop::threads_rva,threads);
    m.put<uint32_t>(threads,0);m.put<uint32_t>(threads+16,7);m.put<uint64_t>(threads+24,thread);
    m.put<uint32_t>(thread+0x2b8,0x1234);
    require(!shop::shop_running(m,image),"another script is not the shop");
    m.put<uint32_t>(thread+0x2b8,shop::shop_script);
    require(shop::shop_running(m,image),"the shop's script runs");
    m.put<uint64_t>(image+shop::script_heap_rva,heap);
    const auto list=[&](uintptr_t at,std::array<int,5> values){
        m.put<uint64_t>(at,image+shop::list_class_rva);m.put<uint32_t>(at+8,5);m.put<uint32_t>(at+12,5);m.put<uint64_t>(at+0x20,image+shop::numbers_rva);
        for(int i=0;i<5;++i)m.put<uint32_t>(at+0x28+4*uintptr_t(i),uint32_t(values[size_t(i)]));
    };
    require(!shop::card_values(m,image),"no lists, no card");
    list(heap+0x100,{49,63,59,29,37});
    require(shop::card_values(m,image)==shop::CardValues{49,63,59,29,37},"the only list there is");
    list(heap+0x200,{49,61,44,45,30});list(heap+0x300,{0,0,0,0,0});list(heap+0x400,{25,26,38,200,52});
    require(!shop::card_values(m,image),"two held once each: neither is known to be the card's");
    list(heap+0x500,{49,63,59,29,37});
    require(shop::card_values(m,image)==shop::CardValues{49,63,59,29,37},"the values held most");
}
void repairs() {
    using gtauto::Damage;using gtauto::repair_price;
    // (0.2*1.5 + 0.3)/0.77 = 0.77922; times 200 is 155.84, up to 156, down to 155.
    require(repair_price(Damage{0.2f,0.3f,0.f,false},40000,0)==155,"engine and body, down to a five");
    // (0.1*5 + 0.2)/0.77 = 0.90909; times 200 is 181.8, 182, 180.
    require(repair_price(Damage{0.f,0.f,0.1f,true},40000,0)==180,"parts and glass");
    // sqrt(1000)=31.62; 1/0.77*31.62 = 41.07, 42, 40.
    require(repair_price(Damage{0.f,1.f,0.f,false},0,0)==40,"a car without a price counts as 1,000");
    require(repair_price(Damage{0.f,0.09f,0.f,false},40000,0)==0&&repair_price(Damage{0.f,0.1f,0.f,false},40000,0)==25,"25 or less is free");
    // Two worn parts are 250; 155.84 is under twice that: 250 + 77.9 = 327.9, 328, 325.
    require(repair_price(Damage{0.2f,0.3f,0.f,false},40000,2)==325&&repair_price(Damage{},40000,1)==125,"worn parts");
    // 7.5/0.77*200 = 1948; under one worn part's double it is not, so no more is asked.
    require(repair_price(Damage{1.f,1.f,1.f,false},40000,1)==1945,"a wreck pays for the damage alone");
    require(repair_price(Damage{1.f,1.f,1.f,true},100'000'000,0)==20000,"never more than 20,000");
}
// What the title changes along with a new colour.
void painting() {
    using namespace gtauto;
    const auto off=[](Fitted now,uint32_t slot=body_colour){return along_with(slot,now).remove;};
    require(off({{curated_livery,5}})==std::vector<uint32_t>{5},"a curated livery comes off");
    require(off({{vinyl_livery,6},{curated_livery,5}}).empty(),"a design of the player's own stays");
    require(off({{vinyl_livery,0xfeb98e92},{curated_livery,5}})==std::vector<uint32_t>{5,0xfeb98e92},"a plain one does not");
    require(off({{curated_livery,5}},0x1b060a0c).empty(),"another finish leaves it");
    require(along_with(body_colour,{{roof_material,0x67a1df1a}}).fit==std::vector<uint32_t>{0x8b1ea617}&&along_with(body_colour,{{roof_material,1}}).fit.empty(),
            "the roof is painted with it");
    // A colour over a bought livery, and over a paint GT Auto sold: both are over,
    // and putting the car back leads to what it came with.
    CarRecord car{};
    car.looks[curated_livery]={5,4,{{9,90}}};car.looks[0xfdb508cb]={71,70,{}};car.looks[8]={81,80,{}};
    car.looks[body_colour]={1,0,{}};
    keep_moved(car,body_colour,{{9,91},{0xfdb508cb,71},{curated_livery,5},{0x96853611,60}});
    require(car.looks.size()==2&&car.looks.count(8),"only what it pushed out is over");
    Fitted was{{9,90},{0xfdb508cb,70},{curated_livery,4},{0x96853611,60}};std::sort(was.begin(),was.end());
    require(car.looks.at(body_colour).was==was,"the car's own is kept");
    keep_moved(car,body_colour,{{0x96853611,61}});
    require(car.looks.at(body_colour).was==was,"a second colour does not change that");
}
std::vector<shop::Part> parts_of_a_car() {
    std::vector<shop::Part> out;
    const auto add=[&out](uint32_t item,uint32_t slot,bool sold,const char* name,uint32_t paint=0,bool coloured=false){
        shop::Part p{};p.item=item;p.slot=slot;p.sold=sold;p.name=name;p.paint=paint;p.coloured=coloured;out.push_back(p);
    };
    add(0x11,0x5fbd8e4d,true,"Zebra Rims");
    add(0x12,0x5fbd8e4d,true,"00~case_lower~s~case_end~ Square Rims");
    add(0x13,0x5fbd8e4d,false,"Not for sale");
    // The paints themselves are not for sale; the title's colours made of them are.
    add(0x21,0xfdb508cb,false,"",0xff00009e,true);
    const auto colour=[&](uint32_t item,const char* name,uint32_t family,uint32_t paint){
        add(item,gtauto::body_colour,true,name,paint,true);out.back().category=family;out.back().children={0x21,item+1};
    };
    colour(0x41,"Admiral",0xec109d7b,0xff603010);colour(0x43,"Blaze",0x3ad345a6,0xff00009e);
    colour(0x45,"Admiral",0xec109d7b,0xff603010);colour(0x47,"",0x3ad345a6,0xff0000ff);colour(0x49,"Ash",0x3ad345a6,0xff000090);
    add(0x31,0x8cb81681,true,"");
    return out;
}
void offering() {
    require(gtauto::plain("00~case_lower~s~case_end~ Square")=="00s Square","the title's markup is taken out");
    // Bytes r, g, b: the title's own "red" paint is 9e0000.
    require(gtauto::colour_name(0xff00009e).rfind("Red #9E0000")!=std::string::npos,"red is called red");
    require(gtauto::colour_name(0xff0d0d0d).rfind("Black",0)==0&&gtauto::colour_name(0xffe6e6e6).rfind("White",0)==0,"black and white");
    const auto offer=gtauto::make_offer(7,9,parts_of_a_car());
    require(offer.shelves.size()==5,"washing, repair, wheels, paint and spoiler");
    require(gtauto::categories[offer.shelves[2].category].slot==0x5fbd8e4d,"wheels");
    require(offer.shelves[2].choices.size()==2&&offer.shelves[2].choices[0].name=="00s Square Rims","only what is sold, by name");
    const auto& paint=offer.shelves[3];
    require(gtauto::categories[paint.category].slot==gtauto::body_colour&&gtauto::categories[paint.category].kind==gtauto::Kind::paint_body,
            "Reference paint job is the title's body colour");
    require(paint.choices.size()==3&&paint.choices[0].name=="Red: Ash"&&paint.choices[1].name=="Red: Blaze"&&paint.choices[2].name=="Blue: Admiral",
            "by the title's own names, a row each, in the order of its families");
    require(offer.shelves[4].choices[0].name=="Unnamed 1"&&!offer.unnamed,"a part the title gives no name");
    require(gtauto::make_offer(7,9,{parts_of_a_car().back()}).unnamed,"no names at all: the text is not loaded");
}
GarageView car_view(const std::shared_ptr<const gtauto::Offer>& offer) {
    GarageView v{};
    v.available=v.parked=true;v.model=7;v.systems=gt_auto_bit;v.offer=offer;
    v.prices=std::make_shared<const money::Prices>(*money::read_prices(price_text));
    v.balance={7620,90383};v.car_value=42500;v.dirty=true;
    return v;
}
void pages() {
    const auto offer=std::make_shared<const gtauto::Offer>(gtauto::make_offer(7,9,parts_of_a_car()));
    auto view=car_view(offer);
    GarageMenu menu;
    const auto key=[&](MenuKey k){return menu.update(k,true,true,view);};
    key(MenuKey::gears);
    key(MenuKey::next);key(MenuKey::next);key(MenuKey::next);
    require(menu.panel().selected==3,"GT Auto is the hub's fourth row");
    key(MenuKey::accept);
    require(menu.panel().page==GaragePage::auto_menu,"GT Auto opens");
    auto wash=key(MenuKey::accept);
    require(wash&&wash->kind==GarageChange::Kind::wash,"the first row washes");
    key(MenuKey::next);key(MenuKey::next);key(MenuKey::accept);
    require(menu.panel().page==GaragePage::auto_items&&!menu.preview(),"the car's own tries nothing");
    key(MenuKey::right);
    require(menu.panel().selected==2,"ten at a time stops at the last row");
    require(menu.preview()==std::pair<unsigned,unsigned>{2,2},"the row highlighted is tried");
    const auto buy=key(MenuKey::accept);
    require(buy&&buy->kind==GarageChange::Kind::look&&buy->value==2&&buy->row==2,"Enter buys the row");
    view.parked=false;
    require(!key(MenuKey::accept),"nothing is bought on a moving car");
    view.parked=true;
    MenuPanel panel{};panel.garage=menu.panel();
    const auto text=encode_host_panel(panel,false);
    require(text.find("GT AUTO / WHEELS")!=std::string::npos,"the list's name");
    require(text.find("Cash $7,620   Bank $90,383")!=std::string::npos,"what there is to pay with");
    require(text.find("Zebra Rims")!=std::string::npos&&text.find("$3,500")!=std::string::npos,"Reference charge beside the rim");
    key(MenuKey::back);
    require(menu.panel().page==GaragePage::auto_menu&&menu.panel().selected==2,"back to the service it came from");
    key(MenuKey::back);
    require(menu.panel().page==GaragePage::hub&&menu.panel().selected==3,"and to the hub");
    // Without GT Auto the hub has its three rows.
    view.offer.reset();view.systems=1u<<unsigned(System::engine);
    key(MenuKey::next);
    require(menu.panel().selected==0,"three rows without GT Auto");
}
// A boat or a bike is sold no tuning part, but can still take off one it has.
void cars_only() {
    auto view=car_view({});
    view.systems=1u<<unsigned(System::engine);view.no_parts=true;
    GarageMenu menu;
    const auto key=[&](MenuKey k){return menu.update(k,true,true,view);};
    key(MenuKey::gears);key(MenuKey::accept);key(MenuKey::accept);
    require(menu.panel().page==GaragePage::parts,"the shelf opens");
    require(!key(MenuKey::accept),"nothing is sold");
    MenuPanel panel{};panel.garage=menu.panel();
    const auto text=encode_host_panel(panel,false);
    require(text.find("Tuning parts are sold for cars only")!=std::string::npos&&text.find("cars only")!=std::string::npos&&
        text.find("$2,500")==std::string::npos,"and it says so, with no price");
    view.car.owned=view.car.fitted=part_bit(category_parts(shop_categories(view.systems)[0],view.systems)[0]);
    require(key(MenuKey::accept).has_value(),"a part it already has comes off");
}
// The shop's part rows show what a part not yet owned costs.
void shop_rows() {
    GarageView view=car_view({});
    view.systems=1u<<unsigned(System::engine);
    GaragePanel g{};g.visible=true;g.page=GaragePage::parts;g.view=view;g.category=0;
    MenuPanel panel{};panel.garage=g;
    const auto text=encode_host_panel(panel,false);
    require(text.find("$2,500")!=std::string::npos,"NA stage 1 at the reference's price");
}
// Taking a choice off puts back every part it moved, not only its own slot's.
void putting_back() {
    using gtauto::Fitted;
    // Slot 1 rim, slots 5 and 6 colour parts, slot 9 a trim the bumper (slot 8) removes.
    const Fitted own{{1,10},{5,50},{6,60},{8,80},{9,90}};
    // A layout: not kept itself, two colour parts swapped and one added in slot 7.
    const Fitted layout{{1,10},{5,51},{6,61},{7,71},{8,80},{9,90}};
    auto need=gtauto::undo(own,layout);
    require(need.fit==std::vector<uint32_t>{50,60}&&need.remove==std::vector<uint32_t>{71},
            "the old colour parts go back; only the one in an empty slot is taken off");
    require(gtauto::undo(own,own).done(),"nothing to do on the car as it was");
    const Fitted bumper{{1,10},{5,50},{6,60},{8,81}};
    need=gtauto::undo(own,bumper);
    require(need.fit==std::vector<uint32_t>{80,90}&&need.remove.empty(),"the bumper and the trim it pushed out");
    require(gtauto::displaced(own,bumper,8)==Fitted{{9,90}},"the trim is what the bumper pushed out");
    require(gtauto::displaced(own,layout,99)==Fitted{{5,50},{6,60},{7,0}},"a layout's parts, and the slot it filled");
    Fitted kept{{5,50}};
    gtauto::keep_first(kept,{{5,51},{9,90}});
    require(kept==Fitted{{5,50},{9,90}},"what a slot lost first is the car's own");
    require(gtauto::as_before(layout,{{5,50},{6,60},{7,0}})==own,"the car's own, from the car as it is now");

    GarageBook cars;
    require(edit_car(cars,7,[](CarRecord& car){car.looks[0x9377c44b]={0x7add2418,0,{{5,50},{7,0}}};}),"a look with what it moved");
    const auto text=write_garage(cars);
    require(text.find("look 9377c44b 7add2418 0 5:32 7:0\n")!=std::string::npos,"written beside the look");
    require(read_garage(text)==cars,"and read back");
    require(!read_garage("motorsport-garage-v1\ncar 1 A\nlook 1 2 0 5\n"),"a part without a slot is refused");
    require(!read_garage("motorsport-garage-v1\ncar 1 A\nlook 1 2 0 0:5\n"),"a slot of 0 is refused");
    require(!read_garage("motorsport-garage-v1\ncar 1 A\nlook 1 2 0 5:6x\n"),"a strange part is refused");
}
}
int main() {
    charges();paying();ledger();reading();bundles();shops();the_rest();title_shop();repairs();painting();offering();pages();cars_only();shop_rows();putting_back();
    std::cout<<"gt auto tests passed\n";
}

#pragma once
// The title's own shop, read from its memory: which parts it sells, their
// names and paint colours, for GT Auto's lists. Nothing is written. Layout in
// docs/GAME_SHOP.md. The reader is a callable `bool(uintptr_t, void*, size_t)`
// so the tests can stand in for it.
#include "parts_probe.hpp"
#include "shop_rules.hpp"
#include "swatches.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace motorsport::shop {
using parts::get;
inline constexpr uintptr_t items_rva=0x0abb9aa8,names_rva=0x0abb75a0,text_rva=0x0ab44380,paints_rva=0x0a922f70;
// A buying cost is paid in items; cash is one of them. The rows that take a
// slot back to stock have a cost of their own kind.
inline constexpr uint32_t stock_cost=0x039094f0;
// Which items the player has unlocked and may see, a byte each.
inline constexpr uintptr_t unlocks_rva=0x0a922f90;
inline constexpr uint8_t unlocked_bit=2,visible_bit=4;
inline constexpr uint32_t max_unlock_slots=1u<<17;
inline constexpr uint32_t cash_cost=0xc96fec6b,cash_item=0x7c407083,name_label=0x73186832,paint_trait=0x03;
// A colour, a finish or a rim layout: fitting it fits the parts it lists, and
// the car does not keep the item itself.
inline constexpr uint32_t bundle_trait=0x1b,max_bundle=64;
// Lists of the title's parts by slot, one for each kind; this one is of worn
// and damaged parts, which its shops take off.
inline constexpr uintptr_t slot_kinds_rva=0x0a922f48;
inline constexpr uint32_t worn_kind=0xab826b2a,max_slot_kinds=4096,max_kind_items=8192;
// The kinds of shop a part can be sold by, a bit each.
inline constexpr int shop_kinds=44;
// The text file the vehicle parts' names are in; the game loads it for its own
// shop only.
inline constexpr uint32_t part_names_block=0x990cafbc;
inline constexpr uint32_t max_priced=65535,max_tables=16384,max_table_groups=65536,max_paints=65536;

struct Part {
    uint32_t item{},slot{},key{},paint{};
    // What the title's menu groups it by: a colour's family.
    uint32_t category{};
    uint64_t sellers{};
    // What a Flip turns this colour to; and the finish this is, or is shown in.
    uint32_t second{};
    std::optional<swatches::Finish> finish;
    // The parts a bundle fits.
    std::vector<uint32_t> children;
    // In cash; 0 when it has no price, or one that cannot be read.
    int price{};
    bool sold{},coloured{};
    std::string name;
    // The title lists it at all, and will not yet sell it: its unlock table.
    bool shown{true},locked{};
    // A colour's own value, that of the first paint it fits.
    std::optional<uint32_t> raw{};
    // The title's discounts that reach it.
    std::vector<uint32_t> rules{};
};

// Whether any mod shop lists it: not one for no shop, nor only for Pay 'n' Spray.
inline bool in_mod_shop(const Part& part) noexcept {return (part.sellers&mod_shop_kinds)!=0;}
// Whether a kind of shop sells it (f1_54ac76, docs/SHOP_CODE.md): each has its
// own list, and all but kind 42 the two common ones; kind 40 a third. Kinds 40
// and 41 have their own list only of kits and curated liveries.
inline bool sold_here(const Part& part,int kind) noexcept {
    if(kind<0||kind>=shop_kinds)return true;
    const auto by=[&part](int k){return (part.sellers>>k&1)!=0;};
    const bool whole=part.slot==0x805d8f10||part.slot==0x9bbfb64c||part.slot==0x8a4a3454;
    if(kind==42||(whole&&(kind==40||kind==41)))return by(kind);
    return by(kind)||by(11)||by(16)||(kind==40&&by(2));
}
// The title's script threads: a slot's script pointer is at +0x2b8 of its
// thread. The mod shops run one script.
inline constexpr uintptr_t thread_count_rva=0x098c1840,threads_rva=0x098c1848;
inline constexpr uint32_t shop_script=0x9866af61,max_threads=4096;
template<class Read> bool shop_running(Read&& read,uintptr_t image) {
    uint32_t count{};uintptr_t table{};
    if(!get(read,image+thread_count_rva,count)||count>max_threads||!get(read,image+threads_rva,table)||!table)return false;
    for(uint32_t i=0;i<count;++i){
        uint32_t id{},script{};uintptr_t thread{};
        if(get(read,table+uintptr_t(i)*16,id)&&id&&get(read,table+uintptr_t(i)*16+8,thread)&&thread&&
           get(read,thread+0x2b8,script)&&script==shop_script)return true;
    }
    return false;
}
// The shop script's stat card: its five values are lists of five whole numbers,
// 0 to 100, in the title's script memory. A list there is a header of its class,
// how many, the element size and the title's list of numbers, then the numbers.
// The card's is held more than once, so the values most held are the card's.
inline constexpr uintptr_t script_heap_rva=0x0abce1e8,list_class_rva=0x0abc4750,numbers_rva=0x0abc4288;
inline constexpr size_t script_heap_size=0x1000000,heap_step=0x10000;
using CardValues=std::array<int,5>;
template<class Read> std::optional<CardValues> card_values(Read&& read,uintptr_t image) {
    uintptr_t heap{};
    if(!get(read,image+script_heap_rva,heap)||!heap)return {};
    std::map<CardValues,int> held;
    std::vector<uint8_t> block(heap_step+0x40);
    for(size_t at=0;at<script_heap_size;at+=heap_step){
        // The part in use is read; past it there is nothing to read.
        const bool whole=read(heap+at,static_cast<void*>(block.data()),block.size());
        if(!whole&&!read(heap+at,static_cast<void*>(block.data()),heap_step))break;
        const size_t end=whole?heap_step:heap_step-0x40;
        for(size_t i=0;i<end;i+=8){
            uint64_t kind{},list{};uint32_t count{},room{};
            std::memcpy(&kind,block.data()+i,8);
            if(kind!=image+list_class_rva)continue;
            std::memcpy(&count,block.data()+i+8,4);std::memcpy(&room,block.data()+i+12,4);std::memcpy(&list,block.data()+i+0x20,8);
            if(count!=5||room!=5||list!=image+numbers_rva)continue;
            CardValues values{};
            std::memcpy(values.data(),block.data()+i+0x28,sizeof(values));
            if(std::all_of(values.begin(),values.end(),[](int v){return v>=0&&v<=100;})&&values!=CardValues{})++held[values];
        }
    }
    std::optional<CardValues> out;int most=1;
    for(const auto& [values,times]:held)if(times>most){most=times;out=values;}
    // Held once each: none can be told to be the card's, unless there is one.
    if(!out&&held.size()==1)out=held.begin()->first;
    return out;
}
// The first record of `size` bytes whose leading hash is `key`, in an array
// sorted by it; 0 when there is none.
template<class Read> uintptr_t find_sorted(Read&& read,uintptr_t array,uint32_t count,size_t size,uint32_t key) {
    uint32_t low=0,high=count;
    while(low<high){
        const uint32_t middle=low+(high-low)/2;
        uint32_t hash{};
        if(!get(read,array+uintptr_t(middle)*size,hash))return 0;
        if(hash==key)return array+uintptr_t(middle)*size;
        if(hash<key)low=middle+1;else high=middle;
    }
    return 0;
}
// What the game asks for this item: nothing when it does not sell it, 0 when it
// does but the amount cannot be read.
template<class Read> std::optional<int> price_of(Read&& read,uintptr_t image,uint32_t key,uint32_t wanted=cash_cost) {
    uintptr_t database{};
    if(!key||!get(read,image+items_rva,database)||!database)return {};
    for(const uintptr_t at:{uintptr_t(0x30),uintptr_t(0x48)}){
        uintptr_t array{};uint16_t count{};
        if(!get(read,database+at,array)||!array||!get(read,database+at+8,count))continue;
        const uintptr_t record=find_sorted(read,array,count,40,key);
        uintptr_t costs{};uint16_t many{};
        if(!record||!get(read,record+0x18,costs)||!costs||!get(read,record+0x20,many))continue;
        for(uint32_t i=0;i<many&&i<8;++i){
            const uintptr_t cost=costs+uintptr_t(i)*0x30;
            uint32_t kind{};
            if(!get(read,cost,kind)||kind!=wanted)continue;
            uintptr_t items{};uint16_t kinds{};
            if(get(read,cost+0x10,items)&&items&&get(read,cost+0x18,kinds))
                for(uint32_t k=0;k<kinds&&k<8;++k){
                    uint32_t item{},amount{};
                    if(get(read,items+uintptr_t(k)*8,item)&&item==cash_item&&get(read,items+uintptr_t(k)*8+4,amount)&&
                       amount<=100'000'000u)return int(amount);
                }
            return 0;
        }
    }
    return {};
}
// Whether the game prices this item in cash.
template<class Read> bool priced(Read&& read,uintptr_t image,uint32_t key) {return price_of(read,image,key).has_value();}
// The label of an item's shop name; 0 when it has none.
template<class Read> uint32_t name_of(Read&& read,uintptr_t image,uint32_t key) {
    uintptr_t manager{},array{},entries{};uint16_t count{},many{};
    if(!key||!get(read,image+names_rva,manager)||!manager||!get(read,manager+0x110,array)||!array||
       !get(read,manager+0x118,count))return 0;
    const uintptr_t record=find_sorted(read,array,count,0x30,key);
    if(!record||!get(read,record+0x10,entries)||!entries||!get(read,record+0x18,many))return 0;
    for(uint32_t i=0;i<many&&i<4;++i){
        uint32_t kind{},label{};uintptr_t values{};uint16_t size{};
        if(get(read,entries+uintptr_t(i)*0x18,kind)&&kind==name_label&&get(read,entries+uintptr_t(i)*0x18+8,values)&&
           values&&get(read,entries+uintptr_t(i)*0x18+0x10,size)&&size&&get(read,values,label))return label;
    }
    return 0;
}
// The loaded text of each wanted label. A label whose text file is not loaded
// is not in the result.
template<class Read> std::map<uint32_t,std::string> texts(Read&& read,uintptr_t image,const std::set<uint32_t>& wanted) {
    std::map<uint32_t,std::string> out;
    const uintptr_t pool=image+text_rva;
    uintptr_t data{},used{};uint32_t stride{},count{};
    if(wanted.empty()||!get(read,pool+0x38,data)||!data||!get(read,pool+0x40,stride)||!stride||
       !get(read,pool+0x44,count)||count>max_tables||!get(read,pool+0x60,used)||!used)return out;
    std::vector<uint8_t> raw;
    for(uint32_t i=0;i<count&&out.size()<wanted.size();++i){
        uint8_t bits{};
        if(!get(read,used+(i>>3),bits)||!(bits>>(i&7)&1))continue;
        uintptr_t entry{},table{},groups_at{};uint32_t groups{};
        if(!get(read,data+uintptr_t(i)*stride,entry)||!entry||!get(read,entry,table)||!table||
           !get(read,table,groups)||!groups||groups>max_table_groups||!get(read,table+8,groups_at)||!groups_at)continue;
        for(uint32_t k=0;k<groups;++k){
            raw.resize(0x110);
            if(!read(groups_at+uintptr_t(k)*0x110,static_cast<void*>(raw.data()),raw.size()))break;
            for(int e=0;e<16;++e){
                if(raw[size_t(e)]&0x80)continue;
                uint32_t label{};uintptr_t value{},at{};
                std::memcpy(&label,raw.data()+0x10+16*e,4);
                if(!wanted.count(label)||out.count(label))continue;
                std::memcpy(&value,raw.data()+0x18+16*e,8);
                if(!value||!get(read,value+8,at)||!at)continue;
                std::string text;
                char c{};
                while(text.size()<120&&get(read,at+text.size(),c)&&c)text+=c;
                if(!text.empty())out.emplace(label,std::move(text));
            }
        }
    }
    return out;
}
// The price of a row of the title's menu that fits no part of its own: taking
// a slot back to stock, or a restore.
template<class Read> std::optional<int> row_price(Read&& read,uintptr_t image,uint32_t key) {
    if(const auto back=price_of(read,image,key,stock_cost))return back;
    return price_of(read,image,key);
}
// The unlock byte of each wanted key; a key the table does not have is not in
// the result. Nothing at all when the table cannot be read.
template<class Read> std::optional<std::map<uint32_t,uint8_t>> unlock_flags(Read&& read,uintptr_t image,const std::set<uint32_t>& wanted) {
    uintptr_t head{},slots{};uint32_t capacity{};
    if(!get(read,image+unlocks_rva,head)||!head||!get(read,head,capacity)||!capacity||capacity>max_unlock_slots||
       !get(read,head+8,slots)||!slots)return {};
    std::vector<uint8_t> table(size_t(capacity)*16);
    if(!read(slots,static_cast<void*>(table.data()),table.size()))return {};
    std::map<uint32_t,uint8_t> out;
    for(uint32_t i=0;i<capacity;++i){
        uint32_t key{};uintptr_t at{};uint8_t flags{};
        std::memcpy(&key,table.data()+size_t(i)*16,4);
        if(!key||!wanted.count(key))continue;
        std::memcpy(&at,table.data()+size_t(i)*16+8,8);
        if(at&&get(read,at,flags))out.emplace(key,flags);
    }
    return out;
}
// The title's discounts: what each takes off, and which of the wanted items
// each reaches. Whether one is on now only the title can say.
struct Discounts {
    std::map<uint32_t,float> factor;
    std::map<uint32_t,std::vector<uint32_t>> of;
};
inline constexpr uint16_t max_discounts=256;
template<class Read> Discounts discounts(Read&& read,uintptr_t image,const std::set<uint32_t>& wanted) {
    Discounts out;
    uintptr_t database{},rules{},items{};uint16_t many{},count{};
    if(!get(read,image+items_rva,database)||!database||!get(read,database+0x78,rules)||!rules||!get(read,database+0x80,many)||
       many>max_discounts||!get(read,database+0x90,items)||!items||!get(read,database+0x98,count))return out;
    for(uint16_t i=0;i<many;++i){
        const uintptr_t rule=rules+uintptr_t(i)*0x48;
        uint32_t key{};uintptr_t kinds{},values{};uint16_t size{},pairs{};
        if(!get(read,rule,key)||!get(read,rule+0x20,kinds)||!get(read,rule+0x28,size)||!get(read,rule+0x30,values)||
           !get(read,rule+0x38,pairs)||!pairs||!values)continue;
        bool parts=false;
        for(uint16_t k=0;k<size&&k<8;++k){uint32_t kind{};parts|=get(read,kinds+uintptr_t(k)*4,kind)&&(kind==cash_cost||kind==stock_cost);}
        float factor{};
        if(parts&&get(read,values+4,factor)&&factor>=0.f&&factor<1.f)out.factor.emplace(key,factor);
    }
    std::vector<uint8_t> table(size_t(count)*0x20);
    if(table.empty()||!read(items,static_cast<void*>(table.data()),table.size()))return out;
    for(size_t i=0;i<count;++i){
        uint32_t key{};uintptr_t list{};uint16_t size{};
        std::memcpy(&key,table.data()+i*0x20,4);
        if(!wanted.count(key))continue;
        std::memcpy(&list,table.data()+i*0x20+0x10,8);std::memcpy(&size,table.data()+i*0x20+0x18,2);
        for(uint16_t k=0;list&&k<size&&k<16;++k){
            uint32_t rule{};
            if(get(read,list+uintptr_t(k)*4,rule)&&out.factor.count(rule))out.of[key].push_back(rule);
        }
    }
    return out;
}
// Every paint's colour, by its hash (RGBA as the title holds it).
template<class Read> std::map<uint32_t,uint32_t> paint_colours(Read&& read,uintptr_t image) {
    std::map<uint32_t,uint32_t> out;
    uintptr_t head{},heap{},list{};uint32_t total{};
    if(!get(read,image+paints_rva,head)||!get(read,image+parts::database_rva,heap)||!head||!heap||
       !get(read,head+0x14,total)||total>max_paints||!get(read,head+0x18,list)||!list)return out;
    for(uint32_t i=0;i<total;++i){
        uint32_t offset{},hash{},colour{};uintptr_t meta{};
        if(get(read,list+uintptr_t(i)*4,offset)&&offset&&get(read,heap+offset+0x20,hash)&&hash&&
           get(read,heap+offset+0x10,meta)&&meta&&get(read,meta+0x14,colour))out.emplace(hash,colour);
    }
    return out;
}
// What a list of hashes at +0x14 (how many) and +0x18 of a record holds.
template<class Read> std::vector<uint32_t> hashes_at(Read&& read,uintptr_t record,uint32_t most) {
    std::vector<uint32_t> out;
    uint32_t count{};uintptr_t list{};
    if(!get(read,record+0x14,count)||!count||count>most||!get(read,record+0x18,list)||!list)return out;
    for(uint32_t i=0;i<count;++i){
        uint32_t hash{};
        if(!get(read,list+uintptr_t(i)*4,hash))return {};
        if(hash)out.push_back(hash);
    }
    return out;
}
// The title's parts of one kind in one slot.
template<class Read> std::vector<uint32_t> kind_items(Read&& read,uintptr_t image,uint32_t kind,uint32_t slot) {
    const uintptr_t record=parts::find_record(read,image,slot_kinds_rva,kind);
    uintptr_t meta{},list{};uint32_t count{};
    if(!record||!get(read,record+0x10,meta)||!meta||!get(read,meta+0x14,count)||count>max_slot_kinds||
       !get(read,meta+0x18,list)||!list)return {};
    for(uint32_t i=0;i<count;++i){
        uint32_t at{};
        if(get(read,list+uintptr_t(i)*0x20+8,at)&&at==slot)return hashes_at(read,list+uintptr_t(i)*0x20,max_kind_items);
    }
    return {};
}
// What the lists need of each of a kit's parts in the wanted slots. Names are
// left empty when their text file is not loaded.
template<class Read> std::vector<Part> kit_parts(Read&& read,uintptr_t image,uint32_t kit,const std::set<uint32_t>& slots) {
    std::vector<Part> out;
    const auto offered=parts::kit_items(read,image,kit);
    if(offered.empty())return out;
    const auto colours=paint_colours(read,image);
    uintptr_t head{},heap{},list{};uint32_t total{};
    if(!get(read,image+parts::catalog_rva,head)||!get(read,image+parts::database_rva,heap)||!head||!heap||
       !get(read,head+0x14,total)||total>parts::max_items||!get(read,head+0x18,list)||!list)return out;
    const auto colour_of=[&colours](const parts::Item& from)->std::optional<uint32_t>{
        for(const auto& trait:from.traits)
            if(trait.id==paint_trait&&trait.has_data){
                uint32_t first{},second{};
                std::memcpy(&first,trait.data.data()+0x14,4);std::memcpy(&second,trait.data.data()+0x18,4);
                if(const auto at=colours.find(first?first:second);at!=colours.end())return at->second;
            }
        return {};
    };
    const auto swatches=swatches::read_tables(read,image);
    // What a bundle lists; some list another bundle, whose parts are meant.
    const auto fits=[&](auto&& self,const parts::Item& from,int depth,std::vector<uint32_t>& to)->bool{
        for(const auto& trait:from.traits){
            if(trait.id!=bundle_trait||!trait.has_data)continue;
            uint32_t count{};uintptr_t list_at{};
            std::memcpy(&count,trait.data.data()+0x14,4);std::memcpy(&list_at,trait.data.data()+0x18,8);
            if(count>max_bundle)return false;
            for(uint32_t k=0;k<count;++k){
                uint32_t hash{};parts::Item child{};std::vector<uint32_t> inner;
                if(!get(read,list_at+uintptr_t(k)*4,hash))return false;
                if(!hash)continue;
                const uintptr_t record=depth<3?parts::find_record(read,image,parts::catalog_rva,hash):0;
                if(record&&parts::read_item(read,image,record,child)&&!self(self,child,depth+1,inner))return false;
                if(inner.empty())to.push_back(hash);else to.insert(to.end(),inner.begin(),inner.end());
            }
        }
        return true;
    };
    std::map<uint32_t,std::optional<uint32_t>> child_colours;
    std::vector<uint32_t> labels;
    std::set<uint32_t> wanted;
    parts::Item item{};
    for(uint32_t i=0;i<total;++i){
        uint32_t offset{},hash{},slot{};uintptr_t meta{};
        if(!get(read,list+uintptr_t(i)*4,offset)||!offset||!get(read,heap+offset+0x20,hash)||!offered.count(hash)||
           !get(read,heap+offset+0x10,meta)||!meta||!get(read,meta+0x0c,slot)||!slots.count(slot)||
           !parts::read_item(read,image,heap+offset,item))continue;
        Part part{};
        part.item=item.hash;part.slot=item.slot;
        (void)get(read,meta+0x10,part.key);
        const auto price=price_of(read,image,part.key);
        part.sold=price.has_value();part.price=price.value_or(0);
        part.category=item.category;
        if(get(read,meta+0x40,part.sellers))part.sellers&=(uint64_t{1}<<shop_kinds)-1;
        auto colour=colour_of(item);
        if(!fits(fits,item,0,part.children))part.children.clear();
        if(const auto at=swatches.finishes.find(part.key);at!=swatches.finishes.end())part.finish=at->second;
        if(const auto at=swatches.colours.find(part.key);at!=swatches.colours.end()){
            colour=at->second.tint;part.second=at->second.second;
            if(at->second.mask)part.finish=swatches::Finish{at->second.mask,swatches::Blend::mask,1.f,0.f};
            if(const auto in=swatches.finishes.find(at->second.finish);in!=swatches.finishes.end())part.finish=in->second;
        }
        // Without a swatch of its own, the colour of the first part it fits.
        if(!part.children.empty()){
            const auto [known,fresh]=child_colours.try_emplace(part.children.front());
            if(fresh){
                parts::Item child{};
                const uintptr_t record=parts::find_record(read,image,parts::catalog_rva,known->first);
                if(record&&parts::read_item(read,image,record,child))known->second=colour_of(child);
            }
            part.raw=known->second;
            if(!colour)colour=known->second;
        }
        if(colour){part.paint=*colour;part.coloured=true;}
        const uint32_t label=name_of(read,image,part.key);
        if(label)wanted.insert(label);
        labels.push_back(label);
        out.push_back(std::move(part));
    }
    const auto found=texts(read,image,wanted);
    for(size_t i=0;i<out.size();++i)
        if(const auto at=found.find(labels[i]);at!=found.end())out[i].name=at->second;
    std::set<uint32_t> keys;
    for(const auto& p:out)keys.insert(p.key);
    if(const auto flags=unlock_flags(read,image,keys);flags&&!flags->empty())for(auto& p:out){
        const auto at=flags->find(p.key);
        p.shown=at!=flags->end()&&(at->second&visible_bit);
        p.locked=at!=flags->end()&&!(at->second&unlocked_bit);
    }
    const auto off=discounts(read,image,keys);
    for(auto& p:out)if(const auto at=off.of.find(p.key);at!=off.of.end())p.rules=at->second;
    return out;
}
// What the shop needs beside the parts, read once with them.
struct Extras {
    // Back to stock or to nothing, by slot, and the discounts on that row.
    struct Row {int price{};std::vector<uint32_t> rules;};
    std::map<uint32_t,Row> stock;
    Row none,finish;
    // Each restore's price, by its slot.
    std::map<uint32_t,int> restores;
    std::map<uint32_t,float> discounts;
    // The labels of the goals, as loaded text; empty while it is not.
    std::map<uint32_t,std::string> goal_texts;
    // The kinds of shop the car suits, a bit each.
    uint64_t suits{};
};
template<class Read> uint64_t kit_suits(Read&& read,uintptr_t image,uint32_t kit) {
    const uintptr_t record=parts::find_record(read,image,parts::kits_rva,kit);
    uintptr_t meta{};uint64_t mask{};
    if(!record||!get(read,record+0x10,meta)||!meta||!get(read,meta+0xb8,mask))return 0;
    return mask&((uint64_t{1}<<shop_kinds)-1);
}
template<class Read> Extras read_extras(Read&& read,uintptr_t image,uint32_t kit) {
    Extras out;
    std::set<uint32_t> keys{none_row,restore_finish_row},labels;
    for(const auto& [slot,key]:stock_rows)keys.insert(key);
    const auto off=discounts(read,image,keys);
    out.discounts=off.factor;
    const auto row=[&](uint32_t key){
        Extras::Row made{row_price(read,image,key).value_or(0),{}};
        if(const auto at=off.of.find(key);at!=off.of.end())made.rules=at->second;
        return made;
    };
    for(const auto& [slot,key]:stock_rows)out.stock.emplace(slot,row(key));
    out.none=row(none_row);out.finish=row(restore_finish_row);
    for(const auto& restore:restores)if(const auto price=row_price(read,image,restore.key))out.restores.emplace(restore.slot,*price);
    for(const auto& [key,label]:goals)labels.insert(label);
    out.goal_texts=texts(read,image,labels);
    out.suits=kit_suits(read,image,kit);
    return out;
}
// One reading of the title for a car's shop.
struct ShopData {std::vector<Part> parts;Extras extras;};
// Keeps only the discounts that reach something for sale here, as the title is
// asked about each of them.
inline void prune_discounts(ShopData& data) {
    std::set<uint32_t> used;
    for(const auto& part:data.parts)used.insert(part.rules.begin(),part.rules.end());
    auto& e=data.extras;
    for(const auto& [slot,row]:e.stock)used.insert(row.rules.begin(),row.rules.end());
    used.insert(e.none.rules.begin(),e.none.rules.end());used.insert(e.finish.rules.begin(),e.finish.rules.end());
    std::erase_if(e.discounts,[&used](const auto& rule){return !used.count(rule.first);});
}
// How worn the title holds a part to be, 0 to 5; -1 when it says nothing
// (f1_54942b).
inline constexpr uint32_t worn_list=0x395fbde4,grade_list=0xd22d410f,stands_for_list=0x751f7d3b;
template<class Read> int wear_grade(Read&& read,uintptr_t image,uint32_t slot,uint32_t item) {
    const auto listed=kind_items(read,image,worn_list,slot);
    for(const uint32_t at:listed)if(at==item)return 3;
    const auto grade=kind_items(read,image,grade_list,item);
    switch(grade.empty()?0u:grade.front()){
    case 0x61cf93d6:return 0;
    case 0x518e5c1c:return 1;
    case 0xcc751d74:return 2;
    case 0x4f9263bb:return 3;
    case 0x68090f3c:return 4;
    case 0x9a9fd3df:return 5;
    default:return -1;
    }
}
// Whether what a restore's slot stands for is worn on a car with `on` in its
// slots: the part there, else that of a slot it stands for, three steps at most
// (f1_5494de).
template<class Read> bool restorable(Read&& read,uintptr_t image,uint32_t slot,const std::map<uint32_t,uint32_t>& on) {
    const auto in=[&on](uint32_t at){const auto it=on.find(at);return it==on.end()?0u:it->second;};
    uint32_t at=slot,item=in(at);
    for(int step=0;step<3&&!item;++step){
        // The bumpers stand for the bodywork where their trim is painted.
        if(at==0xa308ca35)at=in(0x18ec47fb)==0x3a5e7f0c?0xfde34ad2:0x75939b79;
        else if(at==0x76cb71b7)at=in(0x0c11ae5a)==0xb0ce883c?0xfde34ad2:0x75939b79;
        else {const auto next=kind_items(read,image,stands_for_list,at);at=next.empty()?0u:next.front();}
        if(!at)return false;
        item=in(at);
    }
    return item&&wear_grade(read,image,at,item)>1;
}
}

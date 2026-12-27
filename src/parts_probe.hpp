#pragma once
// Read-only listing of the title's own vehicle parts: every item in its mod
// catalog and the ones on one car (component slot 30). Nothing is written.
// Layout from the title's part lookups; see docs/NATIVE_PARTS.md. The reader is
// a callable `bool(uintptr_t, void*, size_t)` so the tests can stand in for it.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace motorsport::parts {
// Offsets from the image base: pointers to the item catalog and to the heap its
// 32-bit offsets are measured from.
inline constexpr uintptr_t catalog_rva=0x0ab83eb8, database_rva=0x0ab83ec0;
inline constexpr uint32_t max_items=262144, max_traits=64, max_fitted=256;
// Bytes of a trait's data object that are kept.
inline constexpr size_t trait_bytes=0x60;
// The slots whose every item is listed with its data: joaat of ENGINE,
// TRANSMISSION, EXHAUST, INTAKES, SUSPENSION, SUSPENSION_FRONT,
// SUSPENSION_REAR, WHEEL_CAMBER, WHEEL_CAMBER_FRONT, WHEEL_CAMBER_REAR,
// BRAKES, BRAKEDISCS, CALIPERS, CALIPERS_REAR, WEIGHT, TYRES, TYRES_REAR,
// BOOST, STEERING, BODY_ARMOUR, TYRE_ARMOUR and WHEELS.
// The last 21 are slots with effects whose names are not known.
inline constexpr std::array<uint32_t,43> wanted_slots{0x1324c9da,0x03bc4fb4,0x80116e55,0xba5dedee,0xe6de018f,
    0x5dabd1fe,0xd2ba6a19,0x22102152,0xf75a745a,0x96c92330,0x3a25339a,0x814a6407,0xe2f7859b,0xc98dbea6,
    0x9c0e774c,0x85be39be,0xcdad26d9,0xcf237743,0x74d5e091,0x76694229,0xc496b855,0x975ac445,
    0xda2aa669,0xfb1f80ff,0x40665bb5,0x4c41a65e,0xf6a0ea1c,0x33f08f0e,0x0cf69c88,0xa4ad2aca,0x235e97c9,
    0x6d5207fa,0x3850b474,0x8a9adbb6,0x2b3e2378,0x3be36a74,0x53964537,0xeff9f698,0x895fe9cb,0x21637767,
    0x845694ee,0x473253ea,0x1c9dd6fe};
// In other slots only the first items showing a kind of trait keep their data.
inline constexpr int samples_per_kind=2;
inline constexpr size_t max_listing=48u<<20;

struct Trait {
    uint32_t id{};
    // The data object's table of functions, as an offset from the image base:
    // it names the kind of data. 0 when there is no data object.
    uintptr_t table_rva{};
    std::array<uint8_t,trait_bytes> data{};
    bool has_data{};
};
struct Item {
    uint32_t hash{},slot{},category{};
    std::vector<Trait> traits;
};

template<class Read,class T> bool get(Read&& read,uintptr_t address,T& out) {
    return address&&read(address,static_cast<void*>(&out),sizeof(T));
}

// One item record. False when it cannot be read or is not marked valid.
template<class Read> bool read_item(Read&& read,uintptr_t image,uintptr_t record,Item& out) {
    uint8_t valid{},start{},id_units{};uint32_t total{};uintptr_t meta{},ids{},entries{};
    if(!get(read,record+0x19,valid)||valid!=1||!get(read,record+0x20,out.hash))return false;
    out.slot=out.category=0;out.traits.clear();
    if(get(read,record+0x10,meta)&&meta){
        (void)get(read,meta+0x0c,out.slot);
        (void)get(read,meta+0x18,out.category);
    }
    if(!get(read,record+0x2c,total)||!get(read,record+0x70,start)||!get(read,record+0x71,id_units)||
       !get(read,record+0x50,ids)||!get(read,record+0x30,entries)||total<=start||total-start>max_traits||!ids||!entries)
        return true;
    for(uint32_t i=0;i<total-start;++i){
        Trait t{};
        if(!get(read,ids+uintptr_t(id_units)*4+i*4,t.id))break;
        uintptr_t entry{},object{},table{};
        if(get(read,entries+(uintptr_t(start)+i)*8,entry)&&entry&&get(read,entry+0x10,object)&&object&&
           get(read,object,table)&&table>=image){
            t.table_rva=table-image;
            t.has_data=read(object,static_cast<void*>(t.data.data()),t.data.size());
        }
        out.traits.push_back(t);
    }
    return true;
}

inline void hex32(std::ostream& out,uint32_t value) {
    static constexpr char digits[]="0123456789abcdef";
    for(int shift=28;shift>=0;shift-=4)out<<digits[(value>>shift)&15];
}
// One line: item,slot,category,traits where each trait is id:table:data.
inline void write_item(std::ostream& out,const Item& item,bool data) {
    hex32(out,item.hash);out<<',';hex32(out,item.slot);out<<',';hex32(out,item.category);out<<',';
    for(size_t i=0;i<item.traits.size();++i){
        const auto& t=item.traits[i];
        if(i)out<<';';
        out<<std::hex<<t.id<<':'<<t.table_rva<<std::dec;
        if(!data||!t.has_data)continue;
        out<<':';
        static constexpr char digits[]="0123456789abcdef";
        for(const uint8_t b:t.data)out<<digits[b>>4]<<digits[b&15];
    }
    out<<'\n';
}

// An upgrade part names a set of effects: trait 0x36, the word at +0x10.
inline constexpr uint32_t effect_trait=0x36;
inline uint32_t effect_named(const Trait& t) noexcept {
    uint32_t key{};
    if(t.id==effect_trait&&t.has_data)std::memcpy(&key,t.data.data()+0x10,sizeof(key));
    return key;
}
// A camber part's angle: trait 0x82, the float at +0x30. NaN for other parts.
inline constexpr uint32_t camber_trait=0x82;
inline float camber_of(const Item& part) noexcept {
    for(const auto& t:part.traits)
        if(t.id==camber_trait&&t.has_data){
            float angle{};std::memcpy(&angle,t.data.data()+0x30,sizeof(angle));return angle;
        }
    return std::numeric_limits<float>::quiet_NaN();
}

// Every item of the catalog. `count` is how many were listed, `total` how many
// the catalog says it has. `named` gets the effect sets the parts of the wanted
// slots name.
template<class Read> std::string list_catalog(Read&& read,uintptr_t image,size_t& count,uint32_t& total,
                                              std::set<uint32_t>* named=nullptr) {
    count=0;total=0;
    uintptr_t head{},heap{},list{};
    if(!get(read,image+catalog_rva,head)||!get(read,image+database_rva,heap)||!head||!heap||
       !get(read,head+0x14,total)||!total||total>max_items||!get(read,head+0x18,list)||!list)return {};
    std::ostringstream out;out<<"item,slot,category,traits\n";
    Item item{};std::map<std::pair<uint32_t,uint32_t>,int> shown;
    for(uint32_t i=0;i<total;++i){
        uint32_t offset{};
        if(!get(read,list+uintptr_t(i)*4,offset)||!offset||!read_item(read,image,heap+offset,item))continue;
        bool data=std::find(wanted_slots.begin(),wanted_slots.end(),item.slot)!=wanted_slots.end();
        if(data&&named)for(const auto& t:item.traits)if(const uint32_t key=effect_named(t))named->insert(key);
        for(const auto& t:item.traits){
            auto& n=shown[{uint32_t(t.table_rva),t.id}];
            if(n<samples_per_kind){data=true;++n;}
        }
        write_item(out,item,data);++count;
        if(size_t(out.tellp())>max_listing)break;
    }
    return out.str();
}

// The title's registry of effect sets: groups of 16 slots, 16 control bytes
// (top bit: empty) then 16 pairs of key and place in the list of sets.
inline constexpr uintptr_t sets_rva=0x08fe66b8, groups_count_rva=0x08fe66c8, groups_rva=0x08fe66d0;
inline constexpr uint32_t max_groups=65536, max_effects=64, max_records=64;
// An effect that changes named figures of the car, and one that picks which
// figures to change first (the suspension's).
inline constexpr uint32_t figure_effect=0xe6ce26ea, pick_effect=0x634dea4c;
// The tyre compounds' effect: laid out as the picking one.
inline constexpr uint32_t tyre_effect=0xd60b2cf7;

template<class Read> uintptr_t find_set(Read&& read,uintptr_t image,uint32_t key) {
    uint32_t groups{};uintptr_t at{},sets{};
    if(!get(read,image+groups_count_rva,groups)||!groups||groups>max_groups||
       !get(read,image+groups_rva,at)||!get(read,image+sets_rva,sets)||!at||!sets)return 0;
    for(uint32_t g=0;g<groups;++g){
        std::array<uint8_t,0x90> block{};
        if(!read(at+uintptr_t(g)*block.size(),static_cast<void*>(block.data()),block.size()))return 0;
        for(int i=0;i<16;++i){
            uint32_t found{},place{};
            std::memcpy(&found,block.data()+16+i*8,4);std::memcpy(&place,block.data()+20+i*8,4);
            uintptr_t set{};
            if(!(block[size_t(i)]&0x80)&&found==key)return get(read,sets+uintptr_t(place)*8,set)?set:0;
        }
    }
    return 0;
}
inline void hex_bytes(std::ostream& out,const uint8_t* bytes,size_t size) {
    static constexpr char digits[]="0123456789abcdef";
    for(size_t i=0;i<size;++i)out<<digits[bytes[i]>>4]<<digits[bytes[i]&15];
}
// What kind of effect an entry is. Its second function returns its type's
// record (mov rax, [rip+x]; ret), whose word at +0x68 is the number.
template<class Read> uint32_t effect_kind(Read&& read,uintptr_t table) {
    uintptr_t code{},info{};std::array<uint8_t,8> body{};uint32_t kind{};
    if(!get(read,table+8,code)||!get(read,code,body)||body[0]!=0x48||body[1]!=0x8b||body[2]!=0x05||body[7]!=0xc3)
        return 0;
    int32_t distance{};std::memcpy(&distance,body.data()+3,4);
    if(!get(read,uintptr_t(intptr_t(code+7)+distance),info)||!get(read,info+0x68,kind))return 0;
    return kind;
}
// The effects of the sets asked for: a "set" line, then an "effect" line each,
// and for those that change figures a "record" line with its "step" lines.
template<class Read> std::string list_effects(Read&& read,uintptr_t image,const std::set<uint32_t>& keys) {
    std::ostringstream out;
    for(const uint32_t key:keys){
        const uintptr_t set=find_set(read,image,key);
        int32_t count{};uintptr_t list{};
        if(!set||!get(read,set+0x14,count)||!get(read,set+0x18,list)||count<0||count>int(max_effects))continue;
        out<<"set,";hex32(out,key);out<<','<<count<<'\n';
        for(int32_t i=0;i<count;++i){
            uintptr_t entry{},table{};std::array<uint8_t,0x60> bytes{};
            if(!get(read,list+uintptr_t(i)*8,entry)||!entry||!get(read,entry,table)||table<image||
               !get(read,entry,bytes))continue;
            const uint32_t kind=effect_kind(read,table);
            out<<"effect,";hex32(out,kind);out<<','<<std::hex<<table-image<<std::dec<<',';
            hex_bytes(out,bytes.data(),bytes.size());out<<'\n';
            const auto steps_of=[&](uintptr_t first,uint32_t total){
                for(uint32_t s=0;s<total&&s<max_records;++s){
                    std::array<uint8_t,0x50> step{};
                    if(!get(read,first+uintptr_t(s)*step.size(),step))break;
                    out<<"step,";hex_bytes(out,step.data(),step.size());out<<'\n';
                }
            };
            if(kind==pick_effect||kind==tyre_effect){
                uint32_t picks{};uintptr_t first{};
                if(!get(read,entry+0x0c,picks)||picks>max_records||!get(read,entry+0x10,first))continue;
                for(uint32_t p=0;p<picks;++p){
                    std::array<uint8_t,0x18> pick{};uint32_t total{};uintptr_t steps{};
                    if(!get(read,first+uintptr_t(p)*pick.size(),pick))break;
                    out<<"pick,";hex_bytes(out,pick.data(),pick.size());out<<'\n';
                    std::memcpy(&total,pick.data()+0x0c,4);std::memcpy(&steps,pick.data()+0x10,8);
                    steps_of(steps,total);
                }
                continue;
            }
            if(kind!=figure_effect)continue;
            uint32_t records{};uintptr_t at{};
            if(!get(read,entry+0x0c,records)||records>max_records||!get(read,entry+0x10,at))continue;
            for(uint32_t r=0;r<records;++r){
                std::array<uint32_t,10> record{};
                if(!get(read,at+uintptr_t(r)*sizeof(record),record))break;
                out<<"record";for(const uint32_t word:record){out<<',';hex32(out,word);}out<<'\n';
                uintptr_t steps{};std::memcpy(&steps,&record[8],sizeof(steps));
                steps_of(steps,record[7]);
            }
        }
    }
    return out.str();
}

// The car's figures: groups of them ("collections"), each with a type that
// names its figures and where in the group they sit.
inline constexpr uint32_t max_collections=256, max_figures=256;
template<class Read> void list_set(Read&& read,std::ostream& out,uintptr_t set,const char* which) {
    uint32_t count{};uintptr_t list{};
    if(!get(read,set+0x14,count)||count>max_collections||!get(read,set+0x18,list))return;
    for(uint32_t i=0;i<count;++i){
        uintptr_t group{},table{},code{},info{};std::array<uint8_t,8> body{};uint32_t kind{};
        if(!get(read,list+uintptr_t(i)*8,group)||!group||!get(read,group,table)||!get(read,table+8,code)||
           !get(read,code,body)||body[0]!=0x48||body[1]!=0x8b||body[2]!=0x05||body[7]!=0xc3)continue;
        int32_t distance{};std::memcpy(&distance,body.data()+3,4);
        if(!get(read,uintptr_t(intptr_t(code+7)+distance),info)||!get(read,info+0x68,kind))continue;
        out<<which<<",group,";hex32(out,kind);out<<'\n';
        // The type's own figures, then those of the types it builds on.
        for(int depth=0;info&&depth<8;++depth){
            uintptr_t defs{},parent{};uint16_t total{};
            if(!get(read,info+0x20,defs)||!get(read,info+0x28,total)||total>max_figures)break;
            for(uint16_t d=0;d<total;++d){
                uintptr_t def{},record{};uint64_t offset{};uint32_t name{};uint8_t type{};
                std::array<uint8_t,16> value{};
                if(!get(read,defs+uintptr_t(d)*8,def)||!get(read,def+8,record)||!get(read,record+0x10,offset)||
                   !get(read,record+0x18,name)||!get(read,record+0x1c,type)||offset>0x4000||
                   !get(read,group+uintptr_t(offset),value))continue;
                out<<which<<",figure,";hex32(out,kind);out<<',';hex32(out,name);
                out<<','<<int(type)<<','<<offset<<',';
                hex_bytes(out,value.data(),value.size());out<<'\n';
            }
            info=get(read,info+8,parent)?parent:0;
        }
    }
}
// "base" is the car as built, "now" with its parts' effects.
template<class Read> std::string list_figures(Read&& read,uintptr_t component) {
    std::ostringstream out;uintptr_t base{};
    if(get(read,component+0x58,base)&&base)list_set(read,out,base,"base");
    list_set(read,out,component+0x10,"now");
    return out.str();
}

struct CarParts {
    // The mod kit, and the word the title's preset apply writes at +0x2e4. On the
    // muscle car it named the preset the car's parts match exactly; on the
    // Sultan, after a shop, a preset of another model.
    uint32_t kit{},preset{};
    // A bit for each trait any fitted item has.
    std::array<uint32_t,8> traits{};
    std::vector<uintptr_t> records;
    // The effect sets the title has in force on the car.
    std::vector<uint32_t> effects;
    // Parts the title has queued to fit and to take off but not done yet.
    uint32_t adding{},removing{};
    bool operator==(const CarParts&) const noexcept=default;
};
// What the car's mod component holds.
template<class Read> bool read_car(Read&& read,uintptr_t component,CarParts& out) {
    uint32_t count{};uintptr_t list{};
    out={};
    if(!get(read,component+0x2e0,out.kit)||!get(read,component+0x2e4,out.preset)||!get(read,component+0x260,out.traits)||
       !get(read,component+0x304,count)||count>max_fitted)return false;
    uint32_t effects{};uintptr_t named{};
    if(get(read,component+0x35c,effects)&&effects&&effects<=max_fitted&&get(read,component+0x360,named)&&named)
        for(uint32_t i=0;i<effects;++i){
            uint32_t key{};
            if(get(read,named+uintptr_t(i)*4,key)&&key)out.effects.push_back(key);
        }
    const auto queued=[&](uintptr_t at){
        uintptr_t queue{};uint32_t waiting{};
        return get(read,at,queue)&&queue&&get(read,queue+0x0c,waiting)&&waiting<=max_fitted?waiting:0u;
    };
    out.adding=queued(component+0x288);out.removing=queued(component+0x290);
    if(!count)return true;
    if(!get(read,component+0x308,list)||!list)return false;
    for(uint32_t i=0;i<count;++i){
        uintptr_t record{};
        if(!get(read,list+uintptr_t(i)*8,record))return false;
        if(record)out.records.push_back(record);
    }
    return true;
}
// Offset from the image base of the pointer to the catalog of mod kits, whose
// offsets are measured from the same heap as the items'.
inline constexpr uintptr_t kits_rva=0x0a922f20;
inline constexpr uint32_t max_kits=65536,max_kit_groups=1024,max_group_items=8192;
// Every item a mod kit can offer. A kit (+0x4c, +0x50) has groups, each with
// entries (+0x2c, +0x30), and entries of its own (+0x5c, +0x60); an entry's
// data (+0x10) lists item hashes (+0x24, +0x28). It also lists item records of
// its own (+0x6c, +0x70). The title further narrows the list to the car's trim.
// Empty when the kit cannot be read.
template<class Read> std::set<uint32_t> kit_items(Read&& read,uintptr_t image,uint32_t kit) {
    std::set<uint32_t> out;
    uintptr_t head{},heap{},list{},record{};uint32_t total{};
    if(!kit||!get(read,image+kits_rva,head)||!get(read,image+database_rva,heap)||!head||!heap||
       !get(read,head+0x14,total)||total>max_kits||!get(read,head+0x18,list)||!list)return out;
    for(uint32_t i=0;i<total&&!record;++i){
        uint32_t offset{},hash{};uint8_t valid{};
        if(get(read,list+uintptr_t(i)*4,offset)&&offset&&get(read,heap+offset+0x20,hash)&&hash==kit&&
           get(read,heap+offset+0x19,valid)&&valid==1)record=heap+offset;
    }
    if(!record)return out;
    // The pointers of an array, at most `most` of them.
    const auto each=[&](uintptr_t counted,uint32_t most,auto&& with){
        uint32_t count{};uintptr_t array{},element{};
        if(!get(read,counted,count)||count>most||!get(read,counted+4,array)||!array)return;
        for(uint32_t i=0;i<count;++i)
            if(get(read,array+uintptr_t(i)*8,element)&&element)with(element);
    };
    const auto entry=[&](uintptr_t at){
        uintptr_t data{},hashes{};uint32_t count{},hash{};
        if(!get(read,at+0x10,data)||!data||!get(read,data+0x24,count)||count>max_group_items||
           !get(read,data+0x28,hashes)||!hashes)return;
        for(uint32_t i=0;i<count;++i)
            if(get(read,hashes+uintptr_t(i)*4,hash)&&hash)out.insert(hash);
    };
    each(record+0x4c,max_kit_groups,[&](uintptr_t group){each(group+0x2c,max_group_items,entry);});
    each(record+0x5c,max_group_items,entry);
    each(record+0x6c,max_group_items,[&](uintptr_t item){
        uint32_t hash{};
        if(get(read,item+0x20,hash)&&hash)out.insert(hash);
    });
    return out;
}
template<class Read> std::string list_kit(Read&& read,uintptr_t image,uint32_t kit) {
    std::ostringstream out;out<<"item\n";
    for(const uint32_t hash:kit_items(read,image,kit)){hex32(out,hash);out<<'\n';}
    return out.str();
}
// The valid record of one hash in one of the title's tables of records; 0 when
// it has none. The title marks a table that is sorted (+0x20 but not +0x21).
template<class Read> uintptr_t find_record(Read&& read,uintptr_t image,uintptr_t table_rva,uint32_t wanted) {
    uintptr_t head{},heap{},list{};uint32_t total{};uint8_t sorted{},changed{};
    if(!wanted||!get(read,image+table_rva,head)||!get(read,image+database_rva,heap)||!head||!heap||
       !get(read,head+0x14,total)||total>max_items||!get(read,head+0x18,list)||!list)return 0;
    const auto at=[&](uint32_t i,uint32_t& hash){
        uint32_t offset{};
        return get(read,list+uintptr_t(i)*4,offset)&&offset&&get(read,heap+offset+0x20,hash)?heap+offset:uintptr_t{};
    };
    const auto valid=[&](uintptr_t record){uint8_t v{};return get(read,record+0x19,v)&&v==1?record:uintptr_t{};};
    if(get(read,head+0x20,sorted)&&sorted==1&&get(read,head+0x21,changed)&&changed!=1){
        for(uint32_t low=0,high=total;low<high;){
            const uint32_t middle=low+(high-low)/2;uint32_t hash{};
            const uintptr_t record=at(middle,hash);
            if(!record)return 0;
            if(hash==wanted)return valid(record);
            if(hash<wanted)low=middle+1;else high=middle;
        }
        return 0;
    }
    for(uint32_t i=0;i<total;++i){
        uint32_t hash{};
        if(const uintptr_t record=at(i,hash);record&&hash==wanted)return valid(record);
    }
    return 0;
}
// The catalog's records of the items asked for that sit in a slot `wanted` takes.
template<class Read,class Wanted> std::vector<Item> items_named(Read&& read,uintptr_t image,const std::set<uint32_t>& hashes,Wanted&& wanted) {
    std::vector<Item> out;uintptr_t head{},heap{},list{};uint32_t total{};
    if(!get(read,image+catalog_rva,head)||!get(read,image+database_rva,heap)||!head||!heap||
       !get(read,head+0x14,total)||total>max_items||!get(read,head+0x18,list)||!list)return out;
    Item item{};
    for(uint32_t i=0;i<total&&out.size()<hashes.size();++i){
        uint32_t offset{},hash{};
        if(get(read,list+uintptr_t(i)*4,offset)&&offset&&get(read,heap+offset+0x20,hash)&&hashes.count(hash)&&
           read_item(read,image,heap+offset,item)&&wanted(item.slot))out.push_back(item);
    }
    return out;
}
// What a part's effects do to one of the car's figures: the amount an add step
// gives it, and the share a percent step does.
inline constexpr uint32_t torque_figure=0x81b322e1,upshift_figure=0x70ac2122;
struct FigureSteps { float added{},percent{}; };
template<class Read> FigureSteps figure_steps(Read&& read,uintptr_t image,const Item& part,uint32_t figure) {
    FigureSteps out{};
    for(const auto& t:part.traits){
        const uint32_t key=effect_named(t);
        const uintptr_t set=key?find_set(read,image,key):0;
        int32_t count{};uintptr_t list{};
        if(!set||!get(read,set+0x14,count)||!get(read,set+0x18,list)||count<0||count>int(max_effects))continue;
        for(int32_t i=0;i<count;++i){
            uintptr_t entry{},table{},at{};uint32_t records{};
            if(!get(read,list+uintptr_t(i)*8,entry)||!entry||!get(read,entry,table)||
               effect_kind(read,table)!=figure_effect||!get(read,entry+0x0c,records)||records>max_records||
               !get(read,entry+0x10,at))continue;
            for(uint32_t r=0;r<records;++r){
                std::array<uint32_t,10> record{};uintptr_t steps{};
                if(!get(read,at+uintptr_t(r)*sizeof(record),record))break;
                std::memcpy(&steps,&record[8],sizeof(steps));
                for(uint32_t s=0;s<record[7]&&s<max_records;++s){
                    std::array<uint32_t,3> step{};
                    if(!get(read,steps+uintptr_t(s)*0x50,step)||step[0]!=figure)continue;
                    if(step[1]==1)std::memcpy(&out.added,&step[2],4);
                    if(step[1]==2)std::memcpy(&out.percent,&step[2],4);
                }
            }
        }
    }
    return out;
}
using TorqueSteps=FigureSteps;
template<class Read> TorqueSteps torque_steps(Read&& read,uintptr_t image,const Item& part) {
    return figure_steps(read,image,part,torque_figure);
}
// The car's kit, trait bits and fitted items.
template<class Read> std::string list_car(Read&& read,uintptr_t image,const CarParts& car) {
    std::ostringstream out;
    out<<"kit=";hex32(out,car.kit);out<<"\npreset=";hex32(out,car.preset);out<<"\ntrait_bits=";
    for(const uint32_t word:car.traits){hex32(out,word);out<<' ';}
    out<<"\neffects=";
    for(const uint32_t key:car.effects){hex32(out,key);out<<' ';}
    out<<"\npending="<<car.adding<<' '<<car.removing;
    out<<"\nitem,slot,category,traits\n";
    Item item{};
    for(const uintptr_t record:car.records)
        if(read_item(read,image,record,item))write_item(out,item,true);
    return out.str();
}
}

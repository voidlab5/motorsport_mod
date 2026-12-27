#pragma once
// Read-only dump of every vehicle model the title has loaded, its stock figure
// set, and every mod kit, for tools/car_list.py (marker enable-parts-probe).
// A step does a small part of it, so no tick stalls. Model store and model info
// layout: the VISE SDK's 1.0.2.1 notes; the figure set index is what the title
// itself uses (0x140a98160, 0x145289d30). Nothing is written to the game.
#include "parts_probe.hpp"
#include <array>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace motorsport::cars {
// The model store: a table of model info pointers and the bitmap of used slots.
inline constexpr uintptr_t store_rva=0x076d5c98,stride_rva=0x076d5ca0,slots_rva=0x076d5ca8,bitmap_rva=0x076d5cc0;
inline constexpr uint32_t max_slots=0x40000;
// How much of a model info is kept, and of each thing it points at.
inline constexpr size_t info_bytes=0x600,pointed_bytes=0x100;
struct Model { uint32_t slot{}; uintptr_t info{}; uint64_t hash{}; };

template<class Read> std::vector<Model> vehicle_models(Read&& read,uintptr_t image) {
    std::vector<Model> out;
    uintptr_t table{},bitmap{};uint32_t stride{},slots{};
    if(!parts::get(read,image+store_rva,table)||!parts::get(read,image+stride_rva,stride)||
       !parts::get(read,image+slots_rva,slots)||!parts::get(read,image+bitmap_rva,bitmap)||
       !table||!bitmap||!stride||stride>0x1000||!slots||slots>max_slots)return out;
    for(uint32_t at=0;at<slots;at+=8){
        uint8_t used{};
        if(!parts::get(read,bitmap+at/8,used)||!used)continue;
        for(uint32_t bit=0;bit<8&&at+bit<slots;++bit){
            if(!((used>>bit)&1))continue;
            Model m{at+bit};uint8_t type{};
            // 5: a vehicle.
            if(parts::get(read,table+uintptr_t(m.slot)*stride,m.info)&&m.info&&parts::get(read,m.info+0x99,type)&&
               (type&7)==5&&parts::get(read,m.info+0x60,m.hash)&&m.hash)out.push_back(m);
        }
    }
    return out;
}
inline void hex64(std::ostream& out,uint64_t value) {
    parts::hex32(out,uint32_t(value>>32));parts::hex32(out,uint32_t(value));
}
// "slot,model,info bytes".
template<class Read> std::string model_line(Read&& read,const Model& m) {
    std::array<uint8_t,info_bytes> bytes{};
    if(!read(m.info,static_cast<void*>(bytes.data()),bytes.size()))return {};
    std::ostringstream out;out<<m.slot<<',';hex64(out,m.hash);out<<',';
    parts::hex_bytes(out,bytes.data(),bytes.size());out<<'\n';
    return out.str();
}
// "model,offset in the info,bytes there" for every address the info holds.
template<class Read> std::string pointed_lines(Read&& read,const Model& m) {
    std::ostringstream out;
    for(size_t at=0;at+8<=info_bytes;at+=8){
        uintptr_t address{};std::array<uint8_t,pointed_bytes> bytes{};
        if(!parts::get(read,m.info+at,address)||address<0x10000||address>0x7fffffffffffull||
           !read(address,static_cast<void*>(bytes.data()),bytes.size()))continue;
        hex64(out,m.hash);out<<','<<at<<',';parts::hex_bytes(out,bytes.data(),bytes.size());out<<'\n';
    }
    return out.str();
}
// The model's stock figures: a "model" line with the index, then the set as
// the parts probe lists one.
template<class Read> std::string figure_lines(Read&& read,uintptr_t image,const Model& m) {
    int16_t index{};uint16_t count{};uintptr_t sets{},set{};
    std::ostringstream out;out<<"model,";hex64(out,m.hash);
    const bool found=parts::get(read,m.info+0x3c8,index)&&index>0&&parts::get(read,image+parts::sets_rva+8,count)&&
        uint16_t(index)<count&&parts::get(read,image+parts::sets_rva,sets)&&sets&&
        parts::get(read,sets+uintptr_t(index)*8,set)&&set;
    out<<','<<int(index)<<','<<(found?set:0)<<'\n';
    if(found)parts::list_set(read,out,set,"stock");
    return out.str();
}
// Every kit's hash, from the kit catalog.
template<class Read> std::vector<uint32_t> kit_hashes(Read&& read,uintptr_t image) {
    std::vector<uint32_t> out;
    uintptr_t head{},heap{},list{};uint32_t total{};
    if(!parts::get(read,image+parts::kits_rva,head)||!parts::get(read,image+parts::database_rva,heap)||!head||!heap||
       !parts::get(read,head+0x14,total)||total>parts::max_kits||!parts::get(read,head+0x18,list)||!list)return out;
    for(uint32_t i=0;i<total;++i){
        uint32_t offset{},hash{};
        if(parts::get(read,list+uintptr_t(i)*4,offset)&&offset&&parts::get(read,heap+offset+0x20,hash)&&hash)out.push_back(hash);
    }
    return out;
}
// Each catalog item's slot.
template<class Read> std::map<uint32_t,uint32_t> item_slots(Read&& read,uintptr_t image) {
    std::map<uint32_t,uint32_t> out;
    uintptr_t head{},heap{},list{};uint32_t total{};
    if(!parts::get(read,image+parts::catalog_rva,head)||!parts::get(read,image+parts::database_rva,heap)||!head||!heap||
       !parts::get(read,head+0x14,total)||total>parts::max_items||!parts::get(read,head+0x18,list)||!list)return out;
    for(uint32_t i=0;i<total;++i){
        uint32_t offset{},hash{},slot{};uintptr_t meta{};
        if(!parts::get(read,list+uintptr_t(i)*4,offset)||!offset||!parts::get(read,heap+offset+0x20,hash))continue;
        if(parts::get(read,heap+offset+0x10,meta)&&meta)(void)parts::get(read,meta+0x0c,slot);
        out.emplace(hash,slot);
    }
    return out;
}
// "kit,slot:count;...,item;..." with the items of the slots that carry figures.
template<class Read> std::string kit_line(Read&& read,uintptr_t image,uint32_t kit,const std::map<uint32_t,uint32_t>& slots,
                                          const std::set<uint32_t>& listed) {
    std::map<uint32_t,uint32_t> counts;std::vector<uint32_t> named;
    for(const uint32_t item:parts::kit_items(read,image,kit)){
        const auto found=slots.find(item);
        if(found==slots.end())continue;
        ++counts[found->second];
        if(listed.count(found->second))named.push_back(item);
    }
    std::ostringstream out;parts::hex32(out,kit);out<<',';
    for(const auto& [slot,count]:counts){parts::hex32(out,slot);out<<':'<<count<<';';}
    out<<',';
    for(const uint32_t item:named){parts::hex32(out,item);out<<';';}
    out<<'\n';
    return out.str();
}

// The catalogs that may say which kit a model has: the kits themselves, the
// chassis items, the model metadata and the model slot items.
inline constexpr std::array<uintptr_t,4> catalog_rvas{parts::kits_rva,0x0a922f28,0x0a922f30,0x0a922f48};
inline constexpr size_t record_bytes=0x100,record_pointers=0xa0;
inline constexpr uint32_t max_records=8192;
// The addresses of a catalog's records.
template<class Read> std::vector<uintptr_t> catalog_records(Read&& read,uintptr_t image,uintptr_t rva) {
    std::vector<uintptr_t> out;
    uintptr_t head{},heap{},list{};uint32_t total{};
    if(!parts::get(read,image+rva,head)||!parts::get(read,image+parts::database_rva,heap)||!head||!heap||
       !parts::get(read,head+0x14,total)||total>parts::max_items||!parts::get(read,head+0x18,list)||!list)return out;
    for(uint32_t i=0;i<total&&out.size()<max_records;++i){
        uint32_t offset{};
        if(parts::get(read,list+uintptr_t(i)*4,offset)&&offset)out.push_back(heap+offset);
    }
    return out;
}
// "catalog,record,-1,bytes" and, for every address near its start,
// "catalog,record,offset,bytes there".
template<class Read> std::string record_lines(Read&& read,uintptr_t rva,size_t number,uintptr_t record) {
    std::ostringstream out;std::array<uint8_t,record_bytes> bytes{};
    if(!read(record,static_cast<void*>(bytes.data()),bytes.size()))return {};
    parts::hex32(out,uint32_t(rva));out<<','<<number<<",-1,";parts::hex_bytes(out,bytes.data(),bytes.size());out<<'\n';
    for(size_t at=0;at+8<=record_pointers;at+=8){
        uintptr_t address{};std::memcpy(&address,bytes.data()+at,sizeof(address));
        std::array<uint8_t,record_bytes> there{};
        if(address<0x10000||address>0x7fffffffffffull||!read(address,static_cast<void*>(there.data()),there.size()))continue;
        parts::hex32(out,uint32_t(rva));out<<','<<number<<','<<at<<',';parts::hex_bytes(out,there.data(),there.size());out<<'\n';
    }
    return out.str();
}

// The title's vehicle presets: whole cars with their parts chosen. A record has
// its own hash (+0x20), the model it is for (+0x28), a flag (+0x30) and data
// (+0x10) listing item hashes (+0x24, +0x28), as the title's apply reads them.
inline constexpr uintptr_t presets_rva=0x0a922f18;
inline constexpr uint32_t max_preset_items=1024;
// "preset,model,valid,flag,item;...,data bytes" and, for every address in the
// data, "preset,at,offset,bytes there" (names and colours hang off it).
template<class Read> std::string preset_lines(Read&& read,uintptr_t record) {
    uint32_t hash{},count{};uint64_t model{};uint8_t valid{},flag{};uintptr_t data{},items{};
    if(!parts::get(read,record+0x20,hash)||!parts::get(read,record+0x28,model)||!parts::get(read,record+0x19,valid)||
       !parts::get(read,record+0x30,flag))return {};
    std::ostringstream out;out<<"preset,";parts::hex32(out,hash);out<<',';hex64(out,model);
    out<<','<<int(valid)<<','<<int(flag)<<',';
    std::array<uint8_t,record_bytes> bytes{};
    const bool has=parts::get(read,record+0x10,data)&&data&&read(data,static_cast<void*>(bytes.data()),bytes.size());
    if(has&&parts::get(read,data+0x24,count)&&count<=max_preset_items&&parts::get(read,data+0x28,items)&&items)
        for(uint32_t i=0;i<count;++i){
            uint32_t item{};
            if(parts::get(read,items+uintptr_t(i)*4,item)){parts::hex32(out,item);out<<';';}
        }
    out<<',';
    if(has)parts::hex_bytes(out,bytes.data(),bytes.size());
    out<<'\n';
    if(has)for(size_t at=0;at+8<=record_pointers;at+=8){
        uintptr_t address{};std::memcpy(&address,bytes.data()+at,sizeof(address));
        std::array<uint8_t,record_bytes> there{};
        if(address<0x10000||address>0x7fffffffffffull||!read(address,static_cast<void*>(there.data()),there.size()))continue;
        out<<"at,";parts::hex32(out,hash);out<<','<<at<<',';parts::hex_bytes(out,there.data(),there.size());out<<'\n';
    }
    return out.str();
}

// The dump, a part at a time: the models, then the kits, then the catalogs.
class CarList {
public:
    static constexpr size_t models_a_step=12,kits_a_step=4,records_a_step=200;
    // `write(name, text, first)`: text for a file, `first` on its first piece.
    template<class Read,class Write> void step(Read&& read,uintptr_t image,const std::set<uint32_t>& listed,Write&& write) {
        if(done_)return;
        if(!started_){
            models_=vehicle_models(read,image);kits_=kit_hashes(read,image);slots_=item_slots(read,image);
            write("car-list-models.csv","slot,model,info\n",true);
            write("car-list-pointed.csv","model,offset,bytes\n",true);
            write("car-list-figures.csv","",true);
            write("car-list-kits.csv","kit,slot_counts,items\n",true);
            write("car-list-catalogs.csv","catalog,record,offset,bytes\n",true);
            write("car-list-presets.csv","kind,preset,model,valid,flag,items,data\n",true);
            presets_=catalog_records(read,image,presets_rva);
            started_=true;
        }else if(model_<models_.size()){
            std::string info,pointed,figures;
            for(size_t n=0;n<models_a_step&&model_<models_.size();++n,++model_){
                const Model& m=models_[model_];
                info+=model_line(read,m);pointed+=pointed_lines(read,m);figures+=figure_lines(read,image,m);
            }
            write("car-list-models.csv",info,false);write("car-list-pointed.csv",pointed,false);
            write("car-list-figures.csv",figures,false);
        }else if(kit_<kits_.size()){
            std::string text;
            for(size_t n=0;n<kits_a_step&&kit_<kits_.size();++n,++kit_)text+=kit_line(read,image,kits_[kit_],slots_,listed);
            write("car-list-kits.csv",text,false);
        }else if(catalog_<catalog_rvas.size()){
            const uintptr_t rva=catalog_rvas[catalog_];
            if(!record_)records_=catalog_records(read,image,rva);
            std::string text;
            for(size_t n=0;n<records_a_step&&record_<records_.size();++n,++record_)
                text+=record_lines(read,rva,record_,records_[record_]);
            write("car-list-catalogs.csv",text,false);
            if(record_>=records_.size()){++catalog_;record_=0;}
        }else if(preset_<presets_.size()){
            std::string text;
            for(size_t n=0;n<records_a_step&&preset_<presets_.size();++n,++preset_)text+=preset_lines(read,presets_[preset_]);
            write("car-list-presets.csv",text,false);
        }else done_=true;
    }
    [[nodiscard]] std::string progress() const {
        return "models="+std::to_string(model_)+"/"+std::to_string(models_.size())+"\nkits="+std::to_string(kit_)+"/"+
            std::to_string(kits_.size())+"\nitems="+std::to_string(slots_.size())+"\ncatalogs="+std::to_string(catalog_)+"/"+
            std::to_string(catalog_rvas.size())+"\npresets="+std::to_string(preset_)+"/"+std::to_string(presets_.size())+"\ndone="+(done_?"1":"0")+"\n";
    }
    [[nodiscard]] bool done() const noexcept {return done_;}
private:
    std::vector<Model> models_;
    std::vector<uint32_t> kits_;
    std::map<uint32_t,uint32_t> slots_;
    size_t model_{},kit_{},catalog_{},record_{},preset_{};
    std::vector<uintptr_t> records_,presets_;
    bool started_{},done_{};
};
}

// Expected values come from the title's own part lookups (the offsets written up
// in docs/NATIVE_PARTS.md), laid out here by hand, not from the code under test.
#include "car_list.hpp"
#include "parts_probe.hpp"
#include "native_parts.hpp"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>

using namespace motorsport;
namespace {
void require(bool ok,const char* why){if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
// Blocks of made-up memory at made-up addresses; anything else cannot be read.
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

constexpr uintptr_t image=0x10000000,database=0x200000,catalog=0x300000,offsets=0x310000;
constexpr uintptr_t good=database+0x100,bad=database+0x200;
void build(Memory& m){
    // The two pointers sit side by side in the title's data.
    auto& anchors=m.block(image+0x0ab83eb8,16);put(anchors,0,catalog);put(anchors,8,database);
    auto& head=m.block(catalog,0x40);put(head,0x14,uint32_t(2));put(head,0x18,offsets);
    auto& list=m.block(offsets,8);put(list,0,uint32_t(0x100));put(list,4,uint32_t(0x200));
    auto& meta=m.block(0x400000,0x40);put(meta,0x0c,uint32_t(0xcf237743));put(meta,0x18,uint32_t(7));
    auto& item=m.block(good,0x80);
    put(item,0x10,uintptr_t(0x400000));put(item,0x19,uint8_t(1));put(item,0x20,uint32_t(0x587b20f4));
    // Three entries, the first of which is not a trait: ids start at unit 2.
    put(item,0x2c,uint32_t(3));put(item,0x70,uint8_t(1));put(item,0x71,uint8_t(2));
    put(item,0x50,uintptr_t(0x500000));put(item,0x30,uintptr_t(0x600000));
    auto& ids=m.block(0x500000,16);put(ids,8,uint32_t(0x1e));put(ids,12,uint32_t(0x6c));
    auto& entries=m.block(0x600000,24);put(entries,8,uintptr_t(0x700000));put(entries,16,uintptr_t(0));
    put(m.block(0x700000,0x20),0x10,uintptr_t(0x800000));
    auto& object=m.block(0x800000,parts::trait_bytes);put(object,0,image+0x1234);put(object,8,1.5f);
    m.block(bad,0x80);
}
}
int main(){
    Memory m;build(m);
    size_t count{};uint32_t total{};
    const auto text=parts::list_catalog(m,image,count,total);
    require(count==1&&total==2,"only the item marked valid is listed, of the two the catalog holds");
    require(text.find("587b20f4,cf237743,00000007,1e:1234:3412")!=std::string::npos,"item, slot, category and first trait with its table and data");
    require(text.find(";6c:0\n")!=std::string::npos,"a trait without a data object keeps its id");

    auto& car=m.block(0x900000,0x400);
    put(car,0x2e0,uint32_t(0x11223344));put(car,0x260,uint32_t(1u<<30));
    put(car,0x304,uint32_t(1));put(car,0x308,uintptr_t(0x910000));
    put(m.block(0x910000,8),0,good);
    parts::CarParts fitted{};
    require(parts::read_car(m,0x900000,fitted),"the car's component is read");
    require(fitted.kit==0x11223344&&fitted.traits[0]==(1u<<30)&&fitted.records.size()==1,"kit, trait bits and the fitted item");
    const auto page=parts::list_car(m,image,fitted);
    require(page.find("kit=11223344\n")==0&&page.find("587b20f4,cf237743")!=std::string::npos,"the car's list names its kit and item");

    // One effect set in a registry of one group: the key sits in slot 3.
    auto& registry=m.block(image+parts::sets_rva,0x20);
    put(registry,0,uintptr_t(0xa00000));put(registry,0x10,uint32_t(1));put(registry,0x18,uintptr_t(0xa10000));
    auto& group=m.block(0xa10000,0x90);
    for(int i=0;i<16;++i)group[size_t(i)]=0x80;
    group[3]=0x2a;put(group,16+3*8,uint32_t(0xfbef2e18));put(group,20+3*8,uint32_t(1));
    put(m.block(0xa00000,16),8,uintptr_t(0xa20000));
    auto& set=m.block(0xa20000,0x48);put(set,0x14,int32_t(1));put(set,0x18,uintptr_t(0xa30000));
    put(m.block(0xa30000,8),0,uintptr_t(0xa40000));
    auto& effect=m.block(0xa40000,0x60);
    put(effect,0,image+0x2000);put(effect,0x0c,uint32_t(1));put(effect,0x10,uintptr_t(0xa50000));
    put(m.block(image+0x2000,0x20),8,image+0x3000);
    // mov rax, [rip+0xff9]; ret: the pointer sits 0xff9 past the next instruction.
    auto& code=m.block(image+0x3000,8);
    const uint8_t body[]{0x48,0x8b,0x05,0xf9,0x0f,0x00,0x00,0xc3};std::memcpy(code.data(),body,sizeof(body));
    put(m.block(image+0x4000,8),0,uintptr_t(0xa70000));
    put(m.block(0xa70000,0x70),0x68,uint32_t(0xe6ce26ea));
    auto& record=m.block(0xa50000,40);
    put(record,0,uint32_t(0x1234abcd));put(record,28,uint32_t(1));put(record,32,uintptr_t(0xa60000));
    put(m.block(0xa60000,0x50),0,2.5f);
    const auto effects=parts::list_effects(m,image,{0xfbef2e18u,0x11111111u});
    require(effects.find("set,fbef2e18,1\neffect,e6ce26ea,2000,")==0,"the set, and its effect's kind from the function's code");
    require(effects.find("record,1234abcd,")!=std::string::npos&&effects.find("step,00002040")!=std::string::npos,"the figure's key and its step");
    require(effects.find("11111111")==std::string::npos,"a key the registry lacks is left out");
    put(car,0x35c,uint32_t(1));put(car,0x360,uintptr_t(0x920000));put(m.block(0x920000,8),0,uint32_t(0xfbef2e18));
    require(parts::read_car(m,0x900000,fitted)&&fitted.effects.size()==1&&fitted.effects[0]==0xfbef2e18u,"the sets in force on the car");

    // A car's figures: one group of one float figure at +0x20, 450.
    auto& figures=m.block(0xb00000,0x60);
    put(figures,0x24,uint32_t(1));put(figures,0x28,uintptr_t(0xb10000));
    put(m.block(0xb10000,8),0,uintptr_t(0xb20000));
    auto& group_object=m.block(0xb20000,0x40);put(group_object,0,image+0x5000);put(group_object,0x20,450.0f);
    put(m.block(image+0x5000,0x20),8,image+0x6000);
    auto& type_code=m.block(image+0x6000,8);std::memcpy(type_code.data(),body,sizeof(body));
    put(m.block(image+0x7000,8),0,uintptr_t(0xb30000));
    auto& info=m.block(0xb30000,0x70);
    put(info,0x20,uintptr_t(0xb40000));put(info,0x28,uint16_t(1));put(info,0x68,uint32_t(0x88d3a1a3));
    put(m.block(0xb40000,8),0,uintptr_t(0xb50000));
    put(m.block(0xb50000,16),8,uintptr_t(0xb60000));
    auto& figure=m.block(0xb60000,0x20);
    put(figure,0x10,uint64_t(0x20));put(figure,0x18,uint32_t(0x81b322e1));put(figure,0x1c,uint8_t(7));
    const auto listed=parts::list_figures(m,0xb00000);
    require(listed.find("now,group,88d3a1a3\nnow,figure,88d3a1a3,81b322e1,7,32,0000e143")==0,"the group, the figure and its value (450 as a float)");

    // One part queued to fit (+0x288) and two to take off (+0x290).
    put(car,0x288,uintptr_t(0x930000));put(m.block(0x930000,16),0x0c,uint32_t(1));
    put(car,0x290,uintptr_t(0x940000));put(m.block(0x940000,16),0x0c,uint32_t(2));
    require(parts::read_car(m,0x900000,fitted)&&fitted.adding==1&&fitted.removing==2,"what the title still has queued");

    // A kit of one group with one entry, one entry of its own and one item
    // record of its own. Each array is a count with its pointer 4 bytes on.
    auto& kit_anchor=m.block(image+parts::kits_rva,8);put(kit_anchor,0,uintptr_t(0x320000));
    auto& kit_head=m.block(0x320000,0x40);put(kit_head,0x14,uint32_t(1));put(kit_head,0x18,uintptr_t(0x330000));
    put(m.block(0x330000,4),0,uint32_t(0x1000));
    auto& kit=m.block(database+0x1000,0x80);
    put(kit,0x19,uint8_t(1));put(kit,0x20,uint32_t(0xe9ac8678));
    put(kit,0x4c,uint32_t(1));put(kit,0x50,uintptr_t(0x340000));
    put(kit,0x5c,uint32_t(1));put(kit,0x60,uintptr_t(0x350000));
    put(kit,0x6c,uint32_t(1));put(kit,0x70,uintptr_t(0x355000));
    put(m.block(0x340000,8),0,uintptr_t(0x360000));
    auto& kit_group=m.block(0x360000,0x40);put(kit_group,0x2c,uint32_t(1));put(kit_group,0x30,uintptr_t(0x370000));
    put(m.block(0x370000,8),0,uintptr_t(0x380000));
    put(m.block(0x350000,8),0,uintptr_t(0x382000));
    const auto offers=[&m](uintptr_t at,uint32_t first,uint32_t second){
        put(m.block(at,0x40),0x10,at+0x100);
        auto& data=m.block(at+0x100,0x40);put(data,0x24,uint32_t(2));put(data,0x28,at+0x200);
        auto& hashes=m.block(at+0x200,8);put(hashes,0,first);put(hashes,4,second);
    };
    offers(0x380000,0x00b9745d,0x01551477);offers(0x382000,0x03688884,0x00b9745d);
    put(m.block(0x355000,8),0,uintptr_t(0x384000));
    put(m.block(0x384000,0x40),0x20,uint32_t(0x1cbc2e77));
    const auto items=parts::kit_items(m,image,0xe9ac8678);
    require(items==std::set<uint32_t>{0x00b9745du,0x01551477u,0x03688884u,0x1cbc2e77u},"the kit's items, each once");
    require(parts::list_kit(m,image,0xe9ac8678).find("00b9745d\n")!=std::string::npos,"the kit's list");
    require(parts::kit_items(m,image,0x12345678).empty(),"an unknown kit offers nothing");

    const auto asked=parts::read_part_request("token=1-2\nserial=3\nmodel=17e47fd641c94862\nadd=00b9745d\n","1-2");
    require(asked&&asked->serial==3&&asked->model==0x17e47fd641c94862ull&&asked->add&&asked->item==0x00b9745du,"a request to fit");
    const auto off=parts::read_part_request("token=1-2\r\nserial=4\r\nmodel=17e47fd641c94862\r\nremove=00b9745d\r\n","1-2");
    require(off&&!off->add&&off->serial==4,"a request to remove");
    require(!parts::read_part_request("token=old\nserial=3\nmodel=1\nadd=2\n","1-2"),"another run's request");
    require(!parts::read_part_request("token=1-2\nserial=3\nmodel=1\nadd=2\nadd=3\n","1-2"),"anything more is refused");
    require(!parts::read_part_request("token=1-2\nserial=3\nmodel=1\nadd=0\n","1-2"),"no part is refused");
    require(!parts::read_part_request("token=1-2\nserial=3\nmodel=1\nadd=2","1-2"),"a half-written file is refused");

    // A model store of eight slots, one of them a vehicle (type 5) in slot 2.
    auto& store=m.block(image+cars::store_rva,0x30);
    put(store,0,uintptr_t(0xc00000));put(store,8,uint32_t(8));put(store,0x10,uint32_t(8));put(store,0x28,uintptr_t(0xc10000));
    put(m.block(0xc00000,64),16,uintptr_t(0xc20000));
    put(m.block(0xc10000,1),0,uint8_t(0x04));
    auto& info_block=m.block(0xc20000,cars::info_bytes);
    put(info_block,0x60,uint64_t(0x17e47fd641c94862ull));put(info_block,0x99,uint8_t(5));
    put(info_block,0x3c8,int16_t(1));put(info_block,0x100,uintptr_t(0xc30000));
    m.block(0xc30000,cars::pointed_bytes);
    const auto models=cars::vehicle_models(m,image);
    require(models.size()==1&&models[0].slot==2&&models[0].hash==0x17e47fd641c94862ull,"the one vehicle model");
    require(cars::model_line(m,models[0]).find("2,17e47fd641c94862,")==0,"its info");
    require(cars::pointed_lines(m,models[0]).find("17e47fd641c94862,256,")==0,"what it points at");
    // Its stock figures are the set at its index in the registry's list: the
    // second one, the figures laid out above.
    put(registry,8,uint16_t(2));put(m.blocks[0xa00000],8,uintptr_t(0xb00010));
    const auto stock=cars::figure_lines(m,image,models[0]);
    require(stock.find("model,17e47fd641c94862,1,")==0&&stock.find("stock,group,88d3a1a3\n")!=std::string::npos,"its stock set");
    put(info_block,0x3c8,int16_t(5));
    require(cars::figure_lines(m,image,models[0]).find(",5,0\n")!=std::string::npos,"an index past the list has no figures");
    const std::map<uint32_t,uint32_t> slot_of{{0x00b9745d,0xda2aa669},{0x01551477,0x11111111},{0x03688884,0x1324c9da}};
    require(cars::kit_line(m,image,0xe9ac8678,slot_of,{0xda2aa669,0x1324c9da})==
        "e9ac8678,11111111:1;1324c9da:1;da2aa669:1;,00b9745d;03688884;\n","a kit's counts and the items with figures");

    // A kit catalog record with one address in it.
    m.blocks[database+0x1000].resize(cars::record_bytes);
    put(m.blocks[database+0x1000],0x88,uintptr_t(0xc30000));
    m.block(0xc30000,cars::record_bytes);
    const auto records=cars::catalog_records(m,image,parts::kits_rva);
    require(records.size()==1&&records[0]==database+0x1000,"the catalog's records");
    const auto lines=cars::record_lines(m,parts::kits_rva,0,records[0]);
    require(lines.find("0a922f20,0,-1,")==0&&lines.find("0a922f20,0,136,")!=std::string::npos,"the record and what it points at");

    // A vehicle preset: its model, two parts and its data.
    auto& preset=m.block(0xd00000,0x80);
    put(preset,0x10,uintptr_t(0xd10000));put(preset,0x19,uint8_t(1));put(preset,0x20,uint32_t(0x12345678));
    put(preset,0x28,uint64_t(0x17e47fd641c94862ull));put(preset,0x30,uint8_t(1));
    auto& preset_data=m.block(0xd10000,cars::record_bytes);put(preset_data,0x24,uint32_t(2));put(preset_data,0x28,uintptr_t(0xd20000));
    auto& preset_items=m.block(0xd20000,cars::record_bytes);put(preset_items,0,uint32_t(0x83fd8e1a));put(preset_items,4,uint32_t(0x03b0dbd7));
    const auto preset_text=cars::preset_lines(m,0xd00000);
    require(preset_text.find("preset,12345678,17e47fd641c94862,1,1,83fd8e1a;03b0dbd7;,")==0,"the preset's model and parts");
    require(preset_text.find("\nat,12345678,40,")!=std::string::npos,"what its data points at");
    put(car,0x2e4,uint32_t(0x12345678));
    require(parts::read_car(m,0x900000,fitted)&&fitted.preset==0x12345678u,"the preset on a car");

    put(car,0x304,uint32_t(parts::max_fitted+1));
    require(!parts::read_car(m,0x900000,fitted),"an impossible count is refused");
    require(!parts::read_car(m,0xdead0000,fitted),"unreadable memory is refused");
    put(m.blocks[catalog],0x14,uint32_t(parts::max_items+1));
    require(parts::list_catalog(m,image,count,total).empty()&&!count,"an impossible catalog is refused");
    std::cout<<"parts probe tests passed\n";
}

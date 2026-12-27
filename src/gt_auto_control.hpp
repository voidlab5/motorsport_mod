#pragma once
// What GT Auto and the shop do to the game: read and take the player's money,
// wash and repair the car, and read what is in its part slots. Everything goes
// through script natives and the loader's cash command, on the plugin's tick.
#include "gt_auto.hpp"
#include "gt_auto_undo.hpp"
#include "money.hpp"
#include "parts_probe.hpp"
#include <vise.hpp>
#include <vise_natives.hpp>
#include <cstdint>
#include <map>
#include <optional>
#include <set>

namespace motorsport::gtauto {
// The title keeps money as an inventory item in these two places.
inline constexpr uint32_t wallet_path=0x96f2de61,bank_path=0x545aa73a;

class Cash {
public:
    // False when the loader has no cash command: nothing can cost money then.
    bool bind(const vise::Host& host) noexcept {
        add_=0;
        if(!host.has_natives()||host.resolve_native_name("VISE::_ADD_CASH",&add_)!=VISE_OK)add_=0;
        return add_!=0;
    }
    [[nodiscard]] bool ready() const noexcept {return add_!=0;}
    // Adds 0, which answers with what is there.
    std::optional<money::Balance> balance(const vise::Host& host) const noexcept {
        const auto cash=move(host,wallet_path,0),bank=move(host,bank_path,0);
        if(!cash||!bank)return {};
        return money::Balance{*cash,*bank};
    }
    // Takes a price: cash first, or by the title's shop rule. Says what came from
    // where; nothing is taken when it cannot all be.
    std::optional<money::Payment> pay(const vise::Host& host,int price,bool shop_rule=false) const noexcept {
        if(price<0)return {};
        if(!price)return money::Payment{};
        const auto have=balance(host);
        if(!have)return {};
        const auto split=shop_rule?money::shop_payment(*have,price):money::split(*have,price);
        if(!split)return {};
        if(split->cash&&!take(host,wallet_path,split->cash,have->cash))return {};
        if(split->bank&&!take(host,bank_path,split->bank,have->bank)){
            if(split->cash)(void)move(host,wallet_path,split->cash);
            return {};
        }
        return split;
    }
    // Back to where it came from.
    void refund(const vise::Host& host,const money::Payment& paid) const noexcept {
        if(paid.cash>0)(void)move(host,wallet_path,paid.cash);
        if(paid.bank>0)(void)move(host,bank_path,paid.bank);
    }
private:
    // The new balance; nothing when the command failed.
    std::optional<int64_t> move(const vise::Host& host,uint32_t path,int64_t amount) const noexcept {
        vise::NativeCall c;
        if(!add_||!c.push_u32(path)||!c.push_i64(amount)||host.invoke_native(add_,c)!=VISE_OK||!c.ctx.return_count)return {};
        const int64_t now=c.return_i64();
        if(now<0)return {};
        return now;
    }
    bool take(const vise::Host& host,uint32_t path,int64_t amount,int64_t had) const noexcept {
        const auto now=move(host,path,-amount);
        return now&&*now==had-amount;
    }
    uint64_t add_{};
};

// Whether the title calls the model a car. Our parts have only been tried on
// cars, so no other vehicle is sold them. A car when it cannot be asked.
inline bool is_car(const vise::Host& host,uint64_t model) noexcept {
    vise::NativeCall c;
    if(!model||!c.push_u64(model)||host.invoke_native(vise::natives::VEHICLE::IS_THIS_MODEL_A_CAR,c)!=VISE_OK||
       !c.ctx.return_count)return true;
    return c.return_bool();
}

struct Condition {float dirt{},engine{1.f},body{1.f};};
inline std::optional<Condition> condition(const vise::Host& host,vise::NativeHandle vehicle) noexcept {
    Condition out{};
    const auto ask=[&](uint64_t hash,float& value){
        vise::NativeCall c;
        if(!c.push_handle(vehicle)||host.invoke_native(hash,c)!=VISE_OK||!c.ctx.return_count)return false;
        value=c.return_f32();return true;
    };
    namespace V=vise::natives::VEHICLE;
    if(!vehicle.valid()||!ask(V::GET_VEHICLE_DIRT_LEVEL,out.dirt)||!ask(V::GET_VEHICLE_ENGINE_HEALTH,out.engine)||
       !ask(V::GET_VEHICLE_BODY_HEALTH,out.body))return {};
    return out;
}
// What the title's own repair price goes by; nothing when it cannot be asked.
inline std::optional<Damage> damage(const vise::Host& host,vise::NativeHandle vehicle) noexcept {
    const auto ask=[&](uint64_t hash,uint32_t group,float& value){
        vise::NativeCall c;
        if(!c.push_handle(vehicle)||(group&&!c.push_u32(group))||host.invoke_native(hash,c)!=VISE_OK||!c.ctx.return_count)return false;
        value=c.return_f32();return true;
    };
    namespace V=vise::natives::VEHICLE;
    constexpr uint32_t windows=0xbf7dcc43;
    Damage out{};float glass{};
    if(!vehicle.valid()||!ask(V::_GET_VEHICLE_ENGINE_DAMAGE_LEVEL,0,out.engine)||!ask(V::_GET_VEHICLE_BODY_DAMAGE_LEVEL,0,out.body)||
       !ask(V::_GET_VEHICLE_PART_RELATIVE_DAMAGE_TOTAL,0,out.parts)||!ask(V::_GET_VEHICLE_PART_GROUP_DAMAGE,windows,glass))return {};
    out.windows=glass>0.f;
    return out;
}
// Whether the title's list of items marks a part's group as worn; the other way
// to be worn is worn_kind (shop_data.hpp).
inline bool tagged_worn(const vise::Host& host,uint32_t item) noexcept {
    namespace I=vise::natives::ITEMDATABASE;
    constexpr uint32_t worn=0xfd6960b9;
    vise::NativeCall group,known,tag;
    if(!group.push_u32(item)||host.invoke_native(I::_GET_ITEM_CATEGORY,group)!=VISE_OK||!group.ctx.return_count)return false;
    const uint32_t category=group.return_u32();
    if(!category||!known.push_u32(category)||!known.push_u32(0)||host.invoke_native(I::_ITEMDATABASE_IS_KEY_VALID,known)!=VISE_OK||
       !known.ctx.return_count||!known.return_bool())return false;
    return tag.push_u32(category)&&tag.push_u32(worn)&&tag.push_u32(0)&&
        host.invoke_native(I::_ITEMDATABASE_DOES_ITEM_HAVE_TAG,tag)==VISE_OK&&tag.ctx.return_count&&tag.return_bool();
}
inline bool is_dirty(const Condition& c) noexcept {return c.dirt>0.02f;}
inline bool engine_hurt(const Condition& c) noexcept {return c.engine<0.999f;}
inline bool body_hurt(const Condition& c) noexcept {return c.body<0.999f;}
inline bool wash(const vise::Host& host,vise::NativeHandle vehicle) noexcept {
    vise::NativeCall c;
    return vehicle.valid()&&c.push_handle(vehicle)&&
        host.invoke_native(vise::natives::VEHICLE::_RESET_ALL_VEHICLE_DIRT,c)==VISE_OK;
}
inline bool repair(const vise::Host& host,vise::NativeHandle vehicle) noexcept {
    vise::NativeCall c;
    return vehicle.valid()&&c.push_handle(vehicle)&&
        host.invoke_native(vise::natives::VEHICLE::SET_VEHICLE_FIXED,c)==VISE_OK;
}
// Asks the title to load the text file its part names are in.
inline bool load_text(const vise::Host& host,uint32_t block) noexcept {
    vise::NativeCall c;
    return c.push_u32(block)&&host.invoke_native(vise::natives::HUD::TEXT_BLOCK_REQUEST,c)==VISE_OK;
}
// What is in each of the wanted part slots of a car, by its mod component.
template<class Read> std::map<uint32_t,uint32_t> slot_items(Read&& read,const parts::CarParts& car,const std::set<uint32_t>& slots) {
    std::map<uint32_t,uint32_t> out;
    for(const uintptr_t record:car.records){
        uint32_t item{},slot{};uintptr_t meta{};
        if(parts::get(read,record+0x20,item)&&item&&parts::get(read,record+0x10,meta)&&meta&&
           parts::get(read,meta+0x0c,slot)&&slots.count(slot))out.emplace(slot,item);
    }
    return out;
}
// Every fitted part with its slot, to put the car back from.
template<class Read> Fitted all_items(Read&& read,const parts::CarParts& car) {
    Fitted out;
    for(const uintptr_t record:car.records){
        uint32_t item{},slot{};uintptr_t meta{};
        if(parts::get(read,record+0x20,item)&&item&&parts::get(read,record+0x10,meta)&&meta&&
           parts::get(read,meta+0x0c,slot))out.push_back({slot,item});
    }
    std::sort(out.begin(),out.end());
    return out;
}
}

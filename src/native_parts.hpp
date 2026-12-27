#pragma once
// Fitting and removing the title's own vehicle parts through its script
// natives, and the request a parked test sends to try them (marker
// enable-parts-probe). See docs/NATIVE_PARTS.md.
#include <vise.hpp>
#include <vise_natives.hpp>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

namespace motorsport::parts {
inline bool part_natives_available(const vise::Host& host) noexcept {
    namespace N=vise::natives;
    const auto matches=[&host](const char* name,uint64_t expected){
        uint64_t hash{};return host.resolve_native_name(name,&hash)==VISE_OK&&hash==expected;
    };
    return host.has_natives()&&matches("VEHICLE::_ADD_MOD_ITEM_TO_VEHICLE",N::VEHICLE::_ADD_MOD_ITEM_TO_VEHICLE)&&
        matches("VEHICLE::_REMOVE_MOD_ITEM_FROM_VEHICLE",N::VEHICLE::_REMOVE_MOD_ITEM_FROM_VEHICLE);
}
// The title queues the change and applies it on a later frame. Fitting a part
// takes off what its slot held.
inline bool fit_part(const vise::Host& host,vise::NativeHandle vehicle,uint32_t item) noexcept {
    vise::NativeCall c;
    return item&&vehicle.valid()&&c.push_handle(vehicle)&&c.push_u32(item)&&c.push_bool(false)&&
        host.invoke_native(vise::natives::VEHICLE::_ADD_MOD_ITEM_TO_VEHICLE,c)==VISE_OK;
}
// Only a part already on the car comes off.
inline bool remove_part(const vise::Host& host,vise::NativeHandle vehicle,uint32_t item) noexcept {
    vise::NativeCall c;
    return item&&vehicle.valid()&&c.push_handle(vehicle)&&c.push_u32(item)&&
        host.invoke_native(vise::natives::VEHICLE::_REMOVE_MOD_ITEM_FROM_VEHICLE,c)==VISE_OK;
}

struct PartRequest {
    uint32_t serial{},item{};
    uint64_t model{};
    bool add{};
};
// "token=<this run>\nserial=<n>\nmodel=<hex>\nadd=<hex>\n", or remove=; all
// four lines in that order and nothing else.
inline std::optional<PartRequest> read_part_request(std::string_view text,std::string_view token) {
    PartRequest r{};
    const auto line=[&text](std::string_view key,std::string_view& value){
        const auto end=text.find('\n');
        if(end==std::string_view::npos||text.substr(0,key.size())!=key)return false;
        value=text.substr(key.size(),end-key.size());
        if(!value.empty()&&value.back()=='\r')value.remove_suffix(1);
        text.remove_prefix(end+1);
        return !value.empty();
    };
    const auto number=[](std::string_view value,auto& out,int base){
        const auto result=std::from_chars(value.data(),value.data()+value.size(),out,base);
        return result.ec==std::errc{}&&result.ptr==value.data()+value.size()&&out;
    };
    std::string_view value;
    if(!line("token=",value)||value!=token||!line("serial=",value)||!number(value,r.serial,10)||
       !line("model=",value)||!number(value,r.model,16))return {};
    if(line("add=",value))r.add=true;
    else if(!line("remove=",value))return {};
    if(!number(value,r.item,16)||!text.empty())return {};
    return r;
}
}

#include "vehicle_resolver.hpp"
#include <vise_natives.hpp>
#include <array>
#include <cmath>

namespace motorsport {
namespace {
namespace N = vise::natives;
struct Native {
    const char* name;
    uint64_t hash;
};
constexpr std::array natives{
    Native{"PLAYER::PLAYER_PED_ID", N::PLAYER::PLAYER_PED_ID},
    Native{"PED::GET_VEHICLE_PED_IS_USING", N::PED::GET_VEHICLE_PED_IS_USING},
    Native{"ENTITY::DOES_ENTITY_EXIST", N::ENTITY::DOES_ENTITY_EXIST},
    Native{"VEHICLE::GET_PED_IN_VEHICLE_SEAT", N::VEHICLE::GET_PED_IN_VEHICLE_SEAT},
    Native{"ENTITY::GET_ENTITY_MODEL", N::ENTITY::GET_ENTITY_MODEL},
    Native{"ENTITY::GET_ENTITY_SPEED", N::ENTITY::GET_ENTITY_SPEED},
    Native{"ENTITY::GET_ENTITY_VELOCITY", N::ENTITY::GET_ENTITY_VELOCITY},
    Native{"ENTITY::GET_ENTITY_FORWARD_VECTOR", N::ENTITY::GET_ENTITY_FORWARD_VECTOR}
};
bool invoke(vise::Host host, uint64_t hash, vise::NativeCall& c, uint32_t cells) noexcept {
    return host.invoke_native(hash,c)==VISE_OK && c.ctx.return_count>=cells &&
           c.ctx.return_count<=VISE_NATIVE_MAX_RETURNS;
}
bool exists(vise::Host host, vise::NativeHandle h) noexcept {
    vise::NativeCall c;
    return h.valid() && c.push_handle(h) && invoke(host,N::ENTITY::DOES_ENTITY_EXIST,c,1)
        && c.return_bool();
}
bool finite(vise::Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
}
bool VehicleResolver::native_map_matches() const noexcept {
    if (!host_.has_natives()) return false;
    for (const auto& n : natives) {
        uint64_t hash{};
        if (host_.resolve_native_name(n.name,&hash)!=VISE_OK || hash!=n.hash) return false;
    }
    return true;
}
std::optional<VehicleReading> VehicleResolver::read_driver_vehicle(bool detailed, const char** unavailable) const noexcept {
    // Diagnostic stage only. Missing native data does not establish that the driver left.
    if(unavailable)*unavailable="player-unavailable";
    vise::NativeCall c;
    if (!invoke(host_,N::PLAYER::PLAYER_PED_ID,c,2)) return {};
    const auto ped=c.return_handle();
    if (!exists(host_,ped)) return {};

    c.reset();
    if(unavailable)*unavailable="vehicle-unavailable";
    c.push_handle(ped);
    c.push_bool(false); // never include last vehicle
    if (!invoke(host_,N::PED::GET_VEHICLE_PED_IS_USING,c,2)) return {};
    const auto vehicle=c.return_handle();
    if (!exists(host_,vehicle)) return {};

    c.reset();
    c.push_handle(vehicle);
    if(unavailable)*unavailable="driver-seat-unconfirmed";
    c.push_i32(-1); // driver seat, documented 3-cell ABI
    if (!invoke(host_,N::VEHICLE::GET_PED_IN_VEHICLE_SEAT,c,2) || c.return_handle()!=ped)
        return {};

    if(unavailable)*unavailable="model-unavailable";
    VehicleReading r{vehicle,0,0,{},{}};
    c.reset();
    c.push_handle(vehicle);
    if (!invoke(host_,N::ENTITY::GET_ENTITY_MODEL,c,1)) return {};
    r.model=c.return_u64();
    if (!r.model) return {};

    c.reset();
    c.push_handle(vehicle);
    if(unavailable)*unavailable="speed-unavailable";
    if (!invoke(host_,N::ENTITY::GET_ENTITY_SPEED,c,1)) return {};
    r.speed_mps=c.return_f32();

    if(!detailed){
        if(!std::isfinite(r.speed_mps)||r.speed_mps<0.f||!exists(host_,vehicle))return {};
        if(unavailable)*unavailable=nullptr;
        return r;
    }

    c.reset();
    c.push_handle(vehicle);
    if(unavailable)*unavailable="velocity-unavailable";
    c.push_i32(-1); // root entity velocity, not wheel/bone
    if (!invoke(host_,N::ENTITY::GET_ENTITY_VELOCITY,c,2)) return {};
    r.velocity=c.return_vec3();

    c.reset();
    c.push_handle(vehicle);
    if(unavailable)*unavailable="forward-unavailable";
    if (!invoke(host_,N::ENTITY::GET_ENTITY_FORWARD_VECTOR,c,2)) return {};
    r.forward=c.return_vec3();

    if(unavailable)*unavailable="invalid-vehicle-reading";
    if (!std::isfinite(r.speed_mps) || r.speed_mps<0.0f ||
        !finite(r.velocity) || !finite(r.forward) || !exists(host_,vehicle)) return {};
    if(unavailable)*unavailable=nullptr;
    return r;
}
}


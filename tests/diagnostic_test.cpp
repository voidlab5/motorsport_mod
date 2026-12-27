#include "telemetry.hpp"
#include <vise_natives.hpp>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>

namespace N=vise::natives;
namespace {
void require(bool b,const char* why) {
    if (!b) { std::cerr<<why<<'\n'; std::exit(1); }
}
constexpr vise::NativeHandle ped{12,34}, vehicle{56,78};
struct Fake {
    bool no_vehicle{}, passenger{}, short_return{}, fail{}, mismatch{}, bad_speed{};
    unsigned calls{};
};
void ret_handle(vise_native_ctx_v1* c,vise::NativeHandle h) {
    c->return_count=2; c->returns[0]=h.lo; c->returns[1]=h.hi;
}
void ret_vec(vise_native_ctx_v1* c,float x,float y,float z) {
    c->return_count=2;
    c->returns[0]=std::bit_cast<uint32_t>(x) | (uint64_t(std::bit_cast<uint32_t>(y))<<32);
    c->returns[1]=std::bit_cast<uint32_t>(z);
}
vise_status_t VISE_CALL cap(void*,vise_str_view_t name,int32_t* out) {
    *out=std::string_view(name.data,name.len)=="natives";
    return VISE_OK;
}
vise_status_t VISE_CALL resolve(void* ctx,vise_str_view_t name,uint64_t* out) {
    using namespace std::string_literals;
    const std::map<std::string,uint64_t> names{
        {"PLAYER::PLAYER_PED_ID",N::PLAYER::PLAYER_PED_ID},
        {"PED::GET_VEHICLE_PED_IS_USING",N::PED::GET_VEHICLE_PED_IS_USING},
        {"ENTITY::DOES_ENTITY_EXIST",N::ENTITY::DOES_ENTITY_EXIST},
        {"VEHICLE::GET_PED_IN_VEHICLE_SEAT",N::VEHICLE::GET_PED_IN_VEHICLE_SEAT},
        {"ENTITY::GET_ENTITY_MODEL",N::ENTITY::GET_ENTITY_MODEL},
        {"ENTITY::GET_ENTITY_SPEED",N::ENTITY::GET_ENTITY_SPEED},
        {"ENTITY::GET_ENTITY_VELOCITY",N::ENTITY::GET_ENTITY_VELOCITY},
        {"ENTITY::GET_ENTITY_FORWARD_VECTOR",N::ENTITY::GET_ENTITY_FORWARD_VECTOR}};
    const auto found=names.find(std::string(name.data,name.len));
    if (found==names.end()) return VISE_ERR_NOT_FOUND;
    *out=found->second+(static_cast<Fake*>(ctx)->mismatch?1:0);
    return VISE_OK;
}
vise_status_t VISE_CALL invoke(void* ctx,uint64_t hash,vise_native_ctx_v1* c) {
    auto& f=*static_cast<Fake*>(ctx);
    ++f.calls;
    if (f.fail) return VISE_ERR_UNAVAILABLE;
    const auto has_handle=[&](vise::NativeHandle h){return c->args[0]==h.lo && c->args[1]==h.hi;};
    switch (hash) {
    case N::PLAYER::PLAYER_PED_ID:
        require(c->arg_count==0,"ped arg count"); ret_handle(c,ped); break;
    case N::ENTITY::DOES_ENTITY_EXIST:
        require(c->arg_count==2 && (has_handle(ped)||has_handle(vehicle)),"exists handle");
        c->return_count=1; c->returns[0]=1; break;
    case N::PED::GET_VEHICLE_PED_IS_USING:
        require(c->arg_count==3 && has_handle(ped) && c->args[2]==0,"vehicle arg ABI");
        ret_handle(c,f.no_vehicle?vise::NativeHandle{}:vehicle); break;
    case N::VEHICLE::GET_PED_IN_VEHICLE_SEAT:
        require(c->arg_count==3 && has_handle(vehicle) && c->args[2]==0xFFFFFFFF,"driver arg ABI");
        ret_handle(c,f.passenger?vise::NativeHandle{ped.lo,ped.hi+1}:ped); break;
    case N::ENTITY::GET_ENTITY_MODEL:
        require(c->arg_count==2 && has_handle(vehicle),"model arg ABI");
        c->return_count=1; c->returns[0]=0x1234567887654321; break;
    case N::ENTITY::GET_ENTITY_SPEED:
        require(c->arg_count==2 && has_handle(vehicle),"speed arg ABI");
        c->return_count=f.short_return?0:1;
        c->returns[0]=f.bad_speed?0x7FC00000:std::bit_cast<uint32_t>(10.0f); break;
    case N::ENTITY::GET_ENTITY_VELOCITY:
        require(c->arg_count==3 && has_handle(vehicle) && c->args[2]==0xFFFFFFFF,"velocity arg ABI");
        ret_vec(c,10,0,0); break;
    case N::ENTITY::GET_ENTITY_FORWARD_VECTOR:
        require(c->arg_count==2 && has_handle(vehicle),"forward arg ABI");
        ret_vec(c,1,0,0); break;
    default:
        require(false,"unexpected native (writes forbidden)");
    }
    return VISE_OK;
}
}
int main() {
    Fake f;
    vise_host_api_v1 host{};
    host.size=sizeof(host); host.abi_major=1; host.abi_minor=1;
    host.ctx=&f; host.query_capability=&cap; host.resolve_native_name=&resolve;
    host.invoke_native=&invoke;
    motorsport::VehicleResolver resolver{vise::Host(&host)};
    require(resolver.native_map_matches(),"map");
    f.mismatch=true; require(!resolver.native_map_matches(),"reject mismatch"); f.mismatch=false;
    auto r=resolver.read_driver_vehicle();
    require(r && r->vehicle==vehicle && r->model==0x1234567887654321ULL && r->speed_mps==10,"valid sample");
    f.no_vehicle=true; require(!resolver.read_driver_vehicle(),"reject on foot"); f.no_vehicle=false;
    f.passenger=true; require(!resolver.read_driver_vehicle(),"passenger not driver"); f.passenger=false;
    f.short_return=true; require(!resolver.read_driver_vehicle(),"reject short return"); f.short_return=false;
    f.bad_speed=true; require(!resolver.read_driver_vehicle(),"reject NaN"); f.bad_speed=false;
    f.fail=true; require(!resolver.read_driver_vehicle(),"reject failed status"); f.fail=false;

    motorsport::Telemetry telemetry;
    auto a=telemetry.ingest(0,16.67,r);
    require(a && !a->longitudinal_g,"first sample no derivative");
    r->velocity.x=11;
    auto b=telemetry.ingest(0.1,16.67,r);
    require(b && b->session==a->session && b->longitudinal_g &&
            std::abs(*b->longitudinal_g-10/9.80665)<1e-5,"longitudinal G estimate");
    r->velocity.y=1;
    auto left=telemetry.ingest(0.2,16.67,r);
    require(left && left->lateral_g_left && *left->lateral_g_left>1,"left G sign");
    r->vehicle.hi++;
    auto switched=telemetry.ingest(0.3,16.67,r);
    require(switched && switched->session!=b->session && !switched->yaw_rad_s,"new generation");
    auto gap=telemetry.ingest(1.0,16.67,r);
    require(gap && gap->session!=switched->session && !gap->longitudinal_g,"large time gap");
    require(!telemetry.ingest(1.1,16.67,{}),"on foot resets sample");
    auto again=telemetry.ingest(1.2,16.67,r);
    require(again && again->session!=gap->session && !again->longitudinal_g,"new session after exit");
    r->forward={-1,0.001f,0}; (void)telemetry.ingest(1.3,16.67,r);
    r->forward={-1,-0.001f,0}; auto yaw=telemetry.ingest(1.4,16.67,r);
    require(yaw && yaw->yaw_rad_s && std::abs(*yaw->yaw_rad_s)<0.1,"yaw angle wrap");
    std::cout<<"Diagnostic tests passed; "<<f.calls<<" mocked read-only native invocations.\n";
}

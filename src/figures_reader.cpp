#include "figures_reader.hpp"
#include "manual_transmission.hpp"
#include "weight.hpp"

namespace motorsport {
namespace {
struct Title {
    bool read(uintptr_t at,void* out,size_t size) const noexcept {return TopSpeedBackend::copy(at,out,size);}
};
// The body of a car: its collider's archetype holds the mass and the damping
// (constant at +0x70, on the speed at +0x80, on its square at +0x90).
bool read_resistance(uintptr_t car,CarFacts& out) noexcept {
    uintptr_t collider{},archetype{};
    if(!TopSpeedBackend::copy(car+0x38,&collider,sizeof(collider))||!collider||
       !TopSpeedBackend::copy(collider+0x08,&archetype,sizeof(archetype))||!archetype||
       !TopSpeedBackend::copy(archetype+0x70,&out.resist,sizeof(out.resist))||
       !TopSpeedBackend::copy(archetype+0x80,&out.resist_speed,sizeof(out.resist_speed))||
       !TopSpeedBackend::copy(archetype+0x90,&out.resist_square,sizeof(out.resist_square)))return false;
    return out.resist>=0.f&&out.resist<1.f&&out.resist_speed>=0.f&&out.resist_speed<0.2f&&
           out.resist_square>0.f&&out.resist_square<0.01f;
}
}
std::optional<CarFacts> read_car_facts(TopSpeedBackend& backend,const VehicleReading& driver,const EngineCurve& curve) noexcept {
    try {
        CarFacts out{};out.curve=curve;
        const auto parts=backend.observe_parts(driver.vehicle);
        WeightTarget weight{};Title title;
        if(!parts||!parts->figures)return {};
        const auto found=find_weight(title,parts->figures,weight);
        if(found!=WeightState::applied&&found!=WeightState::shared)return {};
        out.mass=weight.model_mass;
        const auto car=backend.observe_entity(driver.vehicle);
        if(!car||!read_resistance(*car,out))return {};
        const auto tyres=backend.observe_tyres(driver.vehicle);
        if(!tyres||!(tyres->own_front>0.f)||!(tyres->own_rear>0.f))return {};
        out.grip_front=tyres->own_front;out.grip_rear=tyres->own_rear;
        const auto driven=backend.observe_driven(driver.vehicle);
        if(!driven||(!driven->front&&!driven->rear))return {};
        out.front_driven=driven->front;out.rear_driven=driven->rear;
        const auto target=backend.observe_manual_target(driver.vehicle);
        if(!target||!ManualTransmission::read_gearing(target->gearbox,out.gears))return {};
        out.wheel_radius=target->wheel_radius;
        return out;
    }catch(...){return {};}
}
}

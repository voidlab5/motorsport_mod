#pragma once
// The physics side of the downforce. The title's downforce routine (0x1424f9a00,
// called by the moving step) ends by handing one force and one torque to
// 0x145193bd0: (step context, force, torque, step length). The mod takes that
// call's place for the player's car and adds its own forces to the two, each at
// its end of the car, with torque = r x F about the centre of mass, as the
// title's suspension does it (docs/AERO_PARTS.md).
//
// Read is a callable `bool read(uintptr_t, void*, size_t)`, so the tests can
// stand in for the title.
#include "aero.hpp"
#include <array>

namespace motorsport {
// In the step context, the vehicle and the body's state.
inline constexpr uintptr_t step_vehicle=0x08,step_state=0x10;
// In the state: velocity, forward and up axes, centre of mass.
inline constexpr uintptr_t state_velocity=0x200,state_forward=0x230,state_up=0x240,state_centre=0x250;
// In the vehicle: its wheel count, mass, wheels and where each wheel's strut
// takes force, in the world. A wheel's fore-aft place in the car is at +0x11b4.
inline constexpr uintptr_t vehicle_wheel_count=0x64,vehicle_mass=0x78,vehicle_wheels=0x2e8,vehicle_wheel_places=0x2870,
    wheel_fore_aft=0x11b4,wheel_tyre=0xae0,tyre_load=0xdc;
inline constexpr int aero_max_wheels=16;

struct Vec3 {
    float x{},y{},z{};
};
inline Vec3 operator+(const Vec3& a,const Vec3& b) noexcept {return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline Vec3 operator-(const Vec3& a,const Vec3& b) noexcept {return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline Vec3 operator*(const Vec3& a,float s) noexcept {return {a.x*s,a.y*s,a.z*s};}
inline float dot(const Vec3& a,const Vec3& b) noexcept {return a.x*b.x+a.y*b.y+a.z*b.z;}
inline Vec3 cross(const Vec3& a,const Vec3& b) noexcept {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline bool finite3(const Vec3& v) noexcept {return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}

// What the car is doing this step, as far as the downforce needs it.
struct AeroCar {
    Vec3 velocity,forward,up,centre;
    // Where each end takes its force: the mean of its wheels' places.
    Vec3 front,rear;
    float mass{},speed{};
    // Mean tyre load of each end, newtons; for the record only.
    float front_load{},rear_load{};
};
// False when the car cannot be read, a figure is not plausible or it has no
// wheel at one of its ends.
template<class Read> bool read_aero_car(Read&& read,uintptr_t context,AeroCar& out) noexcept {
    const auto get=[&read](uintptr_t at,auto& value){return read(at,static_cast<void*>(&value),sizeof(value));};
    uintptr_t vehicle{},state{};
    if(!context||!get(context+step_vehicle,vehicle)||!vehicle||!get(context+step_state,state)||!state)return false;
    int32_t count{};
    if(!get(state+state_velocity,out.velocity)||!get(state+state_forward,out.forward)||!get(state+state_up,out.up)||
       !get(state+state_centre,out.centre)||!get(vehicle+vehicle_mass,out.mass)||!get(vehicle+vehicle_wheel_count,count)||
       count<2||count>aero_max_wheels||!(out.mass>20.f&&out.mass<200000.f))return false;
    // Axes must be unit vectors, or this is not the state it is taken for.
    const float f=dot(out.forward,out.forward),u=dot(out.up,out.up);
    if(!(f>0.9f&&f<1.1f&&u>0.9f&&u<1.1f)||!finite3(out.velocity)||!finite3(out.centre))return false;
    int fronts=0,rears=0;Vec3 front{},rear{};float front_load=0.f,rear_load=0.f;
    for(int i=0;i<count;++i){
        uintptr_t wheel{};float y{},load{};Vec3 place{};
        if(!get(vehicle+vehicle_wheels+uintptr_t(i)*8,wheel)||!wheel||!get(wheel+wheel_fore_aft,y)||
           !get(vehicle+vehicle_wheel_places+uintptr_t(i)*16,place)||!finite3(place)||!std::isfinite(y))return false;
        // A strut far from the body is not one.
        const Vec3 away=place-out.centre;
        if(!(dot(away,away)<400.f))return false;
        if(!get(wheel+wheel_tyre+tyre_load,load)||!std::isfinite(load))load=0.f;
        if(y>=0.f){front=front+place;front_load+=load;++fronts;}
        else {rear=rear+place;rear_load+=load;++rears;}
    }
    if(!fronts||!rears)return false;
    out.front=front*(1.f/float(fronts));out.rear=rear*(1.f/float(rears));
    out.front_load=front_load/float(fronts);out.rear_load=rear_load/float(rears);
    out.speed=dot(out.velocity,out.forward);
    return std::isfinite(out.speed);
}

// What is added to the title's force and torque.
struct AeroAdded {Vec3 force,torque;AeroForce parts;};
inline AeroAdded aero_added(const AeroCar& car,const AeroBuild& build) noexcept {
    AeroAdded out{};
    out.parts=aero_force(build,car.speed);
    const Vec3 front=car.up*-out.parts.front,rear=car.up*-out.parts.rear,drag=car.forward*-out.parts.drag;
    // Drag acts through the centre of mass: it turns nothing.
    out.force=front+rear+drag;
    out.torque=cross(car.front-car.centre,front)+cross(car.rear-car.centre,rear);
    return out;
}
}

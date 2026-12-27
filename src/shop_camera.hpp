#pragma once
// The shop's camera: a view of the car for each kind of part, from the places
// the title's own shop uses (docs/SHOP_RECON.md, measured on one car), gliding
// from one to the next. Its hood is opened for the engine and shut again if it
// was the shop that opened it.
#include "shop_catalog.hpp"
#include <vise.hpp>
#include <vise_natives.hpp>
#include <cmath>

namespace motorsport::shopui {
struct View {
    // From the car: metres right, forward and up; where it looks, in degrees,
    // 0 the way the car faces and growing to the left; and the lens.
    float right{},forward{},up{},yaw{},pitch{},fov{45.f};
    bool hood{};
};
inline constexpr View view_of(Camera c) noexcept {
    switch(c){
    case Camera::front:return {0.f,4.6f,0.7f,180.f,-9.f,45.f};
    case Camera::side:return {-4.6f,0.6f,0.9f,-96.f,-10.f,45.f};
    case Camera::rear:return {-0.6f,-4.7f,1.4f,-9.f,-16.f,45.f};
    case Camera::plate:return {0.f,-4.2f,0.7f,0.f,-10.f,40.f};
    case Camera::wheel:return {-1.9f,1.5f,-0.1f,-91.f,0.f,51.f};
    case Camera::engine:return {-0.8f,3.4f,2.2f,-160.f,-40.f,47.f,true};
    case Camera::inside:return {0.1f,-0.3f,0.7f,15.f,-30.f,76.f};
    case Camera::high:return {-2.2f,1.7f,2.6f,-130.f,-30.f,45.f};
    // The title's own view of the hood pages (docs/SHOP_RECON.md).
    case Camera::hood:return {0.f,4.f,1.9f,180.f,-30.f,47.f};
    default:return {-3.1f,4.0f,1.3f,-140.f,-10.f,45.f};
    }
}
inline constexpr float radians=0.01745329252f;
// The short way round, in degrees.
inline float turn_between(float from,float to) noexcept {return std::remainder(to-from,360.f);}
// `t` from 0 to 1. Outside the car it goes round it, not through it.
inline View between(const View& a,const View& b,float t) noexcept {
    t=std::clamp(t,0.f,1.f);
    t=t*t*(3.f-2.f*t);
    const auto mix=[t](float x,float y){return x+(y-x)*t;};
    View out{};
    out.up=mix(a.up,b.up);out.yaw=a.yaw+turn_between(a.yaw,b.yaw)*t;out.pitch=mix(a.pitch,b.pitch);out.fov=mix(a.fov,b.fov);
    out.hood=b.hood;
    const float ra=std::hypot(a.right,a.forward),rb=std::hypot(b.right,b.forward);
    if(ra<1.f||rb<1.f){out.right=mix(a.right,b.right);out.forward=mix(a.forward,b.forward);return out;}
    const float from=std::atan2(a.forward,a.right)/radians,angle=(from+turn_between(from,std::atan2(b.forward,b.right)/radians)*t)*radians;
    const float r=mix(ra,rb);
    out.right=r*std::cos(angle);out.forward=r*std::sin(angle);
    return out;
}
// Round the car, the look turning with it. Not from the driver's seat, where it
// turns the head.
inline View turned(View v,float degrees,float tilt) noexcept {
    v.pitch=std::clamp(v.pitch+tilt,-60.f,20.f);
    v.yaw+=degrees;
    if(std::hypot(v.right,v.forward)<1.f)return v;
    const float c=std::cos(degrees*radians),s=std::sin(degrees*radians);
    const float right=v.right*c-v.forward*s;
    v.forward=v.right*s+v.forward*c;v.right=right;
    return v;
}
// What R3 steps through after the section's own view.
inline constexpr std::array<Camera,5> spare_views{Camera::overview,Camera::front,Camera::side,Camera::rear,Camera::high};

class ShopCamera {
public:
    static constexpr uint64_t glide_ms=500;
    static constexpr int hood_door=4;
    // The view a page asks for. Another page's view ends a chosen one.
    void want(Camera camera,uint64_t now) noexcept {
        if(asked_&&*asked_==camera)return;
        asked_=camera;extra_=0;go(view_of(camera),now);
    }
    void next(uint64_t now) noexcept {
        if(!asked_)return;
        do extra_=(extra_+1)%int(spare_views.size()+1);while(extra_&&spare_views[size_t(extra_-1)]==*asked_);
        go(view_of(extra_?spare_views[size_t(extra_-1)]:*asked_),now);
    }
    // The right stick, -1 to 1 each way.
    void orbit(float across,float down,float seconds) noexcept {
        const auto dead=[](float v){return std::abs(v)<0.15f||!std::isfinite(v)?0.f:std::clamp(v,-1.f,1.f);};
        turn_+=dead(across)*110.f*seconds;
        tilt_=std::clamp(tilt_-dead(down)*45.f*seconds,-35.f,25.f);
    }
    // Once a tick while a page is up.
    void frame(const vise::Host& host,vise::NativeHandle car,uint64_t now) noexcept {
        if(!asked_||!car.valid())return;
        namespace C=vise::natives::CAMERA;
        const View v=turned(at(now),turn_,tilt_);
        const auto eye=place(host,car,{v.right,v.forward,v.up});
        const float flat=std::cos(v.pitch*radians);
        const auto aim=place(host,car,{v.right-std::sin(v.yaw*radians)*flat,v.forward+std::cos(v.yaw*radians)*flat,v.up+std::sin(v.pitch*radians)});
        if(!eye||!aim)return;
        const float dx=aim->x-eye->x,dy=aim->y-eye->y,dz=aim->z-eye->z;
        const vise::Vec3 turn{std::atan2(dz,std::hypot(dx,dy)),0.f,std::atan2(-dx,dy)};
        if(!camera_){
            vise::NativeCall c;
            // Makes it, not active yet.
            c.push_u32(script_camera);c.push_vec3(*eye);c.push_vec3(turn);c.push_f32(v.fov);c.push_bool(true);c.push_i32(2);
            if(host.invoke_native(C::CREATE_CAMERA_WITH_PARAMS,c)!=VISE_OK||!c.ctx.return_count||!(camera_=c.return_i32()))return;
            active(host,true);render(host,true);
        }else{
            vise::NativeCall c;c.push_i32(camera_);c.push_vec3(*eye);c.push_bool(true);(void)host.invoke_native(C::SET_CAM_COORD,c);
            vise::NativeCall r;r.push_i32(camera_);r.push_vec3(turn);r.push_i32(2);r.push_bool(true);(void)host.invoke_native(C::SET_CAM_ROT,r);
            vise::NativeCall f;f.push_i32(camera_);f.push_f32(v.fov);(void)host.invoke_native(C::SET_CAM_FOV,f);
        }
        hood(host,car,v.hood);
    }
    // The title's camera back, and the hood as it was.
    void close(const vise::Host& host,vise::NativeHandle car) noexcept {
        if(camera_){
            render(host,false);active(host,false);
            vise::NativeCall c;c.push_i32(camera_);c.push_bool(false);(void)host.invoke_native(vise::natives::CAMERA::DESTROY_CAM,c);
        }
        if(car.valid())hood(host,car,false);
        *this=ShopCamera{};
    }
    [[nodiscard]] bool showing() const noexcept {return camera_!=0;}
    [[nodiscard]] View at(uint64_t now) const noexcept {
        return since_&&now-since_<glide_ms?between(from_,to_,float(now-since_)/float(glide_ms)):to_;
    }
private:
    // "DEFAULT_SCRIPTED_CAMERA", hashed.
    static constexpr uint32_t script_camera=0x019286a9;
    void go(const View& to,uint64_t now) noexcept {
        // The first view is there at once.
        from_=since_||placed_?turned(at(now),turn_,tilt_):to;
        since_=placed_?now:0;placed_=true;to_=to;turn_=tilt_=0.f;
    }
    static std::optional<vise::Vec3> place(const vise::Host& host,vise::NativeHandle car,vise::Vec3 offset) noexcept {
        vise::NativeCall c;c.push_handle(car);c.push_vec3(offset);
        if(host.invoke_native(vise::natives::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,c)!=VISE_OK||c.ctx.return_count<2)return {};
        const auto v=c.return_vec3();
        if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))return {};
        return v;
    }
    void active(const vise::Host& host,bool on) const noexcept {
        vise::NativeCall c;c.push_i32(camera_);c.push_bool(on);(void)host.invoke_native(vise::natives::CAMERA::SET_CAM_ACTIVE,c);
    }
    static void render(const vise::Host& host,bool on) noexcept {
        vise::NativeCall c;c.push_bool(on);c.push_bool(false);c.push_i32(0);c.push_bool(true);c.push_bool(false);c.push_i32(0);
        (void)host.invoke_native(vise::natives::CAMERA::RENDER_SCRIPT_CAMS,c);
    }
    void hood(const vise::Host& host,vise::NativeHandle car,bool open) noexcept {
        if(open==hood_)return;
        hood_=open;
        namespace V=vise::natives::VEHICLE;
        if(open){
            vise::NativeCall ask;ask.push_handle(car);ask.push_i32(hood_door);
            // One that is open already is the player's.
            if(host.invoke_native(V::GET_VEHICLE_DOOR_ANGLE_RATIO,ask)!=VISE_OK||!ask.ctx.return_count||!(ask.return_f32()<0.1f))return;
            vise::NativeCall c;c.push_handle(car);c.push_i32(hood_door);c.push_bool(false);c.push_bool(false);
            ours_=host.invoke_native(V::SET_VEHICLE_DOOR_OPEN,c)==VISE_OK;
        }else if(ours_){
            vise::NativeCall c;c.push_handle(car);c.push_i32(hood_door);c.push_bool(false);
            (void)host.invoke_native(V::SET_VEHICLE_DOOR_SHUT,c);
            ours_=false;
        }
    }
    std::optional<Camera> asked_;
    int extra_{},camera_{};
    View from_{},to_{};
    uint64_t since_{};
    bool placed_{},hood_{},ours_{};
    float turn_{},tilt_{};
};
}

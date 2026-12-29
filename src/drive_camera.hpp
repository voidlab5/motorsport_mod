#pragma once
// Driving cameras fixed to the car, as the reference game has them: the mouse
// does not turn them. C turns them on and steps through them; arrow down, which
// is the title's own camera key, gives the title's cameras back.
#include <vise.hpp>
#include <vise_natives.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace motorsport::drive {
enum class Mode { chase, cockpit, bonnet, bumper };
inline constexpr int modes=4;
inline const char* mode_name(Mode m) noexcept {
    switch(m){
    case Mode::cockpit:return "cockpit";
    case Mode::bonnet:return "bonnet";
    case Mode::bumper:return "bumper";
    default:return "chase";
    }
}
// Which camera is asked for, from the two keys as they are held. The last one
// used comes back the next time C is pressed.
struct Selector {
    bool on{};
    Mode mode{Mode::chase};
    bool cycle_was{},game_was{},pad_was{};
    void keys(bool cycle,bool game) noexcept {
        if(game&&!game_was)on=false;
        else if(cycle&&!cycle_was){
            if(on)mode=Mode((int(mode)+1)%modes);
            on=true;
        }
        cycle_was=cycle;game_was=game;
    }
    // The pad's one button: through ours and back to the title's.
    void pad(bool down) noexcept {
        if(down&&!pad_was){
            if(!on){on=true;mode=Mode::chase;}
            else if(mode==Mode::bumper)on=false;
            else mode=Mode(int(mode)+1);
        }
        pad_was=down;
    }
    // While the keys are not ours to read, one held is not a press afterwards.
    void deaf() noexcept {cycle_was=game_was=pad_was=true;}
};
// The car's size about its own origin: right, forward and up, in metres.
struct Size {float min_x{},min_y{},min_z{},max_x{},max_y{},max_z{};};
inline bool sensible(const Size& s) noexcept {
    const auto span=[](float low,float high){return std::isfinite(low)&&std::isfinite(high)&&high-low>0.3f&&high-low<30.f;};
    return span(s.min_x,s.max_x)&&span(s.min_y,s.max_y)&&span(s.min_z,s.max_z);
}
// The front of the driver's face from the places of all the bones, in the car's
// frame. The head's are the highest inside the car and by far the most, so the
// middle one of them is in the head; hands on the wheel reach as high and much
// further forward, but to the sides. Nothing when too few are there to be a head.
inline std::optional<vise::Vec3> face_of(std::span<const vise::Vec3> bones,const Size& s) {
    std::vector<vise::Vec3> in;
    for(const auto& b:bones)
        if(std::isfinite(b.x+b.y+b.z)&&b.x>=s.min_x&&b.x<=s.max_x&&b.y>=s.min_y&&b.y<=s.max_y&&b.z>=0.5f*(s.min_z+s.max_z)-0.4f&&b.z<=s.max_z+0.1f)
            in.push_back(b);
    if(in.empty())return {};
    const float top=std::max_element(in.begin(),in.end(),[](const auto& a,const auto& b){return a.z<b.z;})->z;
    std::erase_if(in,[top](const auto& b){return b.z<top-0.22f;});
    const auto middle=[&in](auto of){
        std::vector<float> all;for(const auto& b:in)all.push_back(of(b));
        std::nth_element(all.begin(),all.begin()+all.size()/2,all.end());
        return all[all.size()/2];
    };
    if(in.size()<5)return {};
    const float across=middle([](const auto& b){return b.x;});
    std::erase_if(in,[across](const auto& b){return std::abs(b.x-across)>0.12f;});
    // From the middle of the head to just past the nose.
    return vise::Vec3{across,middle([](const auto& b){return b.y;})+0.11f,middle([](const auto& b){return b.z;})};
}
// Where a camera sits in the car's own frame, how far it looks down (radians),
// its lens (degrees), whether it keeps the horizon level, and how far it looks
// to the left of the way the car points (radians).
struct Seat {float right{},forward{},up{},dip{},fov{};bool level{};float yaw{};};
// How the car is moving: how fast it turns (radians a second, to the left), and
// its speed forward and to the right (metres a second).
struct Motion {float turning{},ahead{},aside{};};
// How far a camera gives with the car: a look to the left. The camera itself
// stays where it is on the car: attaching it anew while driving smears the
// picture, as a jump would.
struct Sway {float yaw{};};
// The chase camera trails the car into a turn and follows where a sliding car
// is going. From the driver's eyes it is a glance into the corner. The bonnet
// and bumper hardly give at all.
inline Sway sway_for(Mode mode,const Motion& m) noexcept {
    if(!std::isfinite(m.turning+m.ahead+m.aside))return {};
    // Which way it goes means little at a crawl, and nothing backwards.
    const float share=std::clamp((m.ahead-2.f)/8.f,0.f,1.f);
    const float slide=share>0.f?std::atan2(-m.aside,m.ahead):0.f;
    const float turning=std::clamp(m.turning,-2.5f,2.5f);
    // Small: with the camera in place, a turned look carries the car across the screen.
    if(mode==Mode::chase)return {std::clamp(share*0.15f*slide-0.045f*turning,-0.09f,0.09f)};
    const float glance=std::clamp(0.05f*turning+share*0.12f*slide,-0.09f,0.09f);
    return {mode==Mode::cockpit?glance:0.3f*glance};
}
// Gives the way over a moment, so the camera does not twitch with the wheel.
struct Lean {
    Sway now{};
    Sway step(const Sway& to,float seconds) noexcept {
        now.yaw+=(to.yaw-now.yaw)*(1.f-std::exp(-std::clamp(seconds,0.f,0.5f)/0.18f));
        return now;
    }
};
inline Seat swayed(Seat seat,const Sway& s) noexcept {seat.yaw+=s.yaw;return seat;}
// `face` is the driver's (face_of), where it was found.
inline Seat seat_of(Mode mode,const Size& s,const std::optional<vise::Vec3>& face) noexcept {
    const float length=s.max_y-s.min_y,width=s.max_x-s.min_x;
    switch(mode){
    case Mode::cockpit:
        // Just in front of the face, so that the arms and the wheel are in view.
        if(face)return {face->x,face->y+0.02f,face->z+0.03f,0.05f,68.f,false};
        return {-0.2f*width,0.22f-0.04f*length,s.max_z-0.27f,0.05f,68.f,false};
    case Mode::bonnet:return {0.f,0.14f*length,s.max_z-0.12f,0.06f,62.f,false};
    case Mode::bumper:return {0.f,s.max_y+0.04f,s.min_z+0.34f*(s.max_z-s.min_z),0.02f,62.f,false};
    default:return {0.f,s.min_y-3.3f,s.max_z+0.65f,0.13f,56.f,true};
    }
}
// A heading for the title's map: whole degrees from -180 to 180, as its own
// camera's heading comes to it. Its "not locked" value, -360, is never one.
inline int16_t map_heading(float degrees) noexcept {
    return std::isfinite(degrees)?int16_t(std::lround(std::remainder(degrees,360.f))):int16_t(0);
}
class Camera {
public:
    // Once a tick while one is asked for. False when the title would not make it.
    bool frame(const vise::Host& host,vise::NativeHandle car,const Seat& seat) noexcept {
        namespace C=vise::natives::CAMERA;
        vise::NativeCall ask;
        if(!car.valid()||!ask.push_handle(car)||!ask.push_i32(2)||
           host.invoke_native(vise::natives::ENTITY::GET_ENTITY_ROTATION,ask)!=VISE_OK||ask.ctx.return_count<2)return false;
        const auto body=ask.return_vec3();
        if(!std::isfinite(body.x)||!std::isfinite(body.y)||!std::isfinite(body.z))return false;
        const vise::Vec3 turn{body.x-seat.dip,seat.level?0.f:body.y,body.z+seat.yaw};
        const vise::Vec3 at{seat.right,seat.forward,seat.up};
        if(!camera_){
            vise::NativeCall c;
            c.push_u32(script_camera);c.push_vec3(at);c.push_vec3(turn);c.push_f32(seat.fov);c.push_bool(true);c.push_i32(2);
            if(host.invoke_native(C::CREATE_CAMERA_WITH_PARAMS,c)!=VISE_OK||!c.ctx.return_count||!(camera_=c.return_i32()))return false;
            attached_={};lens_=0.f;
        }
        // The title carries it with the car, after the car has moved.
        if(!(car==attached_)||at.x!=held_.x||at.y!=held_.y||at.z!=held_.z){
            vise::NativeCall c;c.push_i32(camera_);c.push_handle(car);c.push_vec3(at);c.push_bool(true);
            if(host.invoke_native(C::ATTACH_CAM_TO_ENTITY,c)!=VISE_OK)return false;
            attached_=car;held_=at;
        }
        // Not marked as moved: the title takes a marked camera for one that
        // jumped, and the picture smears while the car turns.
        vise::NativeCall r;r.push_i32(camera_);r.push_vec3(turn);r.push_i32(2);r.push_bool(false);(void)host.invoke_native(C::SET_CAM_ROT,r);
        if(seat.fov!=lens_){
            vise::NativeCall f;f.push_i32(camera_);f.push_f32(seat.fov);(void)host.invoke_native(C::SET_CAM_FOV,f);
            vise::NativeCall n;n.push_i32(camera_);n.push_f32(0.08f);(void)host.invoke_native(C::SET_CAM_NEAR_CLIP,n);
            lens_=seat.fov;
        }
        if(!shown_){active(host,true);render(host,true);shown_=true;}
        turn_=turn;
        return true;
    }
    // The title's camera back.
    void close(const vise::Host& host) noexcept {
        if(camera_){
            if(shown_){render(host,false);active(host,false);}
            vise::NativeCall c;c.push_i32(camera_);c.push_bool(false);(void)host.invoke_native(vise::natives::CAMERA::DESTROY_CAM,c);
        }
        *this=Camera{};
    }
    [[nodiscard]] bool showing() const noexcept {return shown_;}
    // How the car moves, from its heading since the last tick and its speed.
    Motion motion(const vise::Host& host,vise::NativeHandle car,float seconds) noexcept {
        namespace E=vise::natives::ENTITY;
        vise::NativeCall turn,speed;
        Motion out{};
        if(!car.valid()||!turn.push_handle(car)||!turn.push_i32(2)||host.invoke_native(E::GET_ENTITY_ROTATION,turn)!=VISE_OK||turn.ctx.return_count<2)return out;
        const float heading=turn.return_vec3().z;
        if(car==moved_&&seconds>0.001f&&seconds<0.5f)out.turning=std::remainder(heading-heading_,6.2831853f)/seconds;
        moved_=car;heading_=heading;
        if(speed.push_handle(car)&&speed.push_bool(true)&&host.invoke_native(E::GET_ENTITY_SPEED_VECTOR,speed)==VISE_OK&&speed.ctx.return_count>=2){
            const auto v=speed.return_vec3();out.ahead=v.y;out.aside=v.x;
        }
        return out;
    }
    [[nodiscard]] vise::Vec3 turn() const noexcept {return turn_;}
private:
    // "DEFAULT_SCRIPTED_CAMERA", hashed.
    static constexpr uint32_t script_camera=0x019286a9;
    void active(const vise::Host& host,bool on) const noexcept {
        vise::NativeCall c;c.push_i32(camera_);c.push_bool(on);(void)host.invoke_native(vise::natives::CAMERA::SET_CAM_ACTIVE,c);
    }
    static void render(const vise::Host& host,bool on) noexcept {
        vise::NativeCall c;c.push_bool(on);c.push_bool(false);c.push_i32(0);c.push_bool(true);c.push_bool(false);c.push_i32(0);
        (void)host.invoke_native(vise::natives::CAMERA::RENDER_SCRIPT_CAMS,c);
    }
    int camera_{};
    float lens_{};
    bool shown_{};
    vise::NativeHandle attached_{},moved_{};
    vise::Vec3 held_{},turn_{};
    float heading_{};
};
}

#pragma once
// A painted screen as calls of the title's sprite function: places and sizes
// are shares of the screen, the middle first.
#include "ui_draw.hpp"
#include <vise.hpp>
#include <cmath>
#include <cstdint>
#include <string>

namespace motorsport::ui {
struct Sprite {
    uint64_t key{};
    uint32_t texture{};
    float x{},y{},w{},h{},turn{};
    Colour colour{};
    float u0{},v0{},u1{},v1{};
};
// The title turns a sprite the other way round from the canvas (whose angle is
// clockwise on screen), and in the screen's own units of 0 to 1 each way, before
// it is stretched to the screen's shape. So a turned sprite is given the angle
// and width that land its long side where the canvas has it, and the height that
// keeps its thickness. `wide` is the screen's width over its height.
inline Sprite turned(Sprite s,float w,float h,float turn,float wide) noexcept {
    if(turn==0.f)return s;
    const float dx=w*std::cos(turn),dy=w*std::sin(turn);
    const float length=std::hypot(dx,dy*wide);
    s.w*=length/w;s.h*=w/length;s.turn=std::atan2(-dy*wide,dx);
    return s;
}
// `call` takes a Sprite and says whether to go on. Returns how many were sent.
struct Picture {uint64_t key{};uint32_t texture{};};
template<class Call> size_t send(const Canvas& canvas,Picture sheet,Picture finishes,const Atlas& atlas,Call&& call) {
    size_t sent=0;
    for(const auto& q:canvas.quads()){
        const Picture from=q.sheet==Sheet::font?Picture{atlas.key,atlas.texture}:q.sheet==Sheet::finishes?finishes:sheet;
        if(!from.key)continue;
        if(!call(turned(Sprite{from.key,from.texture,q.x/canvas.width(),q.y/1080.f,
                        q.w/canvas.width(),q.h/1080.f,q.turn,q.colour,q.u0,q.v0,q.u1,q.v1},q.w,q.h,q.turn,canvas.width()/1080.f)))break;
        ++sent;
    }
    return sent;
}

// The way past the 400 script sprites a frame the title holds: two of its
// functions hooked, so that ours go to a list of our own (sprite_list.hpp) and
// are drawn after its own every frame. There is one, as the title has one list.
class SpriteScreen {
public:
    // Hooks the title at `image`. False, with why(), when its code is not what
    // was expected; nothing is changed then.
    bool install(const vise::Host& host,uintptr_t image);
    [[nodiscard]] bool installed() const noexcept {return installed_;}
    // Which of the title's layers ours are put in; its own pictures use 4.
    void layer(int order) noexcept {layer_=order;}
    // Replaces what is on screen. Shown until the next, or for a moment.
    size_t show(const vise::Host& host,const Canvas&,uint64_t sheet_key,uint64_t finishes_key,const Atlas&);
    void hide() noexcept;
    // Both functions as they were. Waits for a frame being drawn to end.
    void release() noexcept;
    [[nodiscard]] const std::string& why() const noexcept {return why_;}
private:
    bool installed_{};
    int layer_{4};
    uint64_t native_{};
    std::string why_;
};
}

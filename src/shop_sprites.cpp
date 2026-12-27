#include "shop_sprites.hpp"
#include <vise_natives.hpp>
#include "entry_hook.hpp"
#include "shop_input.hpp"
#include "sprite_list.hpp"
#include <windows.h>
#include <atomic>

namespace motorsport::ui {
namespace {
using sprites::Entry;
struct Target {uint32_t rva;unsigned length;uint8_t bytes[8];};
// Title 1.0.2.1, tried live 2026-12-26 (spritetest/README.md): the next free
// entry of a script sprite list, the draw of a whole list, and of one entry,
// which is only called.
constexpr Target add_target{0x029e31f0,6,{0x8b,0x91,0x00,0x7d,0x00,0x00,0x48,0x81}};
constexpr Target draw_target{0x001e9ff0,7,{0x41,0x57,0x41,0x56,0x56,0x57,0x53,0x48}};
constexpr Target one_target{0x029e3220,8,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54}};
// A list not replaced this long is no longer drawn.
constexpr uint64_t keep_ms=150;
using Add=Entry*(*)(uint8_t*);
using DrawAll=void(*)(uint8_t*,uint32_t,uint32_t);
using DrawOne=void(*)(Entry*,uint32_t,uint32_t);

sprites::List ours;
Add original_add{};
DrawAll original_draw{};
DrawOne draw_one{};
// The thread whose sprite calls go to our list; 0 when none do.
std::atomic<DWORD> recording_thread{0};
std::atomic<bool> drawing{false};
std::atomic_flag painting=ATOMIC_FLAG_INIT;
std::atomic<int> inside{0};
hooks::Hook add_entry,draw_entry;
hooks::CodePages pages;
bool pages_ready{};

Entry* add_hook(uint8_t* list) {
    return recording_thread.load(std::memory_order_relaxed)==GetCurrentThreadId()?ours.add():original_add(list);
}
void draw_hook(uint8_t* list,uint32_t a,uint32_t b) {
    inside.fetch_add(1);
    original_draw(list,a,b);
    // Two threads never drew ours at once; if they should, one leaves it out.
    if(drawing.load(std::memory_order_acquire)&&!painting.test_and_set(std::memory_order_acquire)){
        ours.draw(GetTickCount64(),keep_ms,[&](Entry* e){draw_one(e,a,b);});
        painting.clear(std::memory_order_release);
    }
    inside.fetch_sub(1);
}
}

bool SpriteScreen::install(const vise::Host& host,uintptr_t image) {
    if(installed_)return true;
    if(!image){why_="the title was not found";return false;}
    // The other two are checked where they are hooked.
    if(!bytes_match(image+one_target.rva,one_target.bytes,8)){why_="the title's sprite code is not what was expected";return false;}
    if(host.resolve_native_name("GRAPHICS::_DRAW_SCRIPT_SPRITE_WITH_UV",&native_)!=VISE_OK||!native_){why_="there is no sprite call";return false;}
    // A thread may be inside a hook when the mod is swapped for a newer build.
    HMODULE self{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&draw_hook),&self)){
        why_="the mod cannot be kept loaded";return false;
    }
    draw_one=reinterpret_cast<DrawOne>(image+one_target.rva);
    if(!pages_ready){
        if(!pages.create(image,2)){why_="no memory near the title's code";return false;}
        original_add=reinterpret_cast<Add>(pages.trampoline(0));
        original_draw=reinterpret_cast<DrawAll>(pages.trampoline(1));
        if(!hooks::prepare(add_entry,image+add_target.rva,add_target.length,add_target.bytes,reinterpret_cast<void*>(&add_hook),pages.relay(0),pages.trampoline(0))||
           !hooks::prepare(draw_entry,image+draw_target.rva,draw_target.length,draw_target.bytes,reinterpret_cast<void*>(&draw_hook),pages.relay(1),pages.trampoline(1))||
           !pages.seal()){why_="the title's sprite code is not what was expected";return false;}
        pages_ready=true;
    }
    if(!hooks::arm(draw_entry)||!hooks::arm(add_entry)){
        (void)hooks::disarm(add_entry);(void)hooks::disarm(draw_entry);
        why_="the title's sprite code changed under us";return false;
    }
    installed_=true;why_.clear();
    return true;
}
size_t SpriteScreen::show(const vise::Host& host,const Canvas& canvas,uint64_t sheet_key,uint64_t finishes_key,const Atlas& atlas) {
    if(!installed_)return 0;
    // Set for ours alone, and back to the title's own afterwards.
    const auto order=[&host](int to){
        vise::NativeCall c;c.push_i32(to);(void)host.invoke_native(vise::natives::GRAPHICS::SET_SCRIPT_GFX_DRAW_ORDER,c);
    };
    order(layer_);
    ours.begin();
    recording_thread=GetCurrentThreadId();
    const size_t sent=send(canvas,{sheet_key,shopui::action_hash(sheet_name)},{finishes_key,shopui::action_hash(swatches::name)},atlas,[&](const Sprite& s){
        vise::NativeCall c;
        c.push_u64(s.key);c.push_u32(s.texture);
        for(const float v:{s.x,s.y,s.w,s.h,s.turn})c.push_f32(v);
        for(const uint8_t v:{s.colour.r,s.colour.g,s.colour.b,s.colour.a})c.push_i32(v);
        for(const float v:{s.u0,s.v0,s.u1,s.v1})c.push_f32(v);
        return host.invoke_native(native_,c)==VISE_OK;
    });
    recording_thread=0;
    order(4);
    ours.publish(GetTickCount64());
    drawing=true;
    return sent;
}
void SpriteScreen::hide() noexcept {
    if(!drawing.load())return;
    drawing=false;
    ours.begin();ours.publish(0);
}
void SpriteScreen::release() noexcept {
    if(!installed_)return;
    hide();
    (void)hooks::disarm(add_entry);(void)hooks::disarm(draw_entry);
    for(int i=0;i<200&&inside.load();++i)Sleep(5);
    installed_=false;
}
}

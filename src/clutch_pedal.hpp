#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string_view>

// The title takes both its clutch grip limit and its slip torque as engagement
// (gearbox+0x58) times a configured torque, and recomputes engagement from its
// own ramp (gearbox+0x54) every step. Lowering engagement right after that
// computation is a clutch pedal that leaves no state behind.
namespace motorsport {
// The stock ramp step: gearbox, two floats, one integer and five stack cells.
using ClutchStock=void(*)(uintptr_t,float,float,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);
inline constexpr float pedal_floored=1.f,pedal_half=0.625f;
// The reference game's clutch pedal: fully engaged below a quarter of its travel,
// open above seven eighths, linear between.
inline constexpr float bite_full=0.25f,bite_open=0.875f;
inline float bite_engagement(float pedal) noexcept {return std::clamp((bite_open-pedal)/(bite_open-bite_full),0.f,1.f);}
// Pedal 0 is released, 1 floored. Never raises the stock value, and leaves
// anything outside the known range alone.
inline float pedal_engagement(float stock,float pedal) noexcept {
    if(!std::isfinite(stock)||!std::isfinite(pedal)||stock<0.f||stock>1.001f||pedal<=0.f)return stock;
    return std::min(stock,bite_engagement(pedal));
}
// The pedal on its way up after the key is let go, at an even pace.
inline constexpr uint64_t release_ms=800;
inline float releasing_pedal(float from,uint64_t elapsed_ms) noexcept {
    if(elapsed_ms>=release_ms||!(from>0.f))return 0.f;
    const float x=float(elapsed_ms)/float(release_ms);
    return from*(1.f-x);
}
// The pedal's position, set by the script thread and read by the physics step.
// It lapses if the script thread stops refreshing it.
class PedalState {
public:
    static constexpr uint64_t lease_ms=1000;
    // Call on every script tick while the pedal is in use; 0 lets it come up.
    void set(float value,uint64_t now) noexcept {
        const float before=held_.exchange(value);
        if(value>0.f)released_at_=0;
        else if(before>0.f){from_=before;released_at_=now;}
        lease_=now+lease_ms;
    }
    // A real pedal: where the foot is, with no release of our own.
    void set_analog(float value,uint64_t now) noexcept {
        released_at_=0;from_=0.f;held_=value>0.f?value:0.f;lease_=now+lease_ms;
    }
    // Gone at once: disarm, unload or a fault.
    void drop() noexcept {held_=0.f;released_at_=0;from_=0.f;lease_=0;}
    [[nodiscard]] float value(uint64_t now) const noexcept {
        if(now>lease_.load())return 0.f;
        const float held=held_.load();
        if(held>0.f)return held;
        const uint64_t at=released_at_.load();
        return at&&now>=at?releasing_pedal(from_.load(),now-at):0.f;
    }
private:
    std::atomic<float> held_{},from_{};
    std::atomic<uint64_t> released_at_{},lease_{};
};
// The key named in clutch-key.txt as a Windows virtual key; Left Alt unless
// the file names another one. (Left Shift is crouch in the game, which sounds
// the horn in a car.)
inline int parse_clutch_key(std::string_view name) noexcept {
    while(!name.empty()&&(name.back()=='\r'||name.back()=='\n'||name.back()==' '))name.remove_suffix(1);
    while(!name.empty()&&name.front()==' ')name.remove_prefix(1);
    if(name=="lshift")return 0xA0;
    if(name=="rshift")return 0xA1;
    if(name=="lctrl")return 0xA2;
    if(name=="rctrl")return 0xA3;
    if(name=="ralt")return 0xA5;
    if(name.size()==1){
        const char c=name.front();
        if(c>='a'&&c<='z')return c-'a'+'A';
        if((c>='A'&&c<='Z')||(c>='0'&&c<='9'))return c;
    }
    return 0xA4;
}
// The key that turns manual on and off, from manual-key.txt: f1 to f4, or f12.
// F2 unless the file says otherwise. Larp acts on F5 to F11 itself, and its F11
// switches the analog trigger keys, which takes W, A and D away from the game,
// so a name in that range gives F2.
struct ToggleKey {int code;const char* name;};
inline ToggleKey parse_function_key(std::string_view name,int fallback) noexcept {
    static constexpr const char* names[12]{"F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12"};
    while(!name.empty()&&(name.back()=='\r'||name.back()=='\n'||name.back()==' '))name.remove_suffix(1);
    while(!name.empty()&&name.front()==' ')name.remove_prefix(1);
    int number=0;
    if(name.size()>=2&&name.size()<=3&&(name.front()=='f'||name.front()=='F')){
        for(const char c:name.substr(1)){if(c<'0'||c>'9'){number=0;break;}number=number*10+(c-'0');}
    }
    if(number<1||number>12)number=fallback;
    return {0x6F+number,names[number-1]};
}
inline ToggleKey parse_manual_key(std::string_view name) noexcept {
    const ToggleKey key=parse_function_key(name,2);
    return key.code>=0x74&&key.code<=0x7A?parse_function_key({},2):key;
}
// The key for the gearbox settings page, from setup-key.txt. F4 by default: F5
// to F11 are Larp's, and other mods use F8.
inline ToggleKey parse_setup_key(std::string_view name) noexcept {return parse_function_key(name,4);}
// The ramp reads engagement back once: exactly zero at low revs pauses it.
// Handing it its own last result keeps the ramp on the path it would take with
// no pedal. Used by one physics step at a time.
struct PedalMemory {
    uintptr_t owner{};float stock{},written{};
    float before(uintptr_t gearbox,float current) noexcept {
        const bool ours=owner==gearbox&&current==written;owner=0;
        return ours?stock:current;
    }
    float after(uintptr_t gearbox,float computed,float pedal) noexcept {
        return keep(gearbox,computed,pedal_engagement(computed,pedal));
    }
    // The same for any other reason to hold the engagement down.
    float keep(uintptr_t gearbox,float computed,float held) noexcept {
        if(held!=computed){owner=gearbox;stock=computed;written=held;}
        return held;
    }
};
}

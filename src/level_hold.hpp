#pragma once
// Turns a sound of the title's down and back up on top of whatever level the
// title itself gives it. The title keeps four frames of a sound's settings and
// goes round them. Some sounds it gives a level every frame, others only when
// they start, so a value there is either the title's or one of our last few.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace motorsport {
// A step above the floor the title itself uses, so that the two are told apart.
inline constexpr float silent_db=-99.9375f;

inline float from_half(uint16_t h) noexcept {
    const int e=(h>>10)&31,m=h&1023;
    const float v=e==31?65504.f:e?std::ldexp(float(1024+m),e-25):std::ldexp(float(m),-24);
    return h&0x8000?-v:v;
}
class LevelHold {
public:
    // The level to give the sound now. `found` is the one in place, `gain` what
    // is left of it, 0 to 1. Follow with wrote().
    float next(uint64_t sound,uint16_t found,float gain) noexcept {
        // Our own silence is never the title's, also when it is all there is: the
        // sounds it gives a level only at their start are started at 0 dB.
        const float level=from_half(found);
        const auto last=last_.begin()+std::min(count_,last_.size());
        if(sound!=sound_){sound_=sound;count_=0;own_=level==silent_db?0.f:level;}
        else if(level!=silent_db&&std::find(last_.begin(),last,found)==last)own_=level;
        return gain<=0.f?silent_db:std::max(silent_db,own_+20.f*std::log10(std::min(gain,1.f)));
    }
    void wrote(uint16_t value) noexcept {last_[count_++%last_.size()]=value;}
    void forget() noexcept {sound_=0;count_=0;}
    [[nodiscard]] uint64_t sound() const noexcept {return sound_;}
    [[nodiscard]] float own() const noexcept {return own_;}
private:
    uint64_t sound_{};
    std::array<uint16_t,6> last_{};
    size_t count_{};
    float own_{};
};

// The entry of an engine sound object: its own, else a free one, else that of
// an object long gone. Age alone frees none: in a pause all of them stand still,
// and the levels to give back are known only here.
template<class Table> auto entry_for(Table& table,uintptr_t engine,uint64_t now,bool& fresh) noexcept -> decltype(&table[0]) {
    fresh=false;
    for(auto& e:table)if(e.engine.load(std::memory_order_acquire)==engine)return &e;
    for(const bool free:{true,false})for(auto& e:table){
        uintptr_t old=e.engine.load(std::memory_order_acquire);
        if(free?old!=0:e.seen.load()+5000>=now)continue;
        e.seen=now;
        if(e.engine.compare_exchange_strong(old,engine)){fresh=true;return &e;}
    }
    return nullptr;
}
}

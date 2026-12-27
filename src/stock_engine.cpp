#include "stock_engine.hpp"
#include "call_watch.hpp"
#include "level_hold.hpp"

namespace motorsport {
namespace {
constexpr uintptr_t update_site=0x8357f0,update_target=0x8362a0;
constexpr uint64_t lease_ms=1000,fade_ms=120;
// Handles in the engine sound object.
constexpr std::array<uintptr_t,5> handles{0x1d8,0x1e0,0x500,0x510,0x530};
// Of the title: a handle's sound, or none; and setting a sound's level in dB.
constexpr uintptr_t find_sound=0x4da31b0,set_level=0x53f6280;
constexpr std::array<uint8_t,9> find_bytes{0x44,0x0f,0xb6,0x41,0x06,0x44,0x89,0xc2,0x83};
constexpr std::array<uint8_t,8> set_bytes{0xc4,0xe3,0x79,0x1d,0xc8,0x03,0x8b,0x05};
// Where the settings of all sounds lie, the size of one, and the frame in use.
constexpr uintptr_t tables=0xab73aa0,table_size=0xab73a8c,frame_at=0x764e82c;
constexpr uintptr_t frame_size=0xa0,level_at=0x3ac;

using Update=void(*)(uintptr_t engine);
using Find=uintptr_t(*)(uintptr_t handle);
using SetLevel=void(*)(uintptr_t settings,float db); // the first argument is whole, the second a float: rcx and xmm1

// One engine sound object with levels of ours in it. The title updates an
// object on one thread at a time, and only the update touches its entry.
struct Held {
    std::atomic<uintptr_t> engine{};
    std::atomic<uint64_t> seen{};
    float gain=1.f;
    int settled{};
    std::array<LevelHold,handles.size()> sounds{};
};
std::array<Held,4> held;
std::atomic<uintptr_t> stock_update{},title{};
std::atomic<uint32_t> hold_entity{};
std::atomic<uint64_t> hold_until{},updates{},quieted{},faults{};
std::atomic<float> gain_now{1.f};
std::array<std::atomic<float>,handles.size()> own_now{};
std::atomic<int> sounds_now{};
CallWatch watch;

uintptr_t settings_of(uintptr_t image,uintptr_t handle) noexcept {
    const uintptr_t sound=reinterpret_cast<Find>(image+find_sound)(handle);
    if(!sound)return 0;
    const uint16_t index=*reinterpret_cast<const uint16_t*>(sound+0xd4);
    const uintptr_t all=*reinterpret_cast<const uintptr_t*>(image+tables);
    if(index==0xffff||!all)return 0;
    const uintptr_t pool=*reinterpret_cast<const uintptr_t*>(all+0x8ac0+uintptr_t(*reinterpret_cast<const uint8_t*>(sound+0x7e))*0x8ad0);
    return pool?pool+uintptr_t(index)**reinterpret_cast<const uint32_t*>(image+table_size):0;
}
uint16_t* level_in(uintptr_t image,uintptr_t settings) noexcept {
    const uint32_t frame=*reinterpret_cast<const uint32_t*>(image+frame_at)&3;
    return reinterpret_cast<uint16_t*>(settings+frame*frame_size+level_at);
}
// `mine`: this is the car to keep quiet.
void turn(Held& h,uintptr_t engine,bool mine) noexcept {
    const uintptr_t image=title.load(std::memory_order_acquire);
    const uint64_t now=GetTickCount64(),before=h.seen.exchange(now);
    const float step=float(std::min<uint64_t>(now-before,100))/float(fade_ms);
    h.gain=std::clamp(h.gain+(mine?-step:step),0.f,1.f);
    int count=0;
    for(size_t i=0;i<handles.size();++i){
        const uintptr_t handle=engine+handles[i],settings=settings_of(image,handle);
        if(!settings)continue;
        const uint64_t id=*reinterpret_cast<const uint64_t*>(handle)&0x00ffffffffffffffull;
        const float db=h.sounds[i].next(id,*level_in(image,settings),h.gain);
        reinterpret_cast<SetLevel>(image+set_level)(settings,db);
        h.sounds[i].wrote(*level_in(image,settings));
        ++count;
        if(mine)own_now[i].store(h.sounds[i].own(),std::memory_order_relaxed);
    }
    if(mine){gain_now.store(h.gain,std::memory_order_relaxed);sounds_now.store(count,std::memory_order_relaxed);quieted.fetch_add(1,std::memory_order_relaxed);}
    // Its own levels have been through all four frames: nothing of ours is left.
    h.settled=h.gain>=1.f&&!mine?h.settled+1:0;
}
void after_update(uintptr_t engine) noexcept {
    __try {
        const uint32_t wanted=GetTickCount64()<=hold_until.load(std::memory_order_acquire)?hold_entity.load(std::memory_order_acquire):0;
        Held* mine=nullptr;
        for(auto& h:held)if(h.engine.load(std::memory_order_acquire)==engine){mine=&h;break;}
        if(!mine&&!wanted)return;
        // The car: owner, its audio object, the entity and that one's id.
        const auto car=*reinterpret_cast<const uintptr_t*>(*reinterpret_cast<const uintptr_t*>(engine+0x10)+0x40);
        const uint32_t entity=*reinterpret_cast<const uint32_t*>(*reinterpret_cast<const uintptr_t*>(car+0xb0)+0x9c);
        const bool quiet=wanted&&entity==wanted;
        if(!mine){
            bool fresh=false;
            if(!quiet||!(mine=entry_for(held,engine,GetTickCount64(),fresh)))return;
            if(fresh){mine->gain=1.f;mine->settled=0;for(auto& s:mine->sounds)s.forget();}
        }
        turn(*mine,engine,quiet);
        if(mine->settled>8){
            for(auto& s:mine->sounds)s.forget();
            mine->engine.store(0,std::memory_order_release);
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){faults.fetch_add(1,std::memory_order_relaxed);}
}
void update_call(uintptr_t engine) {
    reinterpret_cast<Update>(stock_update.load(std::memory_order_acquire))(engine);
    updates.fetch_add(1,std::memory_order_relaxed);
    after_update(engine);
}
// Levels the title will not give again by itself, put back in all four frames.
// Only for when it has stopped updating: paused, or on this very thread.
void restore(Held& h) noexcept {
    __try {
        const uintptr_t engine=h.engine.load(),image=title.load();
        for(size_t i=0;engine&&i<handles.size();++i){
            const uintptr_t handle=engine+handles[i];
            const uint64_t id=*reinterpret_cast<const uint64_t*>(handle)&0x00ffffffffffffffull;
            const uintptr_t settings=id&&id==h.sounds[i].sound()?settings_of(image,handle):0;
            if(!settings)continue;
            reinterpret_cast<SetLevel>(image+set_level)(settings,h.sounds[i].own());
            const uint16_t level=*level_in(image,settings);
            for(int f=0;f<4;++f)*reinterpret_cast<uint16_t*>(settings+f*frame_size+level_at)=level;
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){faults.fetch_add(1,std::memory_order_relaxed);}
    for(auto& s:h.sounds)s.forget();
    h.engine.store(0,std::memory_order_release);
}
// Whether the title is still giving one of them its level back.
bool any_fading() noexcept {
    for(const auto& h:held)if(h.engine.load(std::memory_order_acquire)&&h.seen.load()+200>GetTickCount64())return true;
    return false;
}
}

bool stock_engine_held(uint32_t entity) noexcept {
    return entity&&entity==hold_entity.load(std::memory_order_acquire)&&GetTickCount64()<=hold_until.load(std::memory_order_acquire);
}
StockEngineStats stock_engine_stats() noexcept {
    StockEngineStats s{updates.load(),quieted.load(),faults.load(),gain_now.load(),{},sounds_now.load()};
    for(size_t i=0;i<handles.size();++i)s.own_db[i]=own_now[i].load();
    return s;
}
bool StockEngine::hold(uintptr_t image,uint32_t entity) noexcept {
    if(!watch.on()){
        if(watch.fault())return false;
        if(!bytes_match(image+find_sound,find_bytes.data(),find_bytes.size())||!bytes_match(image+set_level,set_bytes.data(),set_bytes.size()))return false;
        title.store(image,std::memory_order_release);
        constexpr uint8_t before[]{0x4c,0x63,0x76,0x78,0x4d,0x85,0xf6,0x0f,0x84,0x43,0x02,0x00,0x00,0x49,0xc1,0xe6,
                                   0x03,0x45,0x31,0xff,0x31,0xff,0x4a,0x8b,0x5c,0x3e,0x68,0x48,0x89,0xd9};
        if(!watch.install(image,update_site,update_target,before,reinterpret_cast<uintptr_t>(&update_call),stock_update))return false;
    }
    hold_entity.store(entity,std::memory_order_release);
    hold_until.store(GetTickCount64()+lease_ms,std::memory_order_release);
    return true;
}
void StockEngine::give_back() noexcept {
    hold_until.store(0,std::memory_order_release);hold_entity.store(0,std::memory_order_release);
    gain_now=1.f;sounds_now=0;
}
void StockEngine::release() noexcept {
    if(!watch.on())return;
    give_back();
    for(int i=0;i<30&&any_fading();++i)Sleep(20);
    watch.release();
    // One update may still be under way.
    Sleep(5);
    for(auto& h:held)if(h.engine.load())restore(h);
}
const char* StockEngine::reason() const noexcept {return watch.reason();}
bool StockEngine::fault() const noexcept {return watch.fault();}
}

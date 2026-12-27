#pragma once
// Toe and the most the front wheels steer, on the player's car
// (docs/SUSPENSION_RESEARCH.md, "Toe and steering").
//
// The title steers by the input times the handling data's lock (+0x8,
// radians). Each steered wheel multiplies that by its own figure (+0x1300,
// normally 1), and 0x145138250 then scales it by (0.75 x m + 0.25) / m and
// adds +0x1304. So a wheel turns up to lock x (0.75 x m + 0.25), and nothing
// in the title's physics writes +0x1304. A toe goes in +0x1304 and a changed
// steering angle in +0x1300; the lock in the handling data, shared by a
// model's cars, is only read. A wheel's place is at +0x1200, x to the right.
// The values the wheels held are put back when the setting comes off, only
// while the car's wheel list still names the wheel.
//
// Memory is a type with `bool read(uintptr_t, void*, size_t)` and `bool
// write(uintptr_t, const void*, size_t)`, so the tests can stand in for the
// title.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace motorsport {
inline constexpr uintptr_t wheel_list_count=0x94,wheel_list_wheels=0x98;
inline constexpr uintptr_t wheel_side=0x1200,wheel_ahead=0x11b4,wheel_flags=0x1198,
    wheel_ratio=0x1300,wheel_toe=0x1304,wheel_angle=0x12bc,wheel_id_at=0x11a0,wheel_handling_at=0x1170,
    handling_lock=0x8,
    // The wheel's frame: its forward row (x, y, z), x to the car's right.
    wheel_forward=0x11e0;
inline constexpr uint64_t flag_steered=8;
inline constexpr int max_aligned=16;
// A steered wheel turns up to lock x (lock_share x m + 1 - lock_share).
inline constexpr float lock_share=0.75f;
inline constexpr float alignment_degree=3.14159265f/180.f;
inline bool usable_lock(float lock) noexcept {return std::isfinite(lock)&&lock>=0.05f&&lock<=2.f;}
// The most a wheel of figure `m` turns, radians.
inline float full_angle(float lock,float m) noexcept {return lock*(lock_share*m+1.f-lock_share);}
// The wheel's figure that turns it `degrees` further at full input than `own`
// does, never under 5 nor over 80 degrees; its sign kept.
inline float wanted_ratio(float own,float lock,int degrees) noexcept {
    if(!std::isfinite(own)||own==0.f||!degrees||!usable_lock(lock))return own;
    const float wanted=std::clamp(full_angle(lock,std::fabs(own))+float(degrees)*alignment_degree,
                                  5.f*alignment_degree,80.f*alignment_degree);
    return std::copysign((wanted/lock-(1.f-lock_share))/lock_share,own);
}
// The angle added to a wheel for a toe in hundredths of a degree, positive
// toe-in. The title's steering angle is positive to the left (checked in game),
// so turning inward is positive for a right wheel and negative for a left one.
inline float wanted_toe(float own,float side,int hundredths) noexcept {
    if(!std::isfinite(own)||!std::isfinite(side)||std::fabs(side)<0.05f||!hundredths)return own;
    const float toe=float(hundredths)*0.01f*alignment_degree;
    return own+(side>0.f?toe:-toe);
}
struct AlignmentSetup {
    int toe_front{},toe_rear{},lock{};
    bool operator==(const AlignmentSetup&) const noexcept=default;
};
inline bool changes_alignment(const AlignmentSetup& s) noexcept {return !(s==AlignmentSetup{});}

// One wheel as it was found, for the status file.
struct AlignedWheel {
    uintptr_t wheel{};
    // The wheel's steering figure and toe, as found and as they stand; the
    // handling data's lock.
    float side{},ahead{},own_ratio{},ratio{},own_toe{},toe{},angle{},lock{},heading{};
    bool steered{};
    uint64_t flags{};
    int16_t id{};
};
class AlignmentKeeper {
public:
    // The wheels of the car whose wheel list is at `component`, set as `setup`
    // says. False when the list cannot be read.
    template<class Memory> bool apply(Memory&& memory,uintptr_t component,const AlignmentSetup& setup,bool change) {
        if(component_&&component_!=component)restore(memory);
        std::array<uintptr_t,max_aligned> wheels{};int count=0;
        if(!list(memory,component,wheels,count))return false;
        std::array<AlignedWheel,max_aligned> found{};
        for(int i=0;i<count;++i){
            AlignedWheel& w=found[size_t(i)];w.wheel=wheels[size_t(i)];uint64_t flags{};
            if(!get(memory,w.wheel+wheel_side,w.side)||!get(memory,w.wheel+wheel_ahead,w.ahead)||
               !get(memory,w.wheel+wheel_flags,flags)||!get(memory,w.wheel+wheel_ratio,w.ratio)||
               !get(memory,w.wheel+wheel_toe,w.toe)||!get(memory,w.wheel+wheel_angle,w.angle))return false;
            w.steered=(flags&flag_steered)!=0;w.flags=flags;
            uintptr_t handling{};
            (void)get(memory,w.wheel+wheel_id_at,w.id);
            (void)get(memory,w.wheel+wheel_forward,w.heading);
            if(get(memory,w.wheel+wheel_handling_at,handling)&&handling)(void)get(memory,handling+handling_lock,w.lock);
            w.own_ratio=w.ratio;w.own_toe=w.toe;
            // What was there before anything of ours.
            if(const auto* kept=held(w.wheel)){
                if(same(w.ratio,kept->ratio))w.own_ratio=kept->own_ratio;
                if(same(w.toe,kept->toe))w.own_toe=kept->own_toe;
            }
        }
        count_=count;seen_=found;
        if(!change){restore(memory);return true;}
        std::array<AlignedWheel,max_aligned> next{};int used=0;
        for(int i=0;i<count;++i){
            AlignedWheel w=found[size_t(i)];
            const bool front=w.ahead>=0.f;
            // Steering only for a front wheel that steers.
            const float steer=front&&w.steered?wanted_ratio(w.own_ratio,w.lock,setup.lock):w.own_ratio;
            const float toe=wanted_toe(w.own_toe,w.side,front?setup.toe_front:setup.toe_rear);
            if(!same(w.ratio,steer)){if(!put(memory,w.wheel+wheel_ratio,steer))continue;++writes_;}
            if(!same(w.toe,toe)){if(!put(memory,w.wheel+wheel_toe,toe))continue;++writes_;}
            w.ratio=steer;w.toe=toe;seen_[size_t(i)]=w;
            if(!same(steer,w.own_ratio)||!same(toe,w.own_toe))next[size_t(used++)]=w;
        }
        held_=next;held_count_=used;component_=used?component:0;
        return true;
    }
    // The values the wheels had, where they still hold ours and the car still
    // names them.
    template<class Memory> void restore(Memory&& memory) {
        std::array<uintptr_t,max_aligned> wheels{};int count=0;
        if(component_&&list(memory,component_,wheels,count))
            for(int h=0;h<held_count_;++h){
                const AlignedWheel& kept=held_[size_t(h)];
                if(std::find(wheels.begin(),wheels.begin()+count,kept.wheel)==wheels.begin()+count)continue;
                float now{};
                if(get(memory,kept.wheel+wheel_ratio,now)&&same(now,kept.ratio))(void)put(memory,kept.wheel+wheel_ratio,kept.own_ratio);
                if(get(memory,kept.wheel+wheel_toe,now)&&same(now,kept.toe))(void)put(memory,kept.wheel+wheel_toe,kept.own_toe);
            }
        held_count_=0;component_=0;
    }
    [[nodiscard]] bool holding() const noexcept {return held_count_>0;}
    [[nodiscard]] uint64_t writes() const noexcept {return writes_;}
    [[nodiscard]] int count() const noexcept {return count_;}
    [[nodiscard]] const AlignedWheel& wheel(int i) const noexcept {return seen_[size_t(i)];}
    // How far a full input turns the car's own front wheels, degrees; 0 while
    // unknown.
    [[nodiscard]] float own_front_degrees() const noexcept {
        for(int i=0;i<count_;++i){
            const auto& w=seen_[size_t(i)];
            if(w.steered&&w.ahead>=0.f&&usable_lock(w.lock)&&std::isfinite(w.own_ratio)&&w.own_ratio!=0.f)
                return full_angle(w.lock,std::fabs(w.own_ratio))/alignment_degree;
        }
        return 0.f;
    }
private:
    static bool same(float a,float b) noexcept {return a==b;}
    template<class Memory,class T> static bool get(Memory&& memory,uintptr_t at,T& out) {return memory.read(at,&out,sizeof(out));}
    template<class Memory> static bool put(Memory&& memory,uintptr_t at,float value) {return memory.write(at,static_cast<const void*>(&value),sizeof(value));}
    template<class Memory> static bool list(Memory&& memory,uintptr_t component,std::array<uintptr_t,max_aligned>& wheels,int& count) {
        uint32_t n{};uintptr_t array{};
        if(!component||!get(memory,component+wheel_list_count,n)||n<1||n>uint32_t(max_aligned)||
           !get(memory,component+wheel_list_wheels,array)||!array)return false;
        for(uint32_t i=0;i<n;++i)
            if(!get(memory,array+uintptr_t(i)*8,wheels[i])||!wheels[i])return false;
        count=int(n);return true;
    }
    [[nodiscard]] const AlignedWheel* held(uintptr_t wheel) const noexcept {
        for(int i=0;i<held_count_;++i)if(held_[size_t(i)].wheel==wheel)return &held_[size_t(i)];
        return nullptr;
    }
    std::array<AlignedWheel,max_aligned> held_{},seen_{};
    int held_count_{},count_{};
    uintptr_t component_{};
    uint64_t writes_{};
};
}

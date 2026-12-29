#pragma once
// The reference's torque-distributing centre differential on the title's four wheel drive
// cars (docs/DRIVETRAIN_REMAINDER.md). The reference game gives the part a front share of 10
// to 50 percent, 35 until changed (the middle of its cars' own figures).
//
// The title keeps each wheel's share of the drive in the wheel's drive object,
// at +4, and works out from it what the wheel gets each step. A share counts
// against the sum of all of them and can be more than one: a 40 / 60 car holds
// 0.8 a front wheel and 1.2 a rear one, none above the count of wheels. So those
// are written, for the player's car: the front wheels' to add up to the figure,
// the rear's to the rest, each end keeping the proportion between its wheels.
// The sum of all of them is kept. Nothing is hooked.
//
// Memory is a type with `bool read(uintptr_t, void*, size_t)` and `bool
// write(uintptr_t, const void*, size_t)`, so the tests can stand in for the
// title.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>

namespace motorsport {
inline constexpr int centre_min=10,centre_max=50,centre_default=35;
struct CentreSetup {
    int front{centre_default};
    bool operator==(const CentreSetup&) const noexcept=default;
};
inline bool valid_centre(int front) noexcept {return front>=centre_min&&front<=centre_max;}
inline bool valid_centre(const CentreSetup& s) noexcept {return valid_centre(s.front);}
// The front shares the mod drives with, percent, one per car model with the part.
using CentreBook=std::map<uint64_t,int>;

inline constexpr uintptr_t drive_share=0x04;
inline constexpr int max_centre_wheels=16;
struct CentreWheel {uintptr_t drive{};bool front{};};
struct CentreWheels {
    int count{};
    std::array<CentreWheel,max_centre_wheels> wheel{};
};

enum class CentreState {
    off,            // nothing to change on this car
    applied,
    unreadable,     // the wheels' shares cannot be read
    not_four_wheel, // one end is not driven
    write_failed
};
inline const char* centre_state_name(CentreState s) noexcept {
    constexpr std::array<const char*,5> names{"off","applied","unreadable","not-four-wheel","write-failed"};
    return names[size_t(s)];
}
// What one end gets of a car's own shares, both ends together as one.
struct CentreShares {float front{},rear{};};

// Keeps one car's shares. Call apply for that car each tick and restore to give
// it its own back.
class CentreKeeper {
public:
    template<class Memory> CentreState apply(Memory&& memory,const CentreWheels& wheels,int front) {
        if(held_&&!same_wheels(wheels))restore(memory);
        if(!valid_centre(front)){restore(memory);return CentreState::off;}
        if(wheels.count<2||wheels.count>max_centre_wheels)return CentreState::unreadable;
        Held next{};next.wheels=wheels;
        float total=0.f,front_sum=0.f,rear_sum=0.f;
        for(int i=0;i<wheels.count;++i){
            float now{};
            if(!wheels.wheel[size_t(i)].drive||!memory.read(wheels.wheel[size_t(i)].drive+drive_share,&now,sizeof(now))||
               !(now>=0.f&&now<=float(wheels.count)))return CentreState::unreadable;
            // What this wrote is not the car's own. Anything else is: the title
            // has put its figure there.
            const bool ours=held_&&same(now,held_->written[size_t(i)]);
            const float own=ours?held_->own[size_t(i)]:now;
            next.own[size_t(i)]=own;next.written[size_t(i)]=now;
            total+=own;(wheels.wheel[size_t(i)].front?front_sum:rear_sum)+=own;
        }
        if(!(front_sum>0.f&&rear_sum>0.f)){restore(memory);return CentreState::not_four_wheel;}
        own_={front_sum/total,rear_sum/total};
        const float to_front=float(front)*0.01f;
        for(int i=0;i<wheels.count;++i){
            const bool at_front=wheels.wheel[size_t(i)].front;
            const float want=total*(at_front?to_front:1.f-to_front)*next.own[size_t(i)]/(at_front?front_sum:rear_sum);
            if(!same(next.written[size_t(i)],want)){
                // What has been written so far must be known if a later one fails.
                if(!memory.write(wheels.wheel[size_t(i)].drive+drive_share,static_cast<const void*>(&want),sizeof(want))){
                    held_=next;restore(memory);return CentreState::write_failed;
                }
                next.written[size_t(i)]=want;++writes_;
            }
        }
        held_=next;
        return CentreState::applied;
    }
    // The car's own shares back, where ours are still there. True when nothing
    // of ours is left.
    template<class Memory> bool restore(Memory&& memory) {
        if(!held_)return true;
        bool clean=true;
        for(int i=0;i<held_->wheels.count;++i){
            const auto drive=held_->wheels.wheel[size_t(i)].drive;
            float now{};
            // A car that is gone, or that holds another figure, is left alone.
            if(!memory.read(drive+drive_share,&now,sizeof(now))||!same(now,held_->written[size_t(i)])||
               same(now,held_->own[size_t(i)]))continue;
            clean=memory.write(drive+drive_share,static_cast<const void*>(&held_->own[size_t(i)]),sizeof(float))&&clean;
        }
        if(clean)held_.reset();
        return clean;
    }
    [[nodiscard]] bool holding() const noexcept {return held_.has_value();}
    [[nodiscard]] uint64_t writes() const noexcept {return writes_;}
    // The car's own split, as last read.
    [[nodiscard]] CentreShares own() const noexcept {return own_;}
private:
    struct Held {
        CentreWheels wheels{};
        std::array<float,max_centre_wheels> own{},written{};
    };
    static bool same(float a,float b) noexcept {return std::fabs(a-b)<=1e-6f;}
    bool same_wheels(const CentreWheels& w) const noexcept {
        if(w.count!=held_->wheels.count)return false;
        for(int i=0;i<w.count;++i)
            if(w.wheel[size_t(i)].drive!=held_->wheels.wheel[size_t(i)].drive)return false;
        return true;
    }
    std::optional<Held> held_;
    CentreShares own_{};
    uint64_t writes_{};
};

// Stage 9: Active/adaptive AWD centre differential split.
// Shifts torque toward the front axle when rear wheels slip under throttle,
// and slightly rearward if front wheels wash out. 0 strength = pass-through.
inline int active_awd_front(int base_front_pct,float front_slip,float rear_slip,
                            float throttle,float speed_mps,int strength_pct) noexcept {
    const int base=std::clamp(base_front_pct,centre_min,centre_max);
    if(strength_pct<=0||!std::isfinite(front_slip+rear_slip+throttle+speed_mps))return base;
    if(throttle<0.15f||speed_mps<1.5f)return base;
    const float scale=std::clamp(float(strength_pct)*0.01f,0.f,1.f);
    const float diff=rear_slip-front_slip;
    float shift=0.f;
    if(diff>0.05f)shift=std::min((diff-0.05f)*60.f,25.f)*scale;
    else if(diff<-0.05f)shift=-std::min((-diff-0.05f)*40.f,15.f)*scale;
    return std::clamp(int(std::lround(float(base)+shift)),centre_min,centre_max);
}
}

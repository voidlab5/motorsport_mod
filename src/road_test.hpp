#pragma once
#include <vise.hpp>
#include <vise_natives.hpp>
#include <cstdint>
#include <excpt.h>
#include <sstream>
#include <string>
#include <string_view>

// Self-driven road test: command words, session budget and the hand-over of
// the player's car to the game's own driving task.
namespace motorsport {
inline constexpr unsigned command_none=0,command_up=2,command_down=4,command_enable=8,command_disable=16,
    command_drive_fast=32,command_drive_slow=64,command_coast=128,command_clutch_in=256,command_clutch_half=512,command_clutch_out=1024;
// A parked test arms itself by command. A road test is armed only by the
// driver's manual key, and only it may ask the game to drive.
inline unsigned parse_test_command(std::string_view a,bool road) noexcept {
    if(a=="up")return command_up;
    if(a=="down")return command_down;
    if(a=="disable")return command_disable;
    if(!road)return a=="enable"?command_enable:command_none;
    if(a=="drive-fast")return command_drive_fast;
    if(a=="drive-slow")return command_drive_slow;
    if(a=="coast")return command_coast;
    if(a=="clutch-in")return command_clutch_in;
    if(a=="clutch-half")return command_clutch_half;
    if(a=="clutch-out")return command_clutch_out;
    return command_none;
}
// One bounded session per marker placement: every stop is final until the
// marker is removed.
class RoadSession {
public:
    static constexpr uint64_t duration_ms=420000;
    bool allowed(bool marker,uint64_t now) noexcept {
        if(!marker){deadline_=0;ended_=false;return false;}
        if(deadline_&&now>=deadline_)ended_=true;
        return !ended_;
    }
    void start(uint64_t now) noexcept {deadline_=now+duration_ms;}
    void end() noexcept {if(deadline_)ended_=true;}
    [[nodiscard]] bool ended() const noexcept {return ended_;}
private:
    uint64_t deadline_{};
    bool ended_{};
};
// Empties the road for a test. Street traffic comes from the road population,
// which the density multipliers do not touch, so it is switched off along with
// the density cap. Both stay until set again and are put back when the test
// ends. Script ticks do not cover every frame, so the per-frame multipliers
// only help.
class TrafficOff {
public:
    static bool available(vise::Host host) noexcept {
        namespace N=vise::natives::VEHICLE;
        namespace P=vise::natives::POPULATION;
        if(!host.has_capability("script_tick")||!host.has_natives())return false;
        for(const auto& m:{Named{"VEHICLE::_SET_VEHICLE_DENSITY_MULTIPLIER_CAP",N::_SET_VEHICLE_DENSITY_MULTIPLIER_CAP},
                           Named{"VEHICLE::_CLEAR_AMBIENT_VEHICLE_POPULATION",N::_CLEAR_AMBIENT_VEHICLE_POPULATION},
                           Named{"POPULATION::DISABLE_AMBIENT_ROAD_POPULATION",P::DISABLE_AMBIENT_ROAD_POPULATION},
                           Named{"POPULATION::ENABLE_AMBIENT_ROAD_POPULATION",P::ENABLE_AMBIENT_ROAD_POPULATION},
                           Named{"POPULATION::_CLEAR_AMBIENT_ROAD_POPULATION",P::_CLEAR_AMBIENT_ROAD_POPULATION},
                           Named{"VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME",per_frame[0]},
                           Named{"VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME",per_frame[1]},
                           Named{"VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME",per_frame[2]}}){
            uint64_t hash{};if(host.resolve_native_name(m.name,&hash)!=VISE_OK||hash!=m.hash)return false;
        }
        return true;
    }
    // Every script tick while a test runs. Cars already there are removed once.
    bool hold(vise::Host host) noexcept {
        if(!capped_){
            if(!cap(host,0.f))return false;
            capped_=true;
            vise::NativeCall off;
            if(off.push_bool(true)&&off.push_bool(true))(void)host.invoke_native(vise::natives::POPULATION::DISABLE_AMBIENT_ROAD_POPULATION,off);
            for(const auto hash:{vise::natives::VEHICLE::_CLEAR_AMBIENT_VEHICLE_POPULATION,vise::natives::POPULATION::_CLEAR_AMBIENT_ROAD_POPULATION}){
                vise::NativeCall c;(void)host.invoke_native(hash,c);
            }
        }
        bool ok=true;
        for(const auto hash:per_frame){vise::NativeCall c;ok=c.push_f32(0.f)&&host.invoke_native(hash,c)==VISE_OK&&ok;}
        return ok;
    }
    // Puts road population and the stock cap back. Retried until both accepted.
    void release(vise::Host host) noexcept {
        if(!capped_)return;
        vise::NativeCall on;
        const bool road=host.invoke_native(vise::natives::POPULATION::ENABLE_AMBIENT_ROAD_POPULATION,on)==VISE_OK;
        if(cap(host,stock_cap)&&road)capped_=false;
    }
    [[nodiscard]] bool capped() const noexcept {return capped_;}
private:
    struct Named {const char* name;uint64_t hash;};
    static constexpr float stock_cap=1.f;
    static constexpr uint64_t per_frame[3]{vise::natives::VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME,
        vise::natives::VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME,
        vise::natives::VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME};
    static bool cap(vise::Host host,float value) noexcept {
        vise::NativeCall c;
        return c.push_f32(value)&&host.invoke_native(vise::natives::VEHICLE::_SET_VEHICLE_DENSITY_MULTIPLIER_CAP,c)==VISE_OK;
    }
    bool capped_{};
};
inline int managed_count(uint64_t array) noexcept {
    if(array<0x10000)return -1;
    __try {const uint64_t n=*reinterpret_cast<const uint64_t*>(array+16);return n<=512?int(n):-1;}
    __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
// The list the game fills has a fixed length with empty slots, so only entries
// that name an existing entity count. listed is -1 when it cannot be read.
struct Nearby {int listed{-1},existing{},moving{};};
inline bool read_entry(uint64_t at,uint64_t (&out)[2]) noexcept {
    __try {out[0]=*reinterpret_cast<const uint64_t*>(at);out[1]=*reinterpret_cast<const uint64_t*>(at+8);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline Nearby nearby_vehicles(vise::Host host) noexcept {
    Nearby found{};
    auto matches=[host](const char* name,uint64_t expected){
        uint64_t hash{};return host.resolve_native_name(name,&hash)==VISE_OK&&hash==expected;
    };
    if(!host.has_natives()||!matches("PED::GET_PED_NEARBY_VEHICLES",vise::natives::PED::GET_PED_NEARBY_VEHICLES)||
       !matches("ENTITY::DOES_ENTITY_EXIST",vise::natives::ENTITY::DOES_ENTITY_EXIST)||
       !matches("ENTITY::GET_ENTITY_SPEED",vise::natives::ENTITY::GET_ENTITY_SPEED))return found;
    vise::NativeCall who;
    if(host.invoke_native(vise::natives::PLAYER::PLAYER_PED_ID,who)!=VISE_OK||who.ctx.return_count<2||!who.return_handle().valid())return found;
    alignas(16) uint64_t list[8]{};
    vise::NativeCall c;
    if(!c.push_handle(who.return_handle())||!c.push_u64(reinterpret_cast<uint64_t>(list))||
       host.invoke_native(vise::natives::PED::GET_PED_NEARBY_VEHICLES,c)!=VISE_OK)return found;
    found.listed=managed_count(list[0]);
    for(int i=0;i<found.listed&&i<64;++i){
        uint64_t pair[2]{};
        if(!read_entry(list[0]+0x28+uint64_t(i)*16,pair))break;
        const vise::NativeHandle entry{pair[0],pair[1]};
        vise::NativeCall exists;
        if(!entry.valid()||!exists.push_handle(entry)||
           host.invoke_native(vise::natives::ENTITY::DOES_ENTITY_EXIST,exists)!=VISE_OK||!exists.return_bool())continue;
        ++found.existing;
        vise::NativeCall speed;
        if(speed.push_handle(entry)&&host.invoke_native(vise::natives::ENTITY::GET_ENTITY_SPEED,speed)==VISE_OK&&
           speed.return_f32()>1.f)++found.moving;
    }
    return found;
}
// A check that needs no driver: count the vehicles around the player, empty the
// road while counting, then put traffic back. Runs once.
class TrafficCheck {
public:
    static constexpr uint64_t before_ms=3000,off_ms=15000,sample_ms=1000;
    // Returns the report when there is a new sample, otherwise empty.
    std::string tick(vise::Host host,TrafficOff& traffic,uint64_t now) {
        if(done_)return {};
        if(!start_){start_=now;available_=TrafficOff::available(host);}
        const uint64_t age=now-start_;
        const bool off=available_&&age>=before_ms&&age<before_ms+off_ms;
        if(off)(void)traffic.hold(host);
        const bool end=!available_||age>=before_ms+off_ms;
        if(end){traffic.release(host);done_=!traffic.capped();}
        else if(now<next_)return {};
        next_=now+sample_ms;
        if(!end){
            const auto n=nearby_vehicles(host);
            if(n.listed>listed_)listed_=n.listed;
            if(n.listed>=0){
                if(off){
                    last_=n.existing;last_moving_=n.moving;
                    series_+=(series_.empty()?"":",")+std::to_string(n.existing)+"/"+std::to_string(n.moving);
                }else{
                    if(n.existing>before_)before_=n.existing;
                    if(n.moving>before_moving_)before_moving_=n.moving;
                }
            }
        }
        std::ostringstream out;
        out<<"available="<<available_<<"\nphase="<<(done_?"done":off?"off":"before")<<"\nlisted="<<listed_
           <<"\nbefore="<<before_<<"\nbefore_moving="<<before_moving_<<"\noff_last="<<last_<<"\noff_moving_last="<<last_moving_
           <<"\nseries="<<series_<<"\ncapped="<<traffic.capped()<<'\n';
        return out.str();
    }
    void reset() noexcept {*this={};}
private:
    uint64_t start_{},next_{};
    int listed_{-1},before_{-1},before_moving_{-1},last_{-1},last_moving_{-1};
    std::string series_;
    bool available_{},done_{};
};
// Script context only: these call game natives.
class AiDriver {
public:
    // Stop for cars, peds and lights and change lanes: the native's own default.
    static constexpr int32_t wander_flags=0x00104083;
    static bool available(vise::Host host) noexcept {
        namespace N=vise::natives;
        auto matches=[host](const char* name,uint64_t expected){
            uint64_t hash{};return host.resolve_native_name(name,&hash)==VISE_OK&&hash==expected;
        };
        return host.has_capability("script_tick")&&host.has_natives()&&
            matches("PLAYER::PLAYER_PED_ID",N::PLAYER::PLAYER_PED_ID)&&
            matches("PED::GET_VEHICLE_PED_IS_USING",N::PED::GET_VEHICLE_PED_IS_USING)&&
            matches("TASK::TASK_VEHICLE_DRIVE_WANDER",N::TASK::TASK_VEHICLE_DRIVE_WANDER)&&
            matches("TASK::CLEAR_PED_TASKS",N::TASK::CLEAR_PED_TASKS);
    }
    // Speed 0 brings the car to a stop with the AI still steering.
    bool drive(vise::Host host,vise::NativeHandle vehicle,float speed) noexcept {
        vise::NativeHandle ped{};
        if(!(speed>=0.f&&speed<=45.f)||!vehicle.valid()||!available(host)||!player(host,ped))return false;
        vise::NativeCall c;
        if(!c.push_handle(ped)||!c.push_bool(false)||
           host.invoke_native(vise::natives::PED::GET_VEHICLE_PED_IS_USING,c)!=VISE_OK||
           c.ctx.return_count<2||c.return_handle()!=vehicle)return false;
        c.reset();
        if(!c.push_handle(ped)||!c.push_handle(vehicle)||!c.push_f32(speed)||!c.push_i32(wander_flags)||!c.push_bool(false))return false;
        // Set first: a task that reports failure is still cleared.
        active_=true;
        return host.invoke_native(vise::natives::TASK::TASK_VEHICLE_DRIVE_WANDER,c)==VISE_OK;
    }
    // Retries on a later call until the clear is accepted.
    void release(vise::Host host) noexcept {
        vise::NativeHandle ped{};
        if(!active_||!available(host)||!player(host,ped))return;
        vise::NativeCall c;
        if(c.push_handle(ped)&&c.push_bool(false)&&
           host.invoke_native(vise::natives::TASK::CLEAR_PED_TASKS,c)==VISE_OK)active_=false;
    }
    [[nodiscard]] bool active() const noexcept {return active_;}
private:
    static bool player(vise::Host host,vise::NativeHandle& ped) noexcept {
        vise::NativeCall c;
        if(host.invoke_native(vise::natives::PLAYER::PLAYER_PED_ID,c)!=VISE_OK||c.ctx.return_count<2)return false;
        ped=c.return_handle();
        return ped.valid();
    }
    bool active_{};
};
}

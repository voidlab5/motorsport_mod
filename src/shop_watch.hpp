#pragma once
// Robust game mod-shop entry/exit state machine (Stage 13).
// Requires the game's own scripted shop camera (gameplay cam NOT rendering) in
// addition to shop proximity + shop script, so driving past or stopping outside
// a mod shop NEVER steals pedals or pops F4 open prematurely.
// Never auto-re-enters on stopping after the player drives away.
#include <cstdint>

namespace motorsport::shop {

struct WatchInput {
    uint64_t now_ms{};
    bool in_vehicle{};
    bool at_shop_place{};
    bool script_running{};
    bool shop_cam_active{};  // true when GTA's scripted shop camera has taken over
    float speed_mps{};
    bool our_shop_open{};
};

class ShopWatch {
public:
    static constexpr float leave_speed_mps=4.0f;

    bool step(const WatchInput& in) noexcept {
        // Player on foot or away from a shop: definitely not in a vehicle mod shop.
        if(!in.in_vehicle||!in.at_shop_place||!in.script_running){
            in_shop_=false;
            return false;
        }
        // Driving briskly while our shop is closed clears any lingering state immediately.
        if(!in.our_shop_open&&in.speed_mps>leave_speed_mps){
            in_shop_=false;
            return false;
        }
        // Only active when our shop is already covering the title's shop OR the title's
        // own scripted mod-shop camera has actually taken over from gameplay camera.
        if(in.our_shop_open||in.shop_cam_active){
            in_shop_=true;
            return true;
        }
        in_shop_=false;
        return false;
    }

    void reset() noexcept {*this=ShopWatch{};}
    [[nodiscard]] bool active() const noexcept {return in_shop_;}

private:
    bool in_shop_{};
};

}

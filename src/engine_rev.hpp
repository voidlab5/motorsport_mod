#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <excpt.h>

// The title's engine object and drive state as its drivetrain uses them. Gran
// Turismo 5 treats the engine as free while the clutch is open and caps the
// revs at the limit in every state.
namespace motorsport {
// Offsets into the engine object (component slot 18, stride 536, +0xf8).
inline constexpr uintptr_t engine_speed=0x34,engine_torque=0x3c,engine_limit=0x70,engine_idle=0x74;
// The gearbox's drive state, and the title's own "no drive" value.
inline constexpr uintptr_t drive_state_offset=0x50;
inline constexpr int32_t drive_none=3;
inline constexpr float rpm_to_rad=0.104719755f;
// The reference game lets the engine reach 10 RPM over the limit.
inline float rev_cap(float limit) noexcept {return limit+10.f*rpm_to_rad;}
// Opt-in two-step launch limiter (Stage 9): holds a configurable launch RPM
// while manual is active, clutch is open, car is stationary, and throttle is
// applied. Returns the effective angular-speed cap (rad/s).
inline float effective_rev_cap(float idle,float limit,float launch_rpm,bool launch_armed) noexcept {
    const float redline_cap=rev_cap(limit);
    if(!launch_armed||!std::isfinite(launch_rpm)||launch_rpm<=0.f)return redline_cap;
    const float lo=idle*1.35f;
    const float hi=limit*0.92f;
    if(!(hi>lo))return redline_cap;
    return std::min(redline_cap,std::clamp(launch_rpm*rpm_to_rad,lo,hi));
}
inline bool plausible_engine(float speed,float idle,float limit) noexcept {
    return std::isfinite(speed)&&std::isfinite(idle)&&std::isfinite(limit)&&
        idle>0.f&&limit>idle&&limit<5000.f&&speed>=0.f&&speed<10000.f;
}
// Nothing is written unless the object holds the very engine speed the game
// just passed to its gearbox, and has done for three steps running.
struct EngineProof {
    static constexpr unsigned needed=3;
    unsigned matches{};
    bool check(float stored,float passed) noexcept {
        if(!std::isfinite(stored)||!(passed>0.f)||!(std::abs(stored-passed)<=0.01f))matches=0;
        else if(matches<needed)++matches;
        return matches>=needed;
    }
};
// While the clutch is open the drivetrain is put in its own no-drive state, so
// the game revs its engine itself and everything that reads it agrees. The real
// state goes back before the gearbox logic runs again.
class NeutralHold {
public:
    // Physics step, after the gearbox logic. Only a driving state is held.
    bool hold(uintptr_t gearbox) noexcept {
        __try {
            auto* state=reinterpret_cast<int32_t*>(gearbox+drive_state_offset);
            const int32_t real=*state;
            if(real<0||real>2)return false;
            saved_=real;*state=drive_none;gearbox_=gearbox;return true;
        }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    // Before the gearbox logic, and on disarm. A value the game has changed
    // since is left alone.
    void release() noexcept {
        const uintptr_t gearbox=gearbox_.exchange(0);
        if(!gearbox)return;
        __try {
            auto* state=reinterpret_cast<int32_t*>(gearbox+drive_state_offset);
            if(*state==drive_none)*state=saved_.load();
        }__except(EXCEPTION_EXECUTE_HANDLER){}
    }
    [[nodiscard]] bool holding() const noexcept {return gearbox_.load()!=0;}
private:
    std::atomic<uintptr_t> gearbox_{};
    std::atomic<int32_t> saved_{};
};
}

#pragma once
#include "aids_menu.hpp"
#include "top_speed_backend.hpp"
#include "tyres.hpp"
#include "vehicle_resolver.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <string>

namespace motorsport {
// The title's tank component: up to this many tanks, this far apart.
inline constexpr int max_tanks=8;
inline constexpr uintptr_t tank_stride=0x14;
// Script-thread side of the driving aids (marker enable-experimental-aids).
// While the player's car has one set, the title's two calls of its per-wheel
// brake step go through the plugin first: it reads the car's motion and works
// out the traction control's torque share, the stability management's wheel to
// brake, each tyre's wear and the fuel burnt. The engine, brake and tyre hooks
// take the first three; the fuel is taken from the car's tank here, on the
// script thread. The same calls the differential probe uses, so not while it
// runs.
class DrivingAids {
    // What each car's tanks held before fuel use was on for it.
    struct Held {uintptr_t component{};int count{};std::array<float,max_tanks> level{};};
    std::array<Held,8> held_{};
public:
    DrivingAids(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    ~DrivingAids(){idle();}
    DrivingAids(const DrivingAids&)=delete;
    DrivingAids& operator=(const DrivingAids&)=delete;
    void use(const std::map<uint64_t,AidSetup>&,bool file_ok) noexcept;
    // Each demand tick while opted in. No driver means not driving. `grades`
    // are the tyre grades in use, which say how fast the tyres wear.
    // `test` holds the tank at the share the test marker names, while fuel use is
    // on, for a check of a low or empty tank.
    void tick(const std::optional<VehicleReading>&,TopSpeedBackend*,const TyreSetup& grades,bool test=false) noexcept;
    void idle() noexcept;
    // A car with options set, or one whose tank may have to be filled back.
    [[nodiscard]] bool wants_tick() const noexcept {
        return !book_.empty()||extra_brake_tcs_>0||extra_engine_brake_>0||
            std::any_of(held_.begin(),held_.end(),[](const Held& h){return h.component!=0;});
    }
    // Stage 9: opt-in brake-based TCS (0..10) and compression/engine braking (0..100%),
    // fed into the single per-wheel brake owner alongside ASM.
    void set_drivetrain_extras(int brake_tcs,int engine_brake,float throttle,bool clutch_open) noexcept;
    [[nodiscard]] const AidView& view() const noexcept {return view_;}
    // How often traction control has cut and stability has braked, for the lamps.
    static void activity(uint64_t& cut,uint64_t& braked) noexcept;
    // What is in the car's tanks and what they take, litres.
    static bool fuel_level(uintptr_t component,float& litres,float& size) noexcept;
    // The player's car has traction control set: the engine's calls are needed.
    // An empty tank needs none: the title makes the engine misfire and die.
    [[nodiscard]] bool traction() const noexcept {return view_.setup.tcs>0&&installed_;}
    [[nodiscard]] bool stability() const noexcept {
        return (view_.setup.oversteer>0||view_.setup.understeer>0||extra_brake_tcs_>0||extra_engine_brake_>0)&&installed_;
    }
    [[nodiscard]] bool wearing() const noexcept {return view_.setup.wear>0&&installed_;}
    // How much lighter the car is for the fuel it has burnt.
    [[nodiscard]] int burnt_kg() const noexcept {return int(used_litres_*fuel_kg_per_litre+0.5f);}
private:
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    std::map<uint64_t,AidSetup> book_;
    AidView view_{};
    bool file_ok_{true},installed_{},header_{};
    uint64_t next_report_{},rows_{};
    void fuel(uintptr_t component,bool on,float level) noexcept;
    float test_fuel(bool marked) noexcept;
    float taken_{},view_fuel_{},view_tank_{},used_litres_{};
    int extra_brake_tcs_{},extra_engine_brake_{};
};
// For the physics threads: the torque share the player's engine is given, the
// braking to add at a wheel and the share of grip a worn tyre has left; 1, 0
// and 1 when there is nothing to do.
[[nodiscard]] float traction_share() noexcept;
[[nodiscard]] float stability_force(uintptr_t wheel) noexcept;
[[nodiscard]] float tyre_wear_grip(uintptr_t tyre) noexcept;
}

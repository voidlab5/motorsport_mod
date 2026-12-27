#pragma once
// Script-thread side of the flywheel, clutch, propeller shaft and rev range
// (marker enable-experimental-drivetrain). The title's drivetrain steps go
// through the plugin while the player's car has such a part: for that car only,
// and only while a step or pass runs, the engine reads a copy of its data and
// the gearbox a copy of its configuration with the parts' figures, and the
// engine's rev limit is raised. Both are put back before it returns. Otherwise
// the title is untouched. enable-drivetrain-probe runs the same hooks without
// changing anything.
#include "drivetrain_parts.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <map>
#include <string>

namespace motorsport {
// What the rev range is moved by while the player's engine is stepped, rad/s.
struct RevRange {float curve{},limit{},stock_limit{};};
// On a physics thread: the moved range of this engine, inside its step only.
bool drivetrain_rev_range(uintptr_t engine,RevRange& out) noexcept;
// The range the car in use is given, for the dyno's figures.
RevRange drivetrain_rev_in_use() noexcept;

struct DrivetrainView {
    bool available{},parked{},applied{},failed{},file_ok{true};
    uint64_t model{};
    DrivetrainBuild build{};
};

class DrivetrainHook {
public:
    DrivetrainHook(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    // The builds in use, from the garage, whenever they change.
    void use(const std::map<uint64_t,DrivetrainBuild>&,bool file_ok) noexcept;
    // Each demand tick while opted in. `record` runs the hooks to watch only;
    // `revs` says the engine parts that move the rev range are in use.
    void tick(const std::optional<VehicleReading>&,TopSpeedBackend*,bool record,bool change,bool revs) noexcept;
    void idle() noexcept;
    [[nodiscard]] bool wants_tick() const noexcept {return !builds_.empty();}
    [[nodiscard]] const DrivetrainView& view() const noexcept {return view_;}
private:
    void report(bool force=false) noexcept;
    // The model's build, without the revs while its engine parts are not in use.
    [[nodiscard]] DrivetrainBuild build_of(uint64_t model) const noexcept;
    std::filesystem::path dir_;
    std::string token_;
    std::map<uint64_t,DrivetrainBuild> builds_;
    DrivetrainView view_{};
    bool header_{},file_ok_{true},record_{},revs_{};
    uint64_t next_report_{},rows_{};
};
}

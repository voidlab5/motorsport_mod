#pragma once
// Keeps the player's four wheel drive car at its garage torque split
// (centre.hpp) from the script thread; there is no hook. centre-status.txt says
// what was found and done.
#include "centre_menu.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <string>

namespace motorsport {
class CentreControl {
public:
    CentreControl(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    ~CentreControl(){idle();}
    CentreControl(const CentreControl&)=delete;
    CentreControl& operator=(const CentreControl&)=delete;
    void use(const CentreBook&,bool file_ok) noexcept;
    // Reads the wheels' shares; changes them only with `change`.
    void tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,bool change) noexcept;
    // Nothing is wanted: the car's own shares back.
    void idle() noexcept;
    [[nodiscard]] bool wants_tick() const noexcept {return !book_.empty()||keeper_.holding();}
    [[nodiscard]] const CentreView& view() const noexcept {return view_;}
private:
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    CentreBook book_;
    CentreKeeper keeper_;
    CentreView view_{};
    std::string shares_;
    uint64_t next_report_{};
    bool file_ok_{true};
};
}

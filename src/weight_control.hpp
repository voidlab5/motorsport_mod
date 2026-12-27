#pragma once
// Keeps the player's car at its garage weight (weight.hpp) from the script
// thread; there is no hook. weight-status.txt says what was found and done.
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include "weight_menu.hpp"
#include <filesystem>
#include <map>
#include <string>

namespace motorsport {
class WeightControl {
public:
    WeightControl(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    ~WeightControl(){idle();}
    WeightControl(const WeightControl&)=delete;
    WeightControl& operator=(const WeightControl&)=delete;
    void use(const std::map<uint64_t,WeightBuild>& builds,bool file_ok) noexcept;
    // Reads the car's weight; changes it only with `change`.
    void tick(const std::optional<VehicleReading>& driver,TopSpeedBackend* backend,bool change) noexcept;
    // Fuel burnt from a car's tank makes it that much lighter.
    void lighten(uint64_t model,int kg) noexcept {burnt_model_=model;burnt_kg_=kg>0?kg:0;}
    // Nothing is wanted: the car's own figures back.
    void idle() noexcept;
    [[nodiscard]] bool wants_tick() const noexcept {return !builds_.empty()||keeper_.holding()||burnt_kg_>0;}
    [[nodiscard]] const WeightView& view() const noexcept {return view_;}
private:
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    std::map<uint64_t,WeightBuild> builds_;
    uint64_t burnt_model_{};
    int burnt_kg_{};
    WeightKeeper keeper_;
    WeightView view_{};
    WeightTarget seen_{};
    WeightState found_{WeightState::off};
    uint64_t next_report_{};
    // What the physics drives the car with.
    float body_kg_{};
    // Where the title is mapped, for its copy function.
    uintptr_t image_{};
    bool file_ok_{true};
};
}

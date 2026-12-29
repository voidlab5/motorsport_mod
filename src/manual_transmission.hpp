#pragma once
#include "close_ratio.hpp"
#include "drive_record.hpp"
#include "gear_menu.hpp"
#include "manual_policy.hpp"
#include "road_test.hpp"
#include "stall.hpp"
#include "top_speed_backend.hpp"
#include "vehicle_resolver.hpp"
#include <filesystem>
#include <set>
#include <atomic>
#include <thread>
#include <string>
namespace motorsport {
// What a wheel asks of the gearbox (wheel.hpp).
struct WheelGears {
    bool connected{};
    bool h_pattern{};     // the lever chooses the gear
    int lever{};          // 0 neutral, -1 reverse, 1 to 6
    bool has_clutch{};    // a clutch pedal, which the lever then needs
    float clutch{};       // 0 released to 1 floored
    float gas{};          // physical accelerator pedal travel, 0 to 1
    float two_step_rpm{}; // optional two-step launch limiter RPM (0 = disabled)
    int auto_upshift_pct{98}; // crisp auto-mode redline upshift % (0 = disabled)
    bool up{},down{};     // a paddle pressed since the last call
};
class ManualTransmission {
public:
    ManualTransmission(vise::Host host,std::filesystem::path dir,std::string token):backend_(host),host_(host),dir_(std::move(dir)),token_(std::move(token)){}
    ~ManualTransmission(){if(image_worker_.joinable())image_worker_.join();}
    void tick(const std::optional<VehicleReading>&,bool foreground,unsigned keys,bool inhibited) noexcept;
    // With keep_gearbox the player's gear ratios stay in use: only manual ends.
    void idle(bool keep_gearbox=false) noexcept;
    // Adjustable gear ratios. The settings page and saved setups need the
    // driver's gearbox found even with manual off.
    [[nodiscard]] bool wants_gears() const noexcept {return page_open_||!book_.empty()||!close_.empty()||!watched_.empty();}
    void gear_page(bool open) noexcept {page_open_=open;}
    [[nodiscard]] GearView gear_view() const noexcept {return view_;}
    // A gearbox's own gearing; false while ours is in it or it cannot be read.
    [[nodiscard]] static bool read_gearing(uintptr_t gearbox,GearStock&) noexcept;
    // The ratios in use, from the garage, whenever they change, and the models
    // with a close-ratio box, whose ratios are worked out from the car.
    void use_gears(const GearBook&,const std::set<uint64_t>& close,bool file_ok) noexcept;
    // Per script tick: keeps the road empty while a road test runs.
    void frame() noexcept;
    // Per script tick from the wheel, before frame().
    void wheel(const WheelGears&) noexcept;
    // Per script tick from the controller, before frame(): its clutch button
    // and how far its accelerator is down.
    void pad(bool clutch,float gas) noexcept {pad_clutch_=clutch;pad_gas_=gas;}
    void shutdown() noexcept;
    [[nodiscard]] bool wants_tick() const noexcept {return armed_||hud_.active;}
    // Marker-scoped, bounded passive telemetry; false resets the one-shot.
    bool clutch_probe_demand(bool requested) noexcept;
    [[nodiscard]] ManualHud hud() const noexcept {return hud_;}
    // Live physics-thread state, updated every step without the 250ms HUD throttle.
    [[nodiscard]] bool in_reverse() const noexcept;
    [[nodiscard]] bool in_neutral() const noexcept;
    // The key that works the clutch now, else 0.
    [[nodiscard]] int clutch_key() const noexcept {return key_clutch_&&hud_.active?clutch_vk_:0;}
    // The native backend once the title image is verified, else null. The
    // first calls start the search on a worker.
    [[nodiscard]] TopSpeedBackend* ready_backend() noexcept {
        try {return prepare_backend()?&backend_:nullptr;}catch(...){return nullptr;}
    }
private:
    void report(bool force=false) noexcept;
    bool prepare_backend();
    bool check_target(const ManualTarget&) noexcept;
    void keep_gears(const VehicleReading&);
    // With the physics lock held, so no step has the ratio list swapped.
    void refresh_gears(const VehicleReading&,const ManualTarget&) noexcept;
    GearBook book_;
    std::set<uint64_t> close_;
    // Models whose gearing was looked at or changed since the mod loaded. They
    // stay recorded (drive_record.hpp) on the car's own gearing too, so there
    // is something to compare a setup with.
    std::set<uint64_t> watched_;
    GearView view_{};
    // Whether the gearbox in use was chosen by a manual session.
    bool page_open_{},gear_file_ok_{true},manual_target_{};
    TopSpeedBackend backend_;
    vise::Host host_;
    RoadSession road_;
    AiDriver ai_;
    bool road_mode_{},traffic_ready_{};
    // Why manual last ended, and what the next idle() call would record.
    const char* exit_{"none"};const char* why_{"no-demand"};
    uint64_t engine_moves_{};
    uint64_t on_at_{},on_ms_{},toggle_presses_{};
    TrafficOff traffic_;
    TrafficCheck traffic_check_;
    uint64_t nearby_due_{};
    Nearby nearby_;
    uint64_t traffic_frames_{};
    uint64_t pedal_deadline_{},clutch_presses_{};
    float road_pedal_{};
    bool key_clutch_{},key_down_{},pad_clutch_{};
    float pad_gas_{},wheel_gas_{};
    // Stalling (stall.hpp): the physics step is read, the game engine is switched here.
    void stall_frame(uint64_t now) noexcept;
    void start_engine() noexcept;
    bool switch_engine(bool on) noexcept;
    bool pedal_used_{},stalled_{},engine_off_{},stall_ready_{};
    vise::NativeHandle stall_vehicle_{},driver_vehicle_{};
    uint64_t stalls_{},restarts_{},engine_reapplied_{},engine_checked_{};
    int engine_running_{-1};
    int clutch_vk_{0xA0};
    std::atomic<int> image_state_{};
    std::atomic<uintptr_t> prepared_image_{};
    std::thread image_worker_;
    std::optional<ManualTarget> verified_target_;
    bool verified_timer_writable_{};
    std::filesystem::path dir_;
    std::string token_;
    uint64_t last_event_{},last_sequence_{},next_status_{},arm_deadline_{},next_probe_{};
    uint64_t last_clutch_sample_{},last_drive_sample_{},last_launch_sample_{},clutch_probe_deadline_{};
    std::optional<ManualTarget> clutch_probe_identity_{};
    bool clutch_probe_exhausted_{};
    bool armed_{},test_mode_{},reported_idle_{};
    ManualHud hud_{};
};
}


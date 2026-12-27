#pragma once
#include "diff_probe.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace motorsport {
// Script-thread side of the differential probe (marker enable-diff-probe).
// While it runs, one call in the physics step goes through the plugin, which
// copies the player's records and calls the game's own function unchanged.
class DiffProbe {
public:
    DiffProbe(std::filesystem::path dir,std::string token):dir_(std::move(dir)),token_(std::move(token)){}
    // Each demand tick while opted in. An empty target means not driving.
    void tick(const ProbeTarget&,float speed,uint64_t model) noexcept;
    // Puts the call back, writes what is left and reports.
    void stop() noexcept;
private:
    void drain();
    void report(bool force=false) noexcept;
    std::filesystem::path dir_;
    std::string token_;
    bool running_{},header_{},reported_{};
    uint64_t next_report_{};
    // One line per model seen, for the status file.
    std::vector<std::pair<uint64_t,std::string>> layouts_;
};
}

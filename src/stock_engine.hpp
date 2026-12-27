#pragma once
// The title's own engine sound of one car, turned down and given back. Every
// car has an engine sound object that the title updates each audio frame
// (0x1408362a0). It plays an engine and an exhaust sound (+0x1d8, +0x1e0), and
// for a car close by one better sound in their place (+0x500 or +0x510) with a
// loop beside it (+0x530). Right after that update these get their level again,
// for the held car only. Everything else of the car, tyres, wind, doors, horn,
// starter and crashes, stays as it is. Nothing is stopped: the title's sounds
// run on unheard, and come back as soon as nobody holds them.
#include <cstdint>

namespace motorsport {
class StockEngine {      // script thread only
public:
    ~StockEngine(){release();}
    // Quiet for this entity, renewed on every call; it lapses after a second.
    // False when the title can't be hooked: its engine is then heard as ever.
    bool hold(uintptr_t image,uint32_t entity) noexcept;
    // Back up over a tenth of a second. The hook stays to do that.
    void give_back() noexcept;
    // Back up and the hook out, for good or before a reload.
    void release() noexcept;
    [[nodiscard]] const char* reason() const noexcept;
    [[nodiscard]] bool fault() const noexcept;
};
struct StockEngineStats {
    uint64_t updates{},quieted{},faults{};
    float gain{1.f},own_db[5]{}; // of the held car
    int sounds{};
};
[[nodiscard]] StockEngineStats stock_engine_stats() noexcept;
// Any thread: is this car's own engine sound being kept quiet now?
[[nodiscard]] bool stock_engine_held(uint32_t entity) noexcept;
}

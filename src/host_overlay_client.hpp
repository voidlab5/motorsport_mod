#pragma once
#include "handling_menu.hpp"
#include "input_hold.hpp"
#include <limits>
#include <string>

namespace motorsport {
inline constexpr uint64_t no_overlay_revision=std::numeric_limits<uint64_t>::max();
// Version 1 ABI: fixed-width scalars and a transient, immutable byte buffer.
struct HostOverlayApi {
    using Claim=uint64_t(*)();
    using Submit=uint64_t(*)(uint64_t,const uint8_t*,uint32_t);
    using Owner=uint64_t(*)(uint64_t);
    using Recorded=uint64_t(*)(uint64_t,uint64_t);
    Claim claim{};
    Submit submit{};
    Owner hide{};
    Recorded recorded{};
    Owner release{};
    // A patched host also takes a picture below the text and gives the mouse;
    // without these the panels stay text only.
    using Image=uint64_t(*)(uint64_t,const uint8_t*,uint32_t,const uint8_t*,uint32_t,uint32_t);
    using Layout=uint64_t(*)(uint64_t,uint32_t*);
    using Pointer=uint64_t(*)(uint64_t,uint32_t);
    Image image{};
    Layout layout{};
    Pointer pointer{};
    // And keeps keys from the title; without it the title sees every key.
    using Input=uint64_t(*)(uint64_t,uint32_t,const uint8_t*,uint32_t);
    Input input{};
    [[nodiscard]] bool complete() const noexcept {return claim&&submit&&hide&&recorded&&release;}
    [[nodiscard]] bool graphics() const noexcept {return image&&layout&&pointer;}
};

// Where the picture stands on the output, the output's size, and the panel's
// scale.
struct OverlayPlace {
    uint32_t x{},y{},width{},height{},output_width{},output_height{},scale_milli{};
};

struct OverlayFrame {
    bool ready{},recorded{};
    uint64_t revision{no_overlay_revision},ticket{};
};

// Pure client transport, independent of Windows input and game natives. A
// hidden but owned slot can accept F8. Only a fresh host receipt can give a
// visible revision; grace for the first recording permits no confirmation.
class HostOverlayClient {
public:
    explicit HostOverlayClient(HostOverlayApi api) noexcept:api_(api){}
    ~HostOverlayClient(){close();}
    HostOverlayClient(const HostOverlayClient&)=delete;
    HostOverlayClient& operator=(const HostOverlayClient&)=delete;
    bool open() noexcept;
    void close() noexcept;
    // `picture` is sent below the text; `version` changes when its pixels do.
    OverlayFrame update(const MenuPanel&,bool foreground,bool snapshot_fresh,uint64_t now,
                        const Picture* picture=nullptr,uint64_t version=0);
    [[nodiscard]] bool graphics() const noexcept {return owner_&&api_.graphics();}
    [[nodiscard]] std::optional<OverlayPlace> place() const noexcept;
    void want_pointer(bool wanted) const noexcept;
    // The host forgets a hold that is not repeated.
    void hold_input(const InputHold&) const noexcept;
private:
    void hide() noexcept;
    HostOverlayApi api_;
    uint64_t owner_{},ticket_{},submitted_at_{},revision_{no_overlay_revision},picture_{};
    bool acknowledged_{};
    std::string payload_;
};

// Bounded host wire-format panel, without external assets or dependencies.
std::string encode_host_panel(const MenuPanel&,bool with_graph=false);
}

#pragma once
// The new shop in the game: opens and closes the pages, feeds them keys and
// what is known of the car, draws them, and moves the camera. What the player
// asks for comes back as commands for the plugin to carry out.
#include "gameui_api.hpp"
#include "shop_camera.hpp"
#include "shop_input.hpp"
#include "shop_screens.hpp"
#include "shop_sprites.hpp"
#include "ui_stage.hpp"

namespace motorsport::shopui {
class ShopUi {
public:
    // What the keyboard says, so that the tests can stand in for it.
    struct Keys {
        bool (*down)(int vk){};
        bool (*any)(){};
    };
    struct Tick {
        uint64_t now{};
        // The game's window is in front; the player sits in a standing car.
        bool in_front{},may_stay{};
        vise::NativeHandle car{};
        // Optional held action from a DirectInput steering wheel's buttons/D-pad.
        Action wheel_action{Action::none};
    };
    // `shared` is the drawing kit when the dashboard uses it too; its owner then
    // releases it. Without one the shop has its own.
    ShopUi(const vise::Host& host,Keys keys,ui::Stage* shared=nullptr):host_(host),keys_(keys),shared_(shared) {}
    // The picture, the fonts and the hooks, a step at a time: call now and then
    // while the shop is switched on. True once a page can be drawn.
    bool prepare(uintptr_t image,uint64_t now);
    [[nodiscard]] bool ready() const noexcept {return stage().ready();}
    [[nodiscard]] bool open() const noexcept {return open_;}
    // Opens on the first page once see() has said what there is.
    bool start() noexcept;
    void close() noexcept;
    // The pad's way in, the right stick held and View: once for each press.
    bool chord() noexcept;
    // What there is to show; the pages wait for it after each command.
    void see(ShopView view);
    // Whether the title's own shop is under the pages, to be hidden by them, and
    // the layer of the title's they are drawn in.
    void stage(bool cover,int layer) noexcept {
        if(cover!=cover_||layer!=layer_)canvas_.reset();
        cover_=cover;layer_=layer;
    }
    // Once after the player left by the way out, not by the key that toggles.
    bool left() noexcept {return std::exchange(left_,false);}
    // Every tick while the shop is on, open or not. At most one command.
    std::optional<Command> frame(const Tick&);
    // Whether the finishes' picture is there to draw from.
    [[nodiscard]] bool has_finishes() const noexcept {return stage().finishes();}
    // The look the picked row would put on the car, as slot and part; nothing
    // for any other row.
    [[nodiscard]] std::optional<std::pair<uint32_t,uint32_t>> tried() const noexcept;
    // The paint type that goes with it, when the row is a colour in another one.
    [[nodiscard]] std::pair<uint32_t,uint32_t> tried_with() const noexcept;
    // The part of ours picked, whose figures the card compares.
    [[nodiscard]] std::optional<size_t> part() const noexcept;
    // The system whose settings are on the page.
    [[nodiscard]] std::optional<System> system() const noexcept;
    // For parked checks: a key as if pressed, on the next tick.
    void press(Action action) noexcept {pressed_=action;}
    // Gives the title back everything: before the mod goes.
    void shutdown() noexcept;
    [[nodiscard]] std::string status() const;
private:
    static constexpr uint64_t answer_ms=1500;
    bool button(uint32_t hash) const noexcept;
    float axis(uint32_t hash) const noexcept;
    void block() const noexcept;
    void measure() noexcept;
    void draw();

    vise::Host host_;
    Keys keys_;
    [[nodiscard]] ui::Stage& stage() noexcept {return shared_?*shared_:own_;}
    [[nodiscard]] const ui::Stage& stage() const noexcept {return shared_?*shared_:own_;}
    ui::Stage* shared_{};
    ui::Stage own_;

    bool open_{},blocking_{},pad_{},chord_down_{},cover_{},left_{};
    int layer_{4};
    Screen screen_{};
    std::optional<Catalog> catalog_;
    Reader reader_;
    Repeat repeat_;
    ShopCamera camera_;
    vise::NativeHandle car_{};
    // A command was given and what came of it has not been seen yet.
    uint64_t asked_{};
    uint64_t last_tick_{};
    float width_{1920.f},scale_{1.f};
    std::optional<ui::Canvas> canvas_;
    size_t sprites_shown_{};
    Action pressed_{Action::none};
};
}

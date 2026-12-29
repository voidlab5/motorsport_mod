#pragma once
// The controller's buttons for what the driving keys do. At the wheel:
//   manual on:          B shifts up, X shifts down, LB is the clutch
//   right stick held:   d-pad up manual or automatic, right the driving camera
//                       (through the mod's and back to the title's), left the
//                       dashboard, down its units
// The right stick's button only turns the view, so holding it fires and draws
// nothing. RB is never taken: it stays the title's.
//
// The launcher turns keys and mouse buttons into pad buttons, so the pad counts
// only once it was used with none of those down, and no longer after one is:
// someone on the keyboard keeps every one of the title's own actions.
#include "action_hash.hpp"
#include <cstdint>
#include <utility>

namespace motorsport::pad {
// What is down, as the title reads it. `rs` is the right stick pushed in.
struct Buttons {
    bool lb{},rs{},b{},x{},up{},down{},left{},right{};
    // A trigger or the steering stick is being worked.
    bool moving{};
};
struct Commands {
    // As the gearbox's keys give them: 1 manual on or off, 2 up, 4 down.
    unsigned manual_keys{};
    bool clutch{};
    // Held, like the keys they stand for: the keys' readers take the presses.
    bool camera{},dashboard{},units{};
    // The title's own actions on the buttons taken are to be switched off.
    bool block_gearbox{},block_layer{};
};

// Which action answers to each button in ordinary play was read from the running
// title. An action switched off reads as not held, so none read is in the lists
// switched off. The bumper is read from an aircraft's action, which does nothing
// in a car, while the car's own aim on the same button is switched off.
using shopui::action_hash;
inline constexpr uint32_t read_lb[]{action_hash("INPUT_VEH_FLY_SELECT_TARGET_LEFT")};
// The other actions on the right stick blink for one tick; these stay on while
// it is held (look behind, or the next shot while the title's film camera is up).
inline constexpr uint32_t read_rs[]{action_hash("INPUT_LOOK_BEHIND"),action_hash("INPUT_CINEMATIC_CAM_CHANGE_SHOT")};
inline constexpr uint32_t read_b[]{action_hash("INPUT_CONTEXT_B"),action_hash("INPUT_GAME_MENU_CANCEL")};
inline constexpr uint32_t read_x[]{action_hash("INPUT_CONTEXT_X")};
inline constexpr uint32_t read_up[]{action_hash("INPUT_INTERACT_OPTION1")},read_down[]{action_hash("INPUT_INTERACT_OPTION2")};
inline constexpr uint32_t read_left[]{action_hash("INPUT_DOCUMENT_PAGE_NEXT")},read_right[]{action_hash("INPUT_DOCUMENT_PAGE_PREV")};
// What else the title does with B, X and LB at the wheel, off while manual is on.
inline constexpr uint32_t gearbox_off[]{
    action_hash("INPUT_VEH_HEADLIGHT"),action_hash("INPUT_VEH_HEADLIGHT_NEXT"),action_hash("INPUT_VEH_DUCK"),action_hash("INPUT_VEH_DETACH"),
    action_hash("INPUT_VEH_CAR_BOOST"),action_hash("INPUT_CINEMATIC_CAM"),action_hash("INPUT_CINEMATIC_CAM_HOLD"),
    action_hash("INPUT_VEHICLE_MELEE"),action_hash("INPUT_SHOVE"),action_hash("INPUT_VEH_RELOAD"),action_hash("INPUT_VEH_JUMP"),
    action_hash("INPUT_NEXT_CAMERA"),action_hash("INPUT_VEH_TRANSITION"),
    action_hash("INPUT_VEH_AIM"),action_hash("INPUT_VEH_CAR_AIM"),action_hash("INPUT_VEH_BOAT_AIM"),action_hash("INPUT_VEH_PLANE_AIM"),
    action_hash("INPUT_PICKUP"),action_hash("INPUT_CINEMATIC_CAM_EXIT"),action_hash("INPUT_PREV_CAMERA"),action_hash("INPUT_TOGGLE_HOLSTER"),
    action_hash("INPUT_OPEN_WHEEL_MENU"),action_hash("INPUT_CHARACTER_WHEEL"),
    action_hash("INPUT_SELECT_NEXT_WEAPON"),action_hash("INPUT_SELECT_PREV_WEAPON"),
    action_hash("INPUT_VEH_SELECT_NEXT_WEAPON"),action_hash("INPUT_VEH_SELECT_PREV_WEAPON")};
// What the d-pad and View do, off while the right stick is held.
inline constexpr uint32_t layer_off[]{
    action_hash("INPUT_PHONE"),action_hash("INPUT_VEH_NEXT_RADIO"),action_hash("INPUT_VEH_PREV_RADIO"),
    action_hash("INPUT_OPEN_WHEEL_MENU"),action_hash("INPUT_VEH_HEADLIGHT"),action_hash("INPUT_VEH_ROOF"),
    action_hash("INPUT_VEH_INDICATOR_LEFT"),action_hash("INPUT_VEH_INDICATOR_RIGHT"),action_hash("INPUT_PLAYER_MENU"),
    action_hash("INPUT_VEH_SHUFFLE"),action_hash("INPUT_VEH_TOGGLE_EXTERIOR"),action_hash("INPUT_QUICK_USE_ITEM"),
    action_hash("INPUT_QUICK_USE_ITEM_ALT"),action_hash("INPUT_TALK"),action_hash("INPUT_DETONATE"),action_hash("INPUT_REVEAL_HUD"),
    action_hash("INPUT_HUD_SPECIAL"),action_hash("INPUT_MAP"),action_hash("INPUT_CINEMATIC_CAM"),action_hash("INPUT_CINEMATIC_CAM_HOLD")};

class Reader {
public:
    static constexpr uint64_t key_grace_ms=300;
    // `listening`: the player drives, the game is in front and no menu is up.
    // `key_down`: a key or mouse button is. `manual`: the gearbox is ours.
    Commands read(const Buttons& is,bool listening,bool key_down,bool manual,uint64_t now) noexcept {
        Commands out{};
        if(key_down){key_seen_=true;last_key_=now;pad_=false;}
        const bool quiet=!key_down&&(!key_seen_||now-last_key_>=key_grace_ms);
        if(quiet&&(is.lb||is.rs||is.b||is.x||is.up||is.down||is.left||is.right||is.moving))pad_=true;
        const Buttons was=std::exchange(was_,is);
        if(!listening||!pad_){
            camera_=dash_=units_=false;
            return out;
        }
        const bool layer=is.rs;
        // True from a press made with the stick held until the button is let go.
        const auto latch=[layer](bool& held,bool down,bool before){
            if(!down)held=false;
            else if(!before&&layer)held=true;
            return held;
        };
        out.camera=latch(camera_,is.right,was.right);
        out.dashboard=latch(dash_,is.left,was.left);
        out.units=latch(units_,is.down,was.down);
        if(layer&&is.up&&!was.up)out.manual_keys=1;
        else if(manual&&!layer&&is.b&&!was.b)out.manual_keys=2;
        else if(manual&&!layer&&is.x&&!was.x)out.manual_keys=4;
        out.clutch=manual&&is.lb;
        out.block_gearbox=manual;
        out.block_layer=layer;
        return out;
    }
    // While the pad cannot be read, what is held then is not a press later.
    void deaf() noexcept {
        was_={true,true,true,true,true,true,true,true,false};
        camera_=dash_=units_=false;
    }
private:
    Buttons was_{};
    uint64_t last_key_{};
    bool key_seen_{},pad_{},camera_{},dash_{},units_{};
};
}

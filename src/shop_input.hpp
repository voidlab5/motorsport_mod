#pragma once
// The shop's keys and buttons. The keyboard is read straight from Windows, the
// pad through the title's actions, so any pad it reads works. Which of those
// answer to a button in ordinary play was read from the running title: the menu
// families mostly answer only while one of the title's own menus is up, so most
// buttons are read from a driving or context action of their own. An action
// switched off reads as not held, so none read here is ever switched off. The
// bumpers are read from an aircraft's actions, which do nothing in a car, and
// the car's own aim and fire on the same buttons are switched off.
#include "action_hash.hpp"
#include "shop_screens.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace motorsport::shopui {
struct Binding {
    Action action;
    // Windows key codes.
    std::array<int,2> keys;
    // What answers to the button: any of them.
    std::array<uint32_t,3> pad;
};
// In the order they count when several are down.
inline constexpr std::array bindings{
    Binding{Action::back,{0x08,0x1b},{action_hash("INPUT_GAME_MENU_CANCEL"),action_hash("INPUT_CONTEXT_B"),action_hash("INPUT_FRONTEND_CANCEL")}},
    Binding{Action::up,{0x26,0},{action_hash("INPUT_GAME_MENU_UP"),action_hash("INPUT_INTERACT_OPTION1"),action_hash("INPUT_FRONTEND_UP")}},
    Binding{Action::down,{0x28,0},{action_hash("INPUT_GAME_MENU_DOWN"),action_hash("INPUT_INTERACT_OPTION2"),action_hash("INPUT_FRONTEND_DOWN")}},
    Binding{Action::left,{0x25,0},{action_hash("INPUT_GAME_MENU_LEFT"),action_hash("INPUT_DOCUMENT_PAGE_NEXT"),action_hash("INPUT_FRONTEND_LEFT")}},
    Binding{Action::right,{0x27,0},{action_hash("INPUT_GAME_MENU_RIGHT"),action_hash("INPUT_DOCUMENT_PAGE_PREV"),action_hash("INPUT_FRONTEND_RIGHT")}},
    Binding{Action::select,{0x0d,0},{action_hash("INPUT_GAME_MENU_ACCEPT"),action_hash("INPUT_CONTEXT_A"),action_hash("INPUT_FRONTEND_ACCEPT")}},
    Binding{Action::remove,{0x20,0},{action_hash("INPUT_CONTEXT_X"),action_hash("INPUT_GAME_MENU_OPTION"),action_hash("INPUT_FRONTEND_X")}},
    Binding{Action::extra,{'F',0},{action_hash("INPUT_GAME_MENU_EXTRA_OPTION"),action_hash("INPUT_CONTEXT_Y"),action_hash("INPUT_FRONTEND_Y")}},
    Binding{Action::tab_left,{'Q',0},{action_hash("INPUT_VEH_FLY_SELECT_TARGET_LEFT"),action_hash("INPUT_SCRIPT_LB"),action_hash("INPUT_GAME_MENU_TAB_LEFT")}},
    Binding{Action::tab_right,{'E',0},{action_hash("INPUT_VEH_FLY_SELECT_TARGET_RIGHT"),action_hash("INPUT_SCRIPT_RB"),action_hash("INPUT_GAME_MENU_TAB_RIGHT")}},
    Binding{Action::page_left,{0x21,0},{action_hash("INPUT_CONTEXT_LT"),action_hash("INPUT_SCRIPT_LT"),action_hash("INPUT_FRONTEND_LT")}},
    Binding{Action::page_right,{0x22,0},{action_hash("INPUT_CONTEXT_RT"),action_hash("INPUT_SCRIPT_RT"),action_hash("INPUT_FRONTEND_RT")}},
    Binding{Action::camera,{'C',0},{action_hash("INPUT_PING_SP"),action_hash("INPUT_CINEMATIC_CAM_CHANGE_SHOT"),action_hash("INPUT_GAME_MENU_RS")}}};
inline constexpr uint32_t look_across=action_hash("INPUT_LOOK_LR"),look_down=action_hash("INPUT_LOOK_UD");
// The pad's way in: the right stick held down, and View. (LB, RB and View, and
// View with Menu, are the launcher's own, for its settings.)
inline constexpr std::array<uint32_t,2> view_button{action_hash("INPUT_FRONTEND_SOCIAL_CLUB"),action_hash("INPUT_VEHICLE_RESET")};
// On for as long as the right stick is held in; the shop's camera action blinks
// for one tick, which is a press but not a hold.
inline constexpr std::array<uint32_t,2> stick_held{action_hash("INPUT_LOOK_BEHIND"),action_hash("INPUT_CINEMATIC_CAM_CHANGE_SHOT")};
// Off while the right stick is held, so that View with it does not also open
// the title's map or its own camera.
inline constexpr std::array<uint32_t,3> chord_blocked{action_hash("INPUT_MAP"),action_hash("INPUT_CINEMATIC_CAM"),action_hash("INPUT_CINEMATIC_CAM_HOLD")};
// What the title must not do meanwhile. The first part is the loader kit's list
// (MIT licence); the pedals are ours, as the triggers turn pages here. None of
// these is read above.
inline constexpr std::array<uint32_t,96> blocked_actions{
    0x4cf871d0,0x0f39b3d4,0x972f8d1e,0xe8342ff2,0x580c4473,0xf1301666,0xac4bd4f1,0xd9d0e1c0,0x8ffc75d6,0xcefd9220,0x07ce1e61,0xf84fa74f,
    0xb2f377e8,0xe30cd707,0xde794e3e,0xdb096b85,0x06052d11,0x7dca9c75,0xb73bca77,0xf19be385,0x9469be68,0xcee12b50,0xd0842edf,0xf78d7337,
    0x7f8d09b8,0x9959a6f0,0xf8982f00,0xf63a17f9,0x26a18f47,0x09a92b8b,0xf6bb7378,0x424bd2d2,0xfefab9b4,0x63a0d258,0x65d24c98,0x22e0f7e7,
    0x9785ce13,0x889a626f,0x4d8fb4c1,0xfda83190,
    action_hash("INPUT_VEH_ACCELERATE"),action_hash("INPUT_VEH_BRAKE"),action_hash("INPUT_VEH_ATTACK"),action_hash("INPUT_VEH_AIM"),
    action_hash("INPUT_VEH_CIN_CAM"),
    // What else the buttons read above set off in a car.
    action_hash("INPUT_PREV_CAMERA"),action_hash("INPUT_TOGGLE_HOLSTER"),action_hash("INPUT_VEH_HANDBRAKE_ALT"),action_hash("INPUT_SPECIAL_ABILITY_ACTION"),
    action_hash("INPUT_SWITCH_CHARACTER"),action_hash("INPUT_VEH_TRAVERSAL"),action_hash("INPUT_VEH_JUMP"),action_hash("INPUT_VEH_DROP_PROJECTILE"),
    action_hash("INPUT_VEH_DETACH"),action_hash("INPUT_VEH_CAR_BOOST"),action_hash("INPUT_VEH_HEADLIGHT_NEXT"),action_hash("INPUT_VEHICLE_MELEE"),
    action_hash("INPUT_VEH_RELOAD"),action_hash("INPUT_VEH_TRANSITION"),action_hash("INPUT_SWITCH_CAMERA"),action_hash("INPUT_PLAYER_MENU"),
    action_hash("INPUT_VEH_SHUFFLE"),action_hash("INPUT_VEH_TOGGLE_EXTERIOR"),action_hash("INPUT_QUICK_USE_ITEM"),action_hash("INPUT_QUICK_USE_ITEM_ALT"),
    action_hash("INPUT_VEH_INDICATOR_LEFT"),action_hash("INPUT_VEH_INDICATOR_RIGHT"),action_hash("INPUT_DETONATE"),
    action_hash("INPUT_VEH_ROOF"),action_hash("INPUT_VEH_GRAPPLING_HOOK"),action_hash("INPUT_VEH_FLY_SELECT_NEXT_WEAPON"),action_hash("INPUT_VEH_FLY_VERTICAL_FLIGHT_MODE"),
    action_hash("INPUT_REVEAL_HUD"),action_hash("INPUT_MAP"),action_hash("INPUT_CINEMATIC_CAM"),action_hash("INPUT_CINEMATIC_CAM_HOLD"),
    action_hash("INPUT_VEH_CAR_AIM"),action_hash("INPUT_VEH_BOAT_AIM"),action_hash("INPUT_VEH_PLANE_AIM"),action_hash("INPUT_VEH_PASSENGER_AIM"),
    action_hash("INPUT_PICKUP"),action_hash("INPUT_CINEMATIC_CAM_EXIT"),action_hash("INPUT_VEH_CAR_ATTACK"),action_hash("INPUT_VEH_BOAT_ATTACK"),
    action_hash("INPUT_VEH_PLANE_ATTACK"),action_hash("INPUT_VEH_FLY_ATTACK"),action_hash("INPUT_VEH_PASSENGER_ATTACK"),action_hash("INPUT_VEH_PUSHBIKE_REAR_BRAKE"),
    action_hash("INPUT_COVER_AIM"),action_hash("INPUT_INTERACT_LOCKON_TARGET_INFO"),action_hash("INPUT_INTERACT_LOCKON_STUDY_BINOCULARS"),action_hash("INPUT_PROMPT_PAGE_NEXT"),
    action_hash("INPUT_FRONTEND_SOCIAL_CLUB_SECONDARY"),action_hash("INPUT_VEH_CAR_ACCELERATE"),action_hash("INPUT_VEH_CAR_BRAKE"),action_hash("INPUT_SELECT_WEAPON_UNARMED")};
// The keys above, for the host to keep from the title.
inline constexpr std::array<uint8_t,14> held_keys{0x08,0x1b,0x26,0x28,0x25,0x27,0x0d,0x20,'F','Q','E',0x21,0x22,'C'};

struct Reading {
    Action action{Action::none};
    // Which of the two it came from.
    bool pad{};
    // Something of the menu's is down, on either.
    bool any{};
};
// Larp turns some keys into pad buttons, so a key can arrive as a button too,
// a little later. Pad buttons count only when no key has been down for a while.
class Reader {
public:
    static constexpr uint64_t key_grace_ms=300;
    // `key(code)` and `button(hash)` say what is down; `any_key` that some key is.
    template<class Key,class Button> Reading read(Key&& key,Button&& button,bool any_key,uint64_t now) {
        Reading out{};
        for(const auto& b:bindings)
            for(const int code:b.keys)if(code&&key(code)){if(out.action==Action::none)out.action=b.action;out.any=true;break;}
        if(any_key||out.any)last_key_=now;
        const bool quiet=!last_key_||now-last_key_>=key_grace_ms;
        for(const auto& b:bindings)
            for(const uint32_t hash:b.pad)if(button(hash)){
                out.any=true;
                if(quiet&&out.action==Action::none){out.action=b.action;out.pad=true;}
                break;
            }
        return out;
    }
private:
    uint64_t last_key_{};
};
}

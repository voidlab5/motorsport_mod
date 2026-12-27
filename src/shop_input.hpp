#pragma once
// The shop's keys and buttons. The pad is read through the title's own menu
// actions, so any pad it reads works; the keyboard straight from Windows. While
// a page is up the title's driving and phone actions are switched off.
#include "shop_screens.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace motorsport::shopui {
// The title's name for an action, hashed as it does (lower case, joaat).
constexpr uint32_t action_hash(const char* name) noexcept {
    uint32_t h=0;
    for(;*name;++name){
        h+=uint8_t(*name>='A'&&*name<='Z'?*name+32:*name);h+=h<<10;h^=h>>6;
    }
    h+=h<<3;h^=h>>11;h+=h<<15;
    return h;
}
struct Binding {
    Action action;
    // Windows key codes.
    std::array<int,2> keys;
    // The title keeps different families of menu actions mapped at different
    // times, so each button is read from all three.
    std::array<uint32_t,3> pad;
};
// In the order they count when several are down.
inline constexpr std::array bindings{
    Binding{Action::back,{0x08,0x1b},{action_hash("INPUT_GAME_MENU_CANCEL"),action_hash("INPUT_SCRIPT_RRIGHT"),action_hash("INPUT_FRONTEND_CANCEL")}},
    Binding{Action::up,{0x26,0},{action_hash("INPUT_GAME_MENU_UP"),action_hash("INPUT_SCRIPT_PAD_UP"),action_hash("INPUT_FRONTEND_UP")}},
    Binding{Action::down,{0x28,0},{action_hash("INPUT_GAME_MENU_DOWN"),action_hash("INPUT_SCRIPT_PAD_DOWN"),action_hash("INPUT_FRONTEND_DOWN")}},
    Binding{Action::left,{0x25,0},{action_hash("INPUT_GAME_MENU_LEFT"),action_hash("INPUT_SCRIPT_PAD_LEFT"),action_hash("INPUT_FRONTEND_LEFT")}},
    Binding{Action::right,{0x27,0},{action_hash("INPUT_GAME_MENU_RIGHT"),action_hash("INPUT_SCRIPT_PAD_RIGHT"),action_hash("INPUT_FRONTEND_RIGHT")}},
    Binding{Action::select,{0x0d,0},{action_hash("INPUT_GAME_MENU_ACCEPT"),action_hash("INPUT_SCRIPT_RDOWN"),action_hash("INPUT_FRONTEND_ACCEPT")}},
    Binding{Action::remove,{0x20,0},{action_hash("INPUT_GAME_MENU_OPTION"),action_hash("INPUT_SCRIPT_RLEFT"),action_hash("INPUT_FRONTEND_X")}},
    Binding{Action::extra,{'F',0},{action_hash("INPUT_GAME_MENU_EXTRA_OPTION"),action_hash("INPUT_SCRIPT_RUP"),action_hash("INPUT_FRONTEND_Y")}},
    Binding{Action::tab_left,{'Q',0},{action_hash("INPUT_GAME_MENU_TAB_LEFT"),action_hash("INPUT_SCRIPT_LB"),action_hash("INPUT_FRONTEND_LB")}},
    Binding{Action::tab_right,{'E',0},{action_hash("INPUT_GAME_MENU_TAB_RIGHT"),action_hash("INPUT_SCRIPT_RB"),action_hash("INPUT_FRONTEND_RB")}},
    Binding{Action::page_left,{0x21,0},{action_hash("INPUT_GAME_MENU_LEFT_TRIGGER"),action_hash("INPUT_SCRIPT_LT"),action_hash("INPUT_FRONTEND_LT")}},
    Binding{Action::page_right,{0x22,0},{action_hash("INPUT_GAME_MENU_RIGHT_TRIGGER"),action_hash("INPUT_SCRIPT_RT"),action_hash("INPUT_FRONTEND_RT")}},
    Binding{Action::camera,{'C',0},{action_hash("INPUT_GAME_MENU_RS"),action_hash("INPUT_SCRIPT_RS"),action_hash("INPUT_FRONTEND_RS")}}};
inline constexpr uint32_t look_across=action_hash("INPUT_LOOK_LR"),look_down=action_hash("INPUT_LOOK_UD");
// The pad's way in: LB, RB and View together.
inline constexpr std::array<uint32_t,2> view_button{action_hash("INPUT_SCRIPT_SELECT"),action_hash("INPUT_FRONTEND_SELECT")};
// What the title must not do meanwhile. The first part is the loader kit's list
// (MIT licence); the pedals are ours, as the triggers turn pages here. None of
// these is read above.
inline constexpr std::array<uint32_t,45> blocked_actions{
    0x4cf871d0,0x0f39b3d4,0x972f8d1e,0xe8342ff2,0x580c4473,0xf1301666,0xac4bd4f1,0xd9d0e1c0,0x8ffc75d6,0xcefd9220,0x07ce1e61,0xf84fa74f,
    0xb2f377e8,0xe30cd707,0xde794e3e,0xdb096b85,0x06052d11,0x7dca9c75,0xb73bca77,0xf19be385,0x9469be68,0xcee12b50,0xd0842edf,0xf78d7337,
    0x7f8d09b8,0x9959a6f0,0xf8982f00,0xf63a17f9,0x26a18f47,0x09a92b8b,0xf6bb7378,0x424bd2d2,0xfefab9b4,0x63a0d258,0x65d24c98,0x22e0f7e7,
    0x9785ce13,0x889a626f,0x4d8fb4c1,0xfda83190,
    action_hash("INPUT_VEH_ACCELERATE"),action_hash("INPUT_VEH_BRAKE"),action_hash("INPUT_VEH_ATTACK"),action_hash("INPUT_VEH_AIM"),
    action_hash("INPUT_VEH_CIN_CAM")};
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

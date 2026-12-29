#pragma once
// Translates DirectInput wheel buttons into regular GTA VI controls in BOTH
// KB+M mode (Win32 SendInput matching Larp's keyboard-to-pad layout) and Pad
// mode (direct GTA VI PAD::SET_CONTROL_VALUE_NEXT_FRAME actions, which work
// even when a controller is connected and Larp disables KB+M key mapping).
#include "action_hash.hpp"
#include "wheel.hpp"
#include <array>
#include <bitset>
#include <cstdint>

namespace motorsport::wheel {
// Windows virtual-key constants kept platform-independent for unit tests.
// Note: Larp's host::keys() skips generic VK_CONTROL (0x11) and polls VK_LCONTROL (0xA2).
inline constexpr int vk_back=0x08;
inline constexpr int vk_tab=0x09;
inline constexpr int vk_return=0x0D;
inline constexpr int vk_escape=0x1B;
inline constexpr int vk_space=0x20;
inline constexpr int vk_left=0x25;
inline constexpr int vk_up=0x26;
inline constexpr int vk_right=0x27;
inline constexpr int vk_down=0x28;
inline constexpr int vk_control=0xA2; // VK_LCONTROL

// Pure planner for KB+M mode: which Windows virtual keys should be held this tick.
inline std::bitset<256> plan_game_keys(const Reading& r,const Profile& p,bool driving_live) noexcept {
    std::bitset<256> keys;
    const auto set=[&keys](int vk){if(vk>0&&vk<256)keys.set(size_t(vk));};
    if(r.menu)set(vk_escape);
    if(r.accept)set(vk_return);
    if(r.back)set(vk_back);
    if(r.remove)set(vk_space);
    if(r.extra)set('F');
    if(!(driving_live&&r.rs)){
        if(r.dpad_up)set(vk_up);
        if(r.dpad_down)set(vk_down);
        if(r.dpad_left)set(vk_left);
        if(r.dpad_right)set(vk_right);
    }
    if(!driving_live){
        if(r.down)set(vk_tab);
        if(r.up)set('Q');
        if(r.rs)set('C');
    }
    if(r.page_left)set('Z');
    if(r.page_right)set('X');
    if(r.manual&&!r.rs&&p.rs>=0)set('V');
    if(r.ls)set(vk_control);
    return keys;
}

// Fixed-capacity list of GTA VI PAD action hashes to inject via
// PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, hash, 1.f) in Pad mode.
struct PadActionList {
    std::array<uint32_t,32> hashes{};
    size_t count{};
    void push(uint32_t h) noexcept {
        if(count<hashes.size())hashes[count++]=h;
    }
    [[nodiscard]] bool contains(uint32_t h) const noexcept {
        for(size_t i=0;i<count;++i)if(hashes[i]==h)return true;
        return false;
    }
};

// Pure planner for Pad mode: maps wheel buttons straight to native GTA VI
// frontend/menu/gameplay PAD actions so regular game navigation works even
// when a gamepad is connected and Larp turns off keyboard-to-pad mapping.
inline PadActionList plan_pad_actions(const Reading& r,const Profile& p,bool driving_live,bool paused) noexcept {
    using shopui::action_hash;
    PadActionList out{};
    if(r.menu){
        out.push(action_hash("INPUT_FRONTEND_PAUSE"));
        out.push(action_hash("INPUT_FRONTEND_PAUSE_ALTERNATE"));
    }
    if(r.accept){
        out.push(action_hash("INPUT_FRONTEND_ACCEPT"));
        out.push(action_hash("INPUT_GAME_MENU_ACCEPT"));
        if(!paused)out.push(action_hash("INPUT_CONTEXT_A"));
    }
    if(r.back){
        out.push(action_hash("INPUT_FRONTEND_CANCEL"));
        out.push(action_hash("INPUT_GAME_MENU_CANCEL"));
        if(!paused)out.push(action_hash("INPUT_CONTEXT_B"));
    }
    if(r.remove){
        out.push(action_hash("INPUT_FRONTEND_X"));
        out.push(action_hash("INPUT_GAME_MENU_OPTION"));
        if(!paused)out.push(action_hash("INPUT_CONTEXT_X"));
    }
    if(r.extra){
        out.push(action_hash("INPUT_FRONTEND_Y"));
        out.push(action_hash("INPUT_GAME_MENU_EXTRA_OPTION"));
        if(!paused){
            out.push(action_hash("INPUT_VEH_EXIT"));
            out.push(action_hash("INPUT_ENTER"));
        }
    }
    if(!(driving_live&&r.rs)){
        if(r.dpad_up){
            out.push(action_hash("INPUT_FRONTEND_UP"));
            out.push(action_hash("INPUT_GAME_MENU_UP"));
            if(!paused)out.push(action_hash("INPUT_PHONE"));
        }
        if(r.dpad_down){
            out.push(action_hash("INPUT_FRONTEND_DOWN"));
            out.push(action_hash("INPUT_GAME_MENU_DOWN"));
        }
        if(r.dpad_left){
            out.push(action_hash("INPUT_FRONTEND_LEFT"));
            out.push(action_hash("INPUT_GAME_MENU_LEFT"));
        }
        if(r.dpad_right){
            out.push(action_hash("INPUT_FRONTEND_RIGHT"));
            out.push(action_hash("INPUT_GAME_MENU_RIGHT"));
        }
    }
    if(!driving_live){
        if(r.down){
            out.push(action_hash("INPUT_FRONTEND_LB"));
            out.push(action_hash("INPUT_GAME_MENU_TAB_LEFT"));
        }
        if(r.up){
            out.push(action_hash("INPUT_FRONTEND_RB"));
            out.push(action_hash("INPUT_GAME_MENU_TAB_RIGHT"));
        }
        if(r.rs){
            out.push(action_hash("INPUT_FRONTEND_RS"));
            out.push(action_hash("INPUT_GAME_MENU_RS"));
        }
    }
    if(r.page_left)out.push(action_hash("INPUT_FRONTEND_LT"));
    if(r.page_right)out.push(action_hash("INPUT_FRONTEND_RT"));
    if(r.manual&&!r.rs&&p.rs>=0){
        out.push(action_hash("INPUT_FRONTEND_SELECT"));
        if(!paused)out.push(action_hash("INPUT_NEXT_CAMERA"));
    }
    if(r.ls){
        out.push(action_hash("INPUT_FRONTEND_LS"));
        if(!paused&&driving_live)out.push(action_hash("INPUT_VEH_HORN"));
    }
    return out;
}

#ifdef _WINUSER_
// Sends only key-down / key-up transitions to the foreground game window via
// Win32 SendInput and tracks every held key so release_all() leaves none stuck.
class KeyBridge {
public:
    void sync(const std::bitset<256>& desired) noexcept {
        for(int vk=1;vk<256;++vk){
            const bool want=desired.test(size_t(vk));
            const bool have=held_.test(size_t(vk));
            if(want!=have){
                send(vk,want);
                held_.set(size_t(vk),want);
            }
        }
    }
    void release_all() noexcept {
        for(int vk=1;vk<256;++vk){
            if(held_.test(size_t(vk))){
                send(vk,false);
                held_.reset(size_t(vk));
            }
        }
    }
    [[nodiscard]] bool is_down(int vk) const noexcept {
        return vk>0&&vk<256&&held_.test(size_t(vk));
    }
    [[nodiscard]] size_t held_count() const noexcept {return held_.count();}
private:
    static bool is_extended(int vk) noexcept {
        return vk==VK_UP||vk==VK_DOWN||vk==VK_LEFT||vk==VK_RIGHT||
               vk==VK_PRIOR||vk==VK_NEXT||vk==VK_HOME||vk==VK_END||
               vk==VK_INSERT||vk==VK_DELETE;
    }
    static void send(int vk,bool down) noexcept {
        INPUT in{};
        in.type=INPUT_KEYBOARD;
        in.ki.wVk=static_cast<WORD>(vk);
        in.ki.wScan=static_cast<WORD>(MapVirtualKeyW(static_cast<UINT>(vk),MAPVK_VK_TO_VSC));
        in.ki.dwFlags=(is_extended(vk)?KEYEVENTF_EXTENDEDKEY:0u)|(down?0u:KEYEVENTF_KEYUP);
        (void)SendInput(1,&in,sizeof(in));
    }
    std::bitset<256> held_{};
};
#endif
}

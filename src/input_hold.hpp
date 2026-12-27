#pragma once
// Which keys the title is not to see. A patched host drops them while the mod
// asks, as it does for its own menu; the mod still reads the keyboard itself.
#include <array>
#include <cstdint>

namespace motorsport {
struct InputHold {
    // Every key and controller.
    bool all{};
    std::array<uint8_t,32> keys{};
    uint32_t count{};
    void add(int vk) noexcept {if(vk>0&&vk<256&&count<keys.size())keys[count++]=static_cast<uint8_t>(vk);}
};
// The keys the menus are worked with: the arrows, Enter, Backspace, Escape,
// Home, End, Insert and Delete.
inline constexpr std::array<uint8_t,11> menu_keys{0x26,0x28,0x25,0x27,0x0D,0x08,0x1B,0x24,0x23,0x2D,0x2E};
// While a menu is up on a car that stands, or on foot, the title gets nothing.
// While the car moves only the menu's keys are kept from it, so that it can
// still be steered and stopped. After the menu closes a key still down is kept
// until it is let go, or the title would take the Backspace or Escape that
// closed it.
class MenuHold {
public:
    InputHold update(bool menu_up,bool car_moving,bool menu_key_down) noexcept {
        if(menu_up){keys_=true;all_=!car_moving;}
        else if(!menu_key_down)keys_=all_=false;
        InputHold hold{};hold.all=all_;
        if(keys_)for(const auto key:menu_keys)hold.add(key);
        return hold;
    }
private:
    bool keys_{},all_{};
};
// The new shop's keys, kept from the title while it is open and until they are
// let go after it closes. The pad is not: the shop reads that through the title.
class ShopHold {
public:
    template<class Down> void update(InputHold& hold,bool open,const std::array<uint8_t,14>& keys,Down&& down) noexcept {
        if(open)on_=true;
        else if(on_){
            bool any=false;
            for(const auto key:keys)any=any||down(key);
            on_=any;
        }
        if(on_)for(const auto key:keys)hold.add(key);
    }
private:
    bool on_{};
};
}

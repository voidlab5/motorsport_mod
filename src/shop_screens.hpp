#pragma once
// The shop's screens: where the player is, what a key does there, and how it is
// painted. Holds no rules of its own: what can be bought or set is the
// catalog's. No title calls, so all of it runs in the tests.
#include "shop_catalog.hpp"
#include "ui_draw.hpp"

namespace motorsport::shopui {
enum class Action { none, up, down, left, right, select, back, remove, extra, tab_left, tab_right, page_left, page_right, camera };

// A look put on the car: `item` 0 is the car's own back in that slot. A tab
// with something worn has it restored with the look, at `restore`.
struct LookChange {
    uint64_t model{};uint32_t slot{},item{};int price{},restore{};uint32_t restore_item{},restore_slot{};
    // A paint type going on with a colour; its price is part of `price`.
    uint32_t with_slot{},with_item{};int with_price{};
};
// A worn thing made new: the title's restore part fitted in its slot.
struct RestoreChange {uint64_t model{};uint32_t slot{},item{};int price{};};
// Liveries, stickers or sprayed paint off the car.
struct StripChange {uint64_t model{};std::vector<uint32_t> items;int price{};};
struct PutBack {uint64_t model{};int price{};};
struct NextCamera {};
struct CloseShop {};
// The manual gearbox on or off, from the gearbox's settings page.
struct ToggleManual {};
using Command=std::variant<GarageChange,LookChange,PutBack,SetupChange,NextCamera,CloseShop,RestoreChange,StripChange,ToggleManual>;

enum class Page { tab, section, group, setup };
struct Screen {
    Tab tab{Tab::performance};
    Page page{Page::tab};
    // The row on each tab, kept while the shop is open.
    std::array<int,tab_count> rows{};
    int section_row{},group{},group_row{};
    int setup_row{},axle{};
    // Asking whether to pay for the highlighted item.
    bool confirm{};
    // What is asked about is taking it off, not buying it.
    bool removing{};
    // The paint type picked on the body's and the rims' colour pages.
    std::array<int,2> type{-1,-1};
    // The answer picked there: to pay, or not.
    bool refuse{};
    // The card shows our figures one below the other in place of the bars.
    // What the card shows: 0 the bars, 1 the figures, 2 the car's details.
    int figures{};
    bool operator==(const Screen&) const noexcept=default;
};

// The section the player is on or in; null on a tab with nothing.
const Section* section_of(const Screen&,const Catalog&) noexcept;
// The item highlighted, which is what the card and the car preview.
const Item* highlighted(const Screen&,const Catalog&) noexcept;
// What a question on screen is about: the highlighted item, or taking it off.
std::optional<Item> asked_about(const Screen&,const Catalog&);
Camera camera_of(const Screen&,const Catalog&) noexcept;
// Keeps the place inside what there is: call it whenever the catalog changed.
void settle(Screen&,const Catalog&) noexcept;
// What a key does: moves on the screen, or asks for something to be done.
std::optional<Command> step(Screen&,Action,const Catalog&);

struct Look {
    // Hints as controller buttons, else as keys.
    bool pad{true};
    // The title's own menu is under ours, so the panels must hide it.
    bool cover{true};
};
void paint(const Screen&,const Catalog&,const Look&,ui::Canvas&);

// A held direction: at once, again after 400 ms, then every 90 ms.
class Repeat {
public:
    // The action to do now, given what is held.
    Action poll(Action held,uint64_t now_ms) noexcept {
        if(held!=held_){held_=held;next_=now_ms+first_ms;return held;}
        const bool repeats=held==Action::up||held==Action::down||held==Action::left||held==Action::right;
        if(!repeats||now_ms<next_)return Action::none;
        next_=now_ms+again_ms;
        return held;
    }
    // What is held now does nothing until it is let go: a key that opened or
    // closed something must not act again on the next screen.
    void swallow(Action held) noexcept {held_=held;next_=~0ull;}
    static constexpr uint64_t first_ms=400,again_ms=90;
private:
    Action held_{Action::none};
    uint64_t next_{};
};
}

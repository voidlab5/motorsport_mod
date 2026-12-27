#pragma once
#include "handling_menu.hpp"
#include <filesystem>

namespace motorsport {
struct MenuInput { MenuKey key{MenuKey::none}; bool foreground{},render_fresh{}; uint64_t rendered_revision{}; unsigned manual_keys{}; };
// Render thread publishes only heartbeat/revision and draws immutable snapshots;
// all input, confirmation and tuning requests remain on the serialized tick.
MenuInput poll_menu_input() noexcept;
// The mouse on the gearing graph; width 0 when there is no graph to point at.
// A press is reported once.
GraphPointer poll_graph_pointer() noexcept;
bool start_menu_overlay(const std::filesystem::path&) noexcept;
void stop_menu_overlay() noexcept;
const char* manual_key_name() noexcept;
void publish_menu_panel(const MenuPanel&) noexcept;
void clear_menu_panel() noexcept;
// What the hold on the title's input goes by (input_hold.hpp): whether the
// player's car moves, the clutch key while it works the clutch, else 0, and the
// engine sound's key.
void set_menu_car_moving(bool) noexcept;
void set_menu_clutch_key(int vk) noexcept;
void set_menu_sound_key(int vk) noexcept;
// The new shop (shop_ui.hpp) is open: its keys are not the title's.
void set_shop_open(bool) noexcept;
// The game's window is the one in front.
bool game_in_front() noexcept;
// The setup key is down, without Alt.
bool setup_key_down() noexcept;
}


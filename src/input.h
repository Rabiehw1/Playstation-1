// Controllers and keyboard: SDL game controllers on ports 1 and 2, per-port button
// bindings ([Input-Scarab-Port1/2] in scarab.cfg, SDL's controller names as Arcadia
// writes them), the analog sticks, rumble, and the hotkeys that open the game menu.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include <SDL.h>

#include "libretro.h"
#include "settings.h"

namespace scarab
{
constexpr int kPorts = 2;

// Libretro device ids for the PlayStation controllers Scarab offers.
constexpr unsigned kDevicePad = RETRO_DEVICE_JOYPAD;
constexpr unsigned kDeviceAnalog = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 0);
constexpr unsigned kDeviceDualShock = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 1);
constexpr unsigned kDeviceJoystick = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 2);

// What a frame of events asked for, outside the game.
struct Hotkeys
{
	bool menu = false;          // Guide, Select + Start held, F2, Esc
	bool fullscreen = false;    // F11, Alt + Enter
	bool save_state = false;    // F5
	bool load_state = false;    // F7
	bool next_slot = false;     // F6
	bool screenshot = false;    // F12
	bool pause = false;         // P, Pause
	bool quit = false;          // window closed
};

// Menu navigation from controllers and keyboard (edges, not held state).
struct MenuKeys
{
	bool up = false, down = false, left = false, right = false;
	bool accept = false, cancel = false, page_prev = false, page_next = false;
	std::string pad_control; // SDL controller name of a button pressed this frame
	int key = 0;
	std::string text;
	bool backspace = false;
	float wheel = 0;
	bool mouse_valid = false, mouse_down = false;
	float mouse_x = 0, mouse_y = 0;
};

class Input
{
public:
	void init(Settings &settings);
	void shutdown();
	// Device id for a port's setting ("dualshock"...).
	static unsigned device_id(const std::string &name);
	unsigned device(int port) const;

	// Handles one SDL event. menu_open: the menu gets the navigation.
	void event(const SDL_Event &e, bool menu_open, Hotkeys &hot, MenuKeys &menu);
	// Once per frame, after events: held-button hotkeys (Select + Start), fast-forward.
	void update(Hotkeys &hot);
	bool fast_forward() const { return fast_forward_; }

	// For the core.
	int16_t state(unsigned port, unsigned device, unsigned index, unsigned id);
	bool rumble(unsigned port, retro_rumble_effect effect, uint16_t strength);
	void apply_rumble(bool active);
	// The game doesn't get input while the menu is open.
	void set_suspended(bool s) { suspended_ = s; }

	// For the menu: whether any controller is connected, and its name.
	std::string describe() const;
	int connected() const;

private:
	Settings *settings_ = nullptr;
	std::array<SDL_GameController *, kPorts> pads_{};
	std::array<std::array<uint16_t, 2>, kPorts> rumble_{}; // strong, weak
	// Last motor command per physical controller. Refresh sustained vibration before SDL expires it.
	struct MotorState
	{
		Uint16 low = 0, high = 0;
		Uint32 sent = 0;
	};
	std::array<MotorState, kPorts> motors_{};
	bool suspended_ = false;
	bool fast_forward_ = false;
	Uint32 combo_since_ = 0;
	bool combo_fired_ = false;
	bool menu_axis_[4] = {}; // up down left right from the stick, for edges
	void open_pad(int joystick_index);
	void close_pad(SDL_JoystickID id);
	int port_of(SDL_JoystickID id) const;
	bool pressed(int port, const char *action) const;
	bool key_down(SDL_Scancode sc) const;
};

// The actions bound in [Input-Scarab-PortN], with their default SDL controller names.
struct Binding
{
	const char *key, *label, *fallback;
	unsigned id; // RETRO_DEVICE_ID_JOYPAD_*
};
const std::array<Binding, 16> &bindings();
} // namespace scarab

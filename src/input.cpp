// See input.h.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#include "input.h"
#include "log.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "private_tv/sdl_tv.h"
namespace scarab
{
const std::array<Binding, 16> &bindings()
{
	// The PlayStation's face buttons in their usual places: Cross bottom, Circle right,
	// Square left, Triangle top.
	static const std::array<Binding, 16> b = {{
	    {"Cross", "Cross", "a", RETRO_DEVICE_ID_JOYPAD_B},
	    {"Circle", "Circle", "b", RETRO_DEVICE_ID_JOYPAD_A},
	    {"Square", "Square", "x", RETRO_DEVICE_ID_JOYPAD_Y},
	    {"Triangle", "Triangle", "y", RETRO_DEVICE_ID_JOYPAD_X},
	    {"L1", "L1", "leftshoulder", RETRO_DEVICE_ID_JOYPAD_L},
	    {"R1", "R1", "rightshoulder", RETRO_DEVICE_ID_JOYPAD_R},
	    {"L2", "L2", "lefttrigger", RETRO_DEVICE_ID_JOYPAD_L2},
	    {"R2", "R2", "righttrigger", RETRO_DEVICE_ID_JOYPAD_R2},
	    {"L3", "L3 (left stick press)", "leftstick", RETRO_DEVICE_ID_JOYPAD_L3},
	    {"R3", "R3 (right stick press)", "rightstick", RETRO_DEVICE_ID_JOYPAD_R3},
	    {"Select", "Select", "back", RETRO_DEVICE_ID_JOYPAD_SELECT},
	    {"Start", "Start", "start", RETRO_DEVICE_ID_JOYPAD_START},
	    {"DUp", "D-pad up", "dpup", RETRO_DEVICE_ID_JOYPAD_UP},
	    {"DDown", "D-pad down", "dpdown", RETRO_DEVICE_ID_JOYPAD_DOWN},
	    {"DLeft", "D-pad left", "dpleft", RETRO_DEVICE_ID_JOYPAD_LEFT},
	    {"DRight", "D-pad right", "dpright", RETRO_DEVICE_ID_JOYPAD_RIGHT},
	}};
	return b;
}

namespace
{
const char *section_for(int port)
{
	return port == 0 ? "Input-Scarab-Port1" : "Input-Scarab-Port2";
}

// Keyboard on port 1.
struct KeyBinding
{
	SDL_Scancode sc;
	unsigned id;
};
constexpr KeyBinding kKeys[] = {
    {SDL_SCANCODE_UP, RETRO_DEVICE_ID_JOYPAD_UP},         {SDL_SCANCODE_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN},
    {SDL_SCANCODE_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT},     {SDL_SCANCODE_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT},
    {SDL_SCANCODE_Z, RETRO_DEVICE_ID_JOYPAD_B},           {SDL_SCANCODE_X, RETRO_DEVICE_ID_JOYPAD_A},
    {SDL_SCANCODE_A, RETRO_DEVICE_ID_JOYPAD_Y},           {SDL_SCANCODE_S, RETRO_DEVICE_ID_JOYPAD_X},
    {SDL_SCANCODE_Q, RETRO_DEVICE_ID_JOYPAD_L},           {SDL_SCANCODE_W, RETRO_DEVICE_ID_JOYPAD_R},
    {SDL_SCANCODE_1, RETRO_DEVICE_ID_JOYPAD_L2},          {SDL_SCANCODE_2, RETRO_DEVICE_ID_JOYPAD_R2},
    {SDL_SCANCODE_RETURN, RETRO_DEVICE_ID_JOYPAD_START},  {SDL_SCANCODE_RSHIFT, RETRO_DEVICE_ID_JOYPAD_SELECT},
    {SDL_SCANCODE_BACKSPACE, RETRO_DEVICE_ID_JOYPAD_SELECT},
};

int16_t axis_value(SDL_GameController *pad, SDL_GameControllerAxis axis, float deadzone)
{
	const int v = SDL_GameControllerGetAxis(pad, axis);
	const float f = float(v) / 32767.0f;
	const float a = std::fabs(f);
	if (a < deadzone)
		return 0;
	// Rescale so the deadzone's edge is zero and full deflection is still full.
	const float scaled = (a - deadzone) / (1.0f - deadzone) * (f < 0 ? -1.0f : 1.0f);
	return int16_t(std::clamp(scaled * 32767.0f, -32768.0f, 32767.0f));
}
} // namespace

unsigned Input::device_id(const std::string &name)
{
	if (name == "pad")
		return kDevicePad;
	if (name == "analog")
		return kDeviceAnalog;
	if (name == "joystick")
		return kDeviceJoystick;
	if (name == "none")
		return RETRO_DEVICE_NONE;
	return kDeviceDualShock;
}

unsigned Input::device(int port) const
{
	return device_id(settings_->get("Input-Scarab", port == 0 ? "Port1" : "Port2"));
}

void Input::init(Settings &settings)
{
	settings_ = &settings;
	SDL_GameControllerEventState(SDL_ENABLE);
	for (int i = 0; i < SDL_NumJoysticks(); i++)
		if (SDL_IsGameController(i))
			open_pad(i);
}

void Input::shutdown()
{
	for (auto &p : pads_)
	{
		if (p)
		{
			SDL_GameControllerRumble(p, 0, 0, 0);
			SDL_GameControllerClose(p);
		}
		p = nullptr;
	}
}

void Input::open_pad(int joystick_index)
{
	if (!tv_pad::allow(joystick_index)) return;
	const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(joystick_index);
	if (port_of(id) >= 0)
		return;
	for (int port = 0; port < kPorts; port++)
	{
		if (pads_[size_t(port)])
			continue;
		SDL_GameController *pad = SDL_GameControllerOpen(joystick_index);
		if (!pad)
			return;
		pads_[size_t(port)] = pad;
		motors_[size_t(port)] = {};
		rumble_[size_t(port)] = {};
		logf("Port %d: %s", port + 1, SDL_GameControllerName(pad) ? SDL_GameControllerName(pad) : "controller");
		return;
	}
}

void Input::close_pad(SDL_JoystickID id)
{
	const int port = port_of(id);
	if (port < 0)
		return;
	SDL_GameControllerClose(pads_[size_t(port)]);
	pads_[size_t(port)] = nullptr;
	logf("Port %d: controller disconnected", port + 1);
	// Fill the gap with a controller that isn't on a port yet.
	for (int i = 0; i < SDL_NumJoysticks(); i++)
		if (SDL_IsGameController(i))
			open_pad(i);
}

int Input::port_of(SDL_JoystickID id) const
{
	for (int port = 0; port < kPorts; port++)
		if (pads_[size_t(port)] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads_[size_t(port)])) == id)
			return port;
	return -1;
}

int Input::connected() const
{
	return int(std::count_if(pads_.begin(), pads_.end(), [](SDL_GameController *p) { return p != nullptr; }));
}

std::string Input::describe() const
{
	std::string out;
	for (int port = 0; port < kPorts; port++)
	{
		const char *name = pads_[size_t(port)] ? SDL_GameControllerName(pads_[size_t(port)]) : nullptr;
		out += (port ? ", " : "") + std::string("port ") + std::to_string(port + 1) + ": " +
		       (pads_[size_t(port)] ? (name ? name : "controller") : "none");
	}
	return out;
}

bool Input::key_down(SDL_Scancode sc) const
{
	const Uint8 *keys = SDL_GetKeyboardState(nullptr);
	return keys && keys[sc];
}

bool Input::pressed(int port, const char *control) const
{
	SDL_GameController *pad = pads_[size_t(port)];
	if (!pad || !control || !*control || std::strcmp(control, "none") == 0)
		return false;
	if (std::strcmp(control, "lefttrigger") == 0)
		return SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 12000;
	if (std::strcmp(control, "righttrigger") == 0)
		return SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000;
	const SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(control);
	return b != SDL_CONTROLLER_BUTTON_INVALID && SDL_GameControllerGetButton(pad, b);
}

int16_t Input::state(unsigned port, unsigned device, unsigned index, unsigned id)
{
	if (suspended_ || port >= unsigned(kPorts))
		return 0;
	const unsigned base = device & RETRO_DEVICE_MASK;
	SDL_GameController *pad = pads_[port];
	const float deadzone = float(std::clamp(settings_->get_float("Input-Scarab", "Deadzone"), 0.0, 0.9));
	auto button = [&](unsigned which) -> bool {
		bool on = false;
		for (const auto &b : bindings())
			if (b.id == which)
				on = on || pressed(int(port), settings_->get(section_for(int(port)), b.key).c_str());
		if (port == 0)
			for (const auto &k : kKeys)
				if (k.id == which && key_down(k.sc))
					on = true;
		// A plain controller has no sticks: let the left stick work the D-pad.
		if (pad && this->device(int(port)) == kDevicePad && settings_->get_bool("Input-Scarab", "StickAsDpad"))
		{
			const int16_t x = axis_value(pad, SDL_CONTROLLER_AXIS_LEFTX, 0.5f);
			const int16_t y = axis_value(pad, SDL_CONTROLLER_AXIS_LEFTY, 0.5f);
			if ((which == RETRO_DEVICE_ID_JOYPAD_LEFT && x < 0) || (which == RETRO_DEVICE_ID_JOYPAD_RIGHT && x > 0) ||
			    (which == RETRO_DEVICE_ID_JOYPAD_UP && y < 0) || (which == RETRO_DEVICE_ID_JOYPAD_DOWN && y > 0))
				on = true;
		}
		return on;
	};
	if (base == RETRO_DEVICE_JOYPAD)
	{
		if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
		{
			int16_t mask = 0;
			for (unsigned b = 0; b < 16; b++)
				if (button(b))
					mask = int16_t(mask | (1 << b));
			return mask;
		}
		return button(id) ? 1 : 0;
	}
	if (base == RETRO_DEVICE_ANALOG && pad)
	{
		if (index == RETRO_DEVICE_INDEX_ANALOG_BUTTON)
			return button(id) ? 0x7fff : 0;
		const bool right = index == RETRO_DEVICE_INDEX_ANALOG_RIGHT;
		const bool y = id == RETRO_DEVICE_ID_ANALOG_Y;
		const SDL_GameControllerAxis axis = right ? (y ? SDL_CONTROLLER_AXIS_RIGHTY : SDL_CONTROLLER_AXIS_RIGHTX)
		                                          : (y ? SDL_CONTROLLER_AXIS_LEFTY : SDL_CONTROLLER_AXIS_LEFTX);
		return axis_value(pad, axis, deadzone);
	}
	return 0;
}

bool Input::rumble(unsigned port, retro_rumble_effect effect, uint16_t strength)
{
	if (port >= unsigned(kPorts))
		return false;
	rumble_[port][effect == RETRO_RUMBLE_STRONG ? 0 : 1] = strength;
	return pads_[port] != nullptr;
}

void Input::apply_rumble(bool active)
{
	const bool enabled = settings_->get_bool("Input-Scarab", "Rumble");
	const double scale = std::clamp(settings_->get_float("Input-Scarab", "RumbleStrength"), 0.0, 100.0) / 100.0;
	for (int port = 0; port < kPorts; port++)
	{
		SDL_GameController *pad = pads_[size_t(port)];
		if (!pad)
			continue;
		const auto &r = rumble_[size_t(port)];
		const Uint16 low = active && enabled ? Uint16(r[0] * scale) : 0;
		const Uint16 high = active && enabled ? Uint16(r[1] * scale) : 0;
		auto &motor = motors_[size_t(port)];
		const Uint32 now = SDL_GetTicks();
		// Stop once on menu entry. Avoid synchronous driver calls on every idle frame.
		if (low == motor.low && high == motor.high && ((!low && !high) || now - motor.sent < 125))
			continue;
		SDL_GameControllerRumble(pad, low, high, low || high ? 250 : 0);
		motor = {low, high, now};
	}
}

void Input::event(const SDL_Event &e, bool menu_open, Hotkeys &hot, MenuKeys &menu)
{
	switch (e.type)
	{
	case SDL_QUIT:
		hot.quit = true;
		break;
	case SDL_CONTROLLERDEVICEADDED:
		open_pad(e.cdevice.which);
		break;
	case SDL_CONTROLLERDEVICEREMOVED:
		close_pad(e.cdevice.which);
		break;
	case SDL_CONTROLLERBUTTONDOWN:
	{
		const auto b = SDL_GameControllerButton(e.cbutton.button);
		if (b == SDL_CONTROLLER_BUTTON_GUIDE)
		{
			hot.menu = true;
			break;
		}
		if (!menu_open)
			break;
		if (const char *name = SDL_GameControllerGetStringForButton(b))
			menu.pad_control = name;
		switch (b)
		{
		case SDL_CONTROLLER_BUTTON_DPAD_UP: menu.up = true; break;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN: menu.down = true; break;
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT: menu.left = true; break;
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: menu.right = true; break;
		case SDL_CONTROLLER_BUTTON_A: menu.accept = true; break;
		case SDL_CONTROLLER_BUTTON_B: menu.cancel = true; break;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: menu.page_prev = true; break;
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: menu.page_next = true; break;
		default: break;
		}
		break;
	}
	case SDL_CONTROLLERAXISMOTION:
	{
		if (!menu_open)
			break;
		const int v = e.caxis.value;
		if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT && v > 16000)
			menu.pad_control = "lefttrigger";
		if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT && v > 16000)
			menu.pad_control = "righttrigger";
		// The left stick also navigates (an edge when it crosses half way).
		auto edge = [&](int which, bool now, bool &out) {
			if (now && !menu_axis_[which])
				out = true;
			menu_axis_[which] = now;
		};
		if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY)
		{
			edge(0, v < -16000, menu.up);
			edge(1, v > 16000, menu.down);
		}
		if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX)
		{
			edge(2, v < -16000, menu.left);
			edge(3, v > 16000, menu.right);
		}
		break;
	}
	case SDL_KEYDOWN:
	{
		const SDL_Keycode k = e.key.keysym.sym;
		if (k == SDLK_ESCAPE && e.key.repeat)
			break;
		if (k == SDLK_ESCAPE && !menu_open)
		{
			hot.menu = true;
			break;
		}
		if (k == SDLK_F11 || (k == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)))
		{
			hot.fullscreen = true;
			break;
		}
		if (!menu_open)
		{
			if (e.key.repeat)
				break;
			if (k == SDLK_F5) hot.save_state = true;
			if (k == SDLK_F7) hot.load_state = true;
			if (k == SDLK_F6) hot.next_slot = true;
			if (k == SDLK_F12) hot.screenshot = true;
			if (k == SDLK_p || k == SDLK_PAUSE) hot.pause = true;
			break;
		}
		menu.key = int(k);
		switch (k)
		{
		case SDLK_UP: menu.up = true; break;
		case SDLK_DOWN: menu.down = true; break;
		case SDLK_LEFT: menu.left = true; break;
		case SDLK_RIGHT: menu.right = true; break;
		case SDLK_RETURN:
		case SDLK_KP_ENTER:
		case SDLK_SPACE: menu.accept = true; break;
		case SDLK_ESCAPE: menu.cancel = true; break;
		case SDLK_PAGEUP: menu.page_prev = true; break;
		case SDLK_PAGEDOWN: menu.page_next = true; break;
		case SDLK_BACKSPACE: menu.backspace = true; break;
		default: break;
		}
		break;
	}
	case SDL_TEXTINPUT:
		if (menu_open)
			menu.text += e.text.text;
		break;
	case SDL_MOUSEMOTION:
		menu.mouse_valid = true;
		menu.mouse_x = float(e.motion.x);
		menu.mouse_y = float(e.motion.y);
		break;
	case SDL_MOUSEBUTTONDOWN:
	case SDL_MOUSEBUTTONUP:
		if (e.button.button == SDL_BUTTON_LEFT)
		{
			menu.mouse_valid = true;
			menu.mouse_x = float(e.button.x);
			menu.mouse_y = float(e.button.y);
			menu.mouse_down = e.type == SDL_MOUSEBUTTONDOWN;
		}
		break;
	case SDL_MOUSEWHEEL:
		menu.wheel += float(e.wheel.y);
		break;
	default:
		break;
	}
}

void Input::update(Hotkeys &hot)
{
	// Select + Start held for a second opens the menu, for controllers without a Guide
	// button. (A quick Select + Start still reaches the game: some use it to reset.)
	bool held = false;
	for (int port = 0; port < kPorts; port++)
	{
		SDL_GameController *pad = pads_[size_t(port)];
		if (pad && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK) &&
		    SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START))
			held = true;
	}
	const Uint32 now = SDL_GetTicks();
	if (!held)
	{
		combo_since_ = 0;
		combo_fired_ = false;
	}
	else if (!combo_since_)
		combo_since_ = now;
	else if (!combo_fired_ && now - combo_since_ >= 1000)
	{
		hot.menu = true;
		combo_fired_ = true;
	}
	// Fast-forward while Tab is held.
	fast_forward_ = key_down(SDL_SCANCODE_TAB);
}
} // namespace scarab

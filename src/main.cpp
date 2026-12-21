// Scarab: PlayStation emulator front end for Beetle PSX HW.
//
//   scarab [options] <game.cue|.chd|.pbp|.m3u|.ccd|.toc|.exe>
//
// Options:
//   --fullscreen / --windowed   override the saved full-screen setting for this run
//   --config-dir DIR        settings, saves and screenshots (default: %APPDATA%\Scarab)
//   --core FILE             the libretro core (default: scarab-core.dll beside the exe)
// Launcher conventions (Arcadia):
//   -config_path DIR        same as --config-dir
//   -logs_path DIR          write scarab.log (previous run kept as scarab.prev.log)
//                           and last-session.json there
//   --verbose               more detail in the log
// Settings:
//   --list-settings         print every setting (Scarab's and the core's) as Arcadia's
//                           settings catalogue (JSON) and exit
// Automated testing:
//   --headless              no visible window and no sound; frames run unpaced
//   --frames N              stop after N frames
//   --dump DIR              save frames as PNG to DIR
//   --dump-every N          save every Nth frame (default 60)
//   --input f:BUTTONS:len,...  press buttons on port 1 at frame f for len frames
//                           (X O S T = Cross Circle Square Triangle, st = Start,
//                            se = Select, u d l r = D-pad, l1 r1 l2 r2; joined by +)
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.

#include <SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

#include "arcadia_tv.h"
#include "audio.h"
#include "power-on.h"
#include "core.h"
#include "input.h"
#include "log.h"
#include "menu.h"
#include "session.h"
#include "settings.h"
#include "version.h"
#include "video.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "private_tv/sdl_tv.h"
namespace fs = std::filesystem;
using namespace scarab;

namespace
{
std::string u8(const fs::path &p)
{
	const auto s = p.u8string();
	return std::string(s.begin(), s.end());
}

fs::path exe_dir()
{
#ifdef _WIN32
	wchar_t buf[MAX_PATH];
	GetModuleFileNameW(nullptr, buf, MAX_PATH);
	return fs::path(buf).parent_path();
#else
	std::error_code ec;
	const auto p = fs::read_symlink("/proc/self/exe", ec);
	return ec ? fs::current_path() : p.parent_path();
#endif
}

fs::path default_config_dir()
{
#ifdef _WIN32
	wchar_t *appdata = nullptr;
	if (SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata) == S_OK)
	{
		fs::path p = fs::path(appdata) / "Scarab";
		CoTaskMemFree(appdata);
		return p;
	}
	return exe_dir() / "user";
#else
	const char *home = std::getenv("HOME");
	return home ? fs::path(home) / ".config" / "scarab" : exe_dir() / "user";
#endif
}

fs::path default_core()
{
#ifdef _WIN32
	return exe_dir() / "scarab-core.dll";
#else
	return exe_dir() / "scarab-core.so";
#endif
}

std::string timestamp()
{
	const std::time_t t = std::time(nullptr);
	std::tm tm{};
#ifdef _WIN32
	localtime_s(&tm, &t);
#else
	localtime_r(&t, &tm);
#endif
	char buf[32];
	std::strftime(buf, sizeof(buf), "%Y%m%d-%H%M%S", &tm);
	return buf;
}

bool write_png(const fs::path &file, const std::vector<uint8_t> &rgb, int w, int h)
{
	int len = 0;
	unsigned char *png = stbi_write_png_to_mem(rgb.data(), w * 3, w, h, 3, &len);
	if (!png)
		return false;
	std::ofstream f(file, std::ios::binary | std::ios::trunc);
	f.write(reinterpret_cast<const char *>(png), len);
	STBIW_FREE(png);
	return bool(f);
}

bool read_file(const fs::path &file, std::vector<uint8_t> &out)
{
	std::ifstream f(file, std::ios::binary);
	if (!f)
		return false;
	out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
	return true;
}

bool write_file(const fs::path &file, const void *data, size_t size)
{
	std::error_code ec;
	fs::create_directories(file.parent_path(), ec);
	const fs::path tmp = fs::path(file.native() + fs::path(".new").native());
	{
		std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
		if (!f)
			return false;
		f.write(static_cast<const char *>(data), std::streamsize(size));
		if (!f)
			return false;
	}
	fs::rename(tmp, file, ec);
	if (ec)
	{
		fs::remove(file, ec);
		fs::rename(tmp, file, ec);
	}
	return !ec;
}

// ----- settings Scarab defines -----

void define_settings(Settings &s)
{
	auto add = [&](const char *section, const char *key, Kind kind, const char *fallback, const char *label,
	               const char *page, const char *help = "", bool live = true) -> Setting & {
		Setting d;
		d.section = section;
		d.key = key;
		d.kind = kind;
		d.fallback = fallback;
		d.label = label;
		d.page = page;
		d.help = help;
		d.live = live;
		return s.define(d);
	};
	auto range = [&](const char *section, const char *key, Kind kind, const char *fallback, const char *label,
	                 const char *page, double mn, double mx, double step, const char *help = "") {
		Setting d;
		d.section = section;
		d.key = key;
		d.kind = kind;
		d.fallback = fallback;
		d.label = label;
		d.page = page;
		d.control = Control::Range;
		d.min = mn;
		d.max = mx;
		d.step = step;
		d.help = help;
		s.define(d);
	};
	auto choice = [&](const char *section, const char *key, const char *fallback, const char *label, const char *page,
	                  Choices choices, const char *help = "", bool live = true) {
		Setting d;
		d.section = section;
		d.key = key;
		d.kind = Kind::Choice;
		d.fallback = fallback;
		d.label = label;
		d.page = page;
		d.choices = std::move(choices);
		d.help = help;
		d.live = live;
		s.define(d);
	};
	// Video
	add("Video-Scarab", "Fullscreen", Kind::Bool, "false", "Start in full screen", "Display",
	    "Open games in full screen. F11 or Alt + Enter switches while playing.", false);
	range("Video-Scarab", "WindowWidth", Kind::Int, "960", "Window width", "Display", 320, 7680, 40,
	      "The window's size when it opens.");
	range("Video-Scarab", "WindowHeight", Kind::Int, "720", "Window height", "Display", 240, 4320, 30,
	      "The window's size when it opens.");
	s.find("Video-Scarab", "WindowWidth")->live = false;
	s.find("Video-Scarab", "WindowHeight")->live = false;
	add("Video-Scarab", "VSync", Kind::Bool, "true", "Vertical sync", "Display",
	    "Wait for the display between frames: no tearing. When the display's refresh rate is close to the "
	    "PlayStation's, Scarab follows the display and adjusts the sound to match.");
	add("Video-Scarab", "Smooth", Kind::Bool, "true", "Smooth scaling", "Display",
	    "Filter the picture when it is scaled to the window. Off: sharp pixels.");
	add("Video-Scarab", "Stretch", Kind::Bool, "false", "Stretch to the window", "Display",
	    "Fill the window, ignoring the picture's aspect ratio.");
	// Audio
	range("Audio-Scarab", "Volume", Kind::Int, "80", "Volume", "Audio", 0, 100, 5);
	add("Audio-Scarab", "Mute", Kind::Bool, "false", "Muted", "Audio");
	range("Audio-Scarab", "Latency", Kind::Int, "64", "Sound latency (ms)", "Audio", 32, 256, 8,
	      "How much sound is buffered. Lower is more responsive; raise it if the sound crackles.");
	s.find("Audio-Scarab", "Latency")->live = false;
	// Controllers
	const Choices ports = {{"dualshock", "DualShock"},
	                       {"pad", "PlayStation Controller (digital)"},
	                       {"analog", "Analog Controller (dual analog)"},
	                       {"joystick", "Analog Joystick"},
	                       {"none", "Disconnected"}};
	choice("Input-Scarab", "Port1", "dualshock", "Port 1", "Controllers", ports,
	       "The controller plugged into port 1. DualShock works for nearly every game.");
	choice("Input-Scarab", "Port2", "dualshock", "Port 2", "Controllers", ports,
	       "The controller plugged into port 2.");
	range("Input-Scarab", "Deadzone", Kind::Float, "0.15", "Stick deadzone", "Controllers", 0, 0.5, 0.05);
	add("Input-Scarab", "StickAsDpad", Kind::Bool, "true", "Left stick works the D-pad (digital controller)",
	    "Controllers");
	add("Input-Scarab", "Rumble", Kind::Bool, "true", "Rumble", "Controllers");
	range("Input-Scarab", "RumbleStrength", Kind::Int, "100", "Rumble strength (%)", "Controllers", 0, 100, 10);
	for (int port = 1; port <= 2; port++)
	{
		const std::string section = "Input-Scarab-Port" + std::to_string(port);
		const std::string page = "Port " + std::to_string(port) + " buttons";
		for (const auto &b : bindings())
		{
			Setting d;
			d.section = section;
			d.key = b.key;
			d.kind = Kind::String;
			d.fallback = b.fallback;
			d.label = b.label;
			d.page = page;
			d.control = Control::PadButton;
			d.help = "The controller button for the PlayStation's " + std::string(b.label) +
			         ". Choose it, then press the button. Guide (Xbox) or Esc opens this menu.";
			s.define(d);
		}
	}
	// Bookkeeping
	{
		// Bookkeeping, not shown: the slot Save state uses (F6 moves to the next one).
		Setting d;
		d.section = "Scarab";
		d.key = "StateSlot";
		d.kind = Kind::Int;
		d.fallback = "0";
		d.control = Control::Range;
		d.min = 0;
		d.max = 9;
		d.visible = false;
		s.define(d);
	}
}

// ----- scripted input for tests -----

struct Script
{
	unsigned frame, length;
	uint16_t buttons;
};

std::vector<Script> parse_script(const std::string &text)
{
	std::vector<Script> out;
	size_t a = 0;
	while (a < text.size())
	{
		size_t b = text.find(',', a);
		if (b == std::string::npos)
			b = text.size();
		const std::string item = text.substr(a, b - a);
		const auto c1 = item.find(':'), c2 = item.rfind(':');
		if (c1 != std::string::npos && c2 != c1)
		{
			Script s{unsigned(std::atoi(item.substr(0, c1).c_str())), unsigned(std::atoi(item.substr(c2 + 1).c_str())), 0};
			std::string names = item.substr(c1 + 1, c2 - c1 - 1);
			size_t p = 0;
			while (p <= names.size())
			{
				size_t q = names.find('+', p);
				if (q == std::string::npos)
					q = names.size();
				const std::string n = names.substr(p, q - p);
				const struct
				{
					const char *name;
					unsigned id;
				} map[] = {{"X", RETRO_DEVICE_ID_JOYPAD_B}, {"O", RETRO_DEVICE_ID_JOYPAD_A}, {"S", RETRO_DEVICE_ID_JOYPAD_Y},
				           {"T", RETRO_DEVICE_ID_JOYPAD_X}, {"st", RETRO_DEVICE_ID_JOYPAD_START},
				           {"se", RETRO_DEVICE_ID_JOYPAD_SELECT}, {"u", RETRO_DEVICE_ID_JOYPAD_UP},
				           {"d", RETRO_DEVICE_ID_JOYPAD_DOWN}, {"l", RETRO_DEVICE_ID_JOYPAD_LEFT},
				           {"r", RETRO_DEVICE_ID_JOYPAD_RIGHT}, {"l1", RETRO_DEVICE_ID_JOYPAD_L},
				           {"r1", RETRO_DEVICE_ID_JOYPAD_R}, {"l2", RETRO_DEVICE_ID_JOYPAD_L2},
				           {"r2", RETRO_DEVICE_ID_JOYPAD_R2}};
				for (const auto &m : map)
					if (n == m.name)
						s.buttons = uint16_t(s.buttons | (1u << m.id));
				p = q + 1;
			}
			out.push_back(s);
		}
		a = b + 1;
	}
	return out;
}

void usage()
{
	std::fprintf(stderr, "usage: scarab [--fullscreen|--windowed] [--config-dir DIR] [-logs_path DIR] [--core FILE] "
	                     "[--list-settings] [--headless --frames N --dump DIR --dump-every N --input f:BTN:len,...] "
	                     "game\n");
}
} // namespace

int main(int argc, char **argv)
{
	// SDL2 frees each original UTF-8 argument after SDL_main returns.
	// Compact a private pointer list so no SDL allocation is freed twice.
	std::vector<char *> arguments(argv, argv + argc);
	arguments.push_back(nullptr);
	argv = arguments.data();
	power_on_args(&argc, argv);
	fs::path config_dir, logs_dir, game, core_file, dump_dir;
	bool arcadia = false, headless = false, list_options = false;
	int force_fullscreen = -1;
	unsigned max_frames = 0, dump_every = 60;
	std::vector<Script> script;
	for (int i = 1; i < argc; i++)
	{
		const std::string a = argv[i];
		auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
		if (a == "--config-dir")
			config_dir = fs::u8path(next());
		else if (a == "-config_path")
		{
			config_dir = fs::u8path(next());
			arcadia = true;
		}
		else if (a == "-logs_path")
		{
			logs_dir = fs::u8path(next());
			arcadia = true;
		}
		else if (a == "--core")
			core_file = fs::u8path(next());
		else if (a == "--verbose")
			g_verbose = true;
		else if (a == "--fullscreen")
			force_fullscreen = 1;
		else if (a == "--windowed")
			force_fullscreen = 0;
		else if (a == "--headless")
			headless = true;
		else if (a == "--frames")
			max_frames = unsigned(std::atoi(next().c_str()));
		else if (a == "--dump")
			dump_dir = fs::u8path(next());
		else if (a == "--dump-every")
			dump_every = std::max(1u, unsigned(std::atoi(next().c_str())));
		else if (a == "--input")
			script = parse_script(next());
		else if (a == "--list-settings" || a == "--list-options")
			list_options = true;
		else if (a == "-h" || a == "--help")
		{
			usage();
			return 0;
		}
		else if (!a.empty() && a[0] == '-' && a.size() > 1)
		{
			std::fprintf(stderr, "unknown option %s\n", a.c_str());
			usage();
			return 2;
		}
		else
			game = fs::u8path(a);
	}
	if (config_dir.empty())
		config_dir = default_config_dir();
	if (core_file.empty())
		core_file = default_core();

	// Session and log.
	const fs::path log_dir = logs_dir.empty() ? config_dir : logs_dir;
	if (!list_options)
	{
		const fs::path log_file = session::start(log_dir);
		if (!log_file.empty())
			log_open(log_file);
	}
	logf("Scarab %s (%s)", SCARAB_VERSION, SCARAB_COMMIT);

	// Folders.
	const fs::path saves = config_dir / "saves", states = config_dir / "states", shots = config_dir / "screenshots",
	               system = config_dir / "system";
	std::error_code ec;
	for (const auto &d : {config_dir, saves, states, shots, system})
		fs::create_directories(d, ec);

	// Settings: the file first, so definitions pick up its values.
	Settings settings;
	const fs::path settings_file = config_dir / "scarab.cfg";
	if (headless) power_on_cancel();
	settings.load(settings_file);
	define_settings(settings);

	// The core.
	Core &core = Core::get();
	std::string error;
	if (!core.load_library(core_file, error))
	{
		logf("Could not start the emulator core: %s", error.c_str());
		session::fail("failed", "the emulator core could not be loaded: " + error);
		return 4;
	}
	core.settings = &settings;
	core.system_dir = u8(system);
	core.save_dir = u8(saves);
	core.init();
	logf("Core: %s %s", core.system_info.library_name, core.system_info.library_version);

	if (list_options)
	{
		std::fputs(settings.catalogue_json().c_str(), stdout);
		core.deinit();
		core.unload_library();
		return 0;
	}
	if (!settings.dirty())
		settings.save(settings_file); // write the defaults, so Arcadia can show them

	if (game.empty())
	{
		usage();
		session::fail("failed", "no game was given");
		return 2;
	}
	if (!fs::is_regular_file(game, ec))
	{
		logf("The game file was not found: %s", u8(game).c_str());
		session::fail("failed", "the game file was not found");
		return 3;
	}
	session::set_game(game);
	const std::string name = u8(game.stem());

#ifdef _WIN32
	// Keep Windows device detection and raw controller messages off the render thread.
	SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
	// A Guide overlay can take focus. Keep our borderless window drawable.
	SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
#endif
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
	SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
	if (!tv_pad::prepare()) return 2;
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0)
	{
		logf("SDL: %s", SDL_GetError());
		session::fail("failed", std::string("could not start SDL: ") + SDL_GetError());
		return 5;
	}
	const fs::path db = exe_dir() / "gamecontrollerdb.txt";
	if (fs::exists(db, ec))
		SDL_GameControllerAddMappingsFromFile(u8(db).c_str());

	// Callbacks the core calls during load already (hardware rendering, input).
	Video video;
	Audio audio;
	bool opening_ready = false;
	std::vector<int16_t> first_audio;
	Input input;
	input.init(settings);
	std::atomic<unsigned> frames{0};
	uint16_t scripted = 0;
	core.frontend.framebuffer = [&] { return video.framebuffer(); };
	core.frontend.proc_address = [](const char *n) {
		return reinterpret_cast<retro_proc_address_t>(SDL_GL_GetProcAddress(n));
	};
	core.frontend.video = [&](const void *data, unsigned w, unsigned h, size_t pitch) {
		video.frame(data, w, h, pitch, int(core.pixel_format), core.hw.bottom_left_origin);
	};
	core.frontend.audio = [&](const int16_t *data, size_t n) {
		if (power_on_active())
		{
			if (n && (opening_ready || std::any_of(data, data + 2*n, [](int16_t s) { return s != 0; })))
			{
				opening_ready = true;
				first_audio.insert(first_audio.end(), data, data + 2*n);
			}
		}
		else if (!headless)
			audio.push(data, n);
	};
	core.frontend.input_poll = [] { SDL_GameControllerUpdate(); };
	core.frontend.input_state = [&](unsigned port, unsigned device, unsigned index, unsigned id) -> int16_t {
		if (power_on_active()) return 0;
		int16_t v = input.state(port, device, index, id);
		if (port == 0 && scripted && (device & RETRO_DEVICE_MASK) == RETRO_DEVICE_JOYPAD)
			v = id == RETRO_DEVICE_ID_JOYPAD_MASK ? int16_t(v | int16_t(scripted)) : int16_t(v | ((scripted >> id) & 1));
		return v;
	};
	core.frontend.rumble = [&](unsigned port, retro_rumble_effect e, uint16_t s) { return input.rumble(port, e, s); };
	core.frontend.fast_forwarding = [&] { return input.fast_forward(); };
	core.frontend.refresh_rate = [&] { return video.window() ? video.refresh_rate() : 60.0f; };
	bool quit = false;
	core.frontend.shutdown = [&] { quit = true; };
	GameMenu menu;
	core.frontend.message = [&](const std::string &m) {
		if (!headless)
			menu.notify(m);
	};
	bool av_changed = false;
	core.frontend.av_info_changed = [&] { av_changed = true; };

	for (unsigned port = 0; port < unsigned(kPorts); port++)
		core.set_controller(port, input.device(int(port)));

	logf("Loading %s", u8(game).c_str());
	if (!core.load_game(game, error))
	{
		logf("Could not start the game: %s", error.c_str());
		session::fail("failed", "the game could not be started: " + error);
		core.deinit();
		core.unload_library();
		SDL_Quit();
		return 3;
	}
	for (unsigned port = 0; port < unsigned(kPorts); port++)
		core.set_controller(port, input.device(int(port)));
	logf("Video: %ux%u (up to %ux%u), %.3f fps; sound %.0f Hz; %s", core.av.geometry.base_width,
	     core.av.geometry.base_height, core.av.geometry.max_width, core.av.geometry.max_height, core.av.timing.fps,
	     core.av.timing.sample_rate, core.hw_requested ? "hardware rendering (OpenGL)" : "software rendering");

	// Window and graphics.
	VideoConfig vc;
	vc.width = settings.get_int("Video-Scarab", "WindowWidth");
	vc.height = settings.get_int("Video-Scarab", "WindowHeight");
	vc.fullscreen = arcadia_tv::active() || (force_fullscreen >= 0 ? force_fullscreen == 1 : settings.get_bool("Video-Scarab", "Fullscreen"));
	vc.vsync = settings.get_bool("Video-Scarab", "VSync") && !headless;
	vc.smooth = settings.get_bool("Video-Scarab", "Smooth");
	vc.stretch = settings.get_bool("Video-Scarab", "Stretch");
	vc.hidden = headless;
	vc.title = name + " - Scarab";
	if (core.hw_requested)
	{
		vc.gl_major = int(core.hw.version_major ? core.hw.version_major : 3);
		vc.gl_minor = int(core.hw.version_major ? core.hw.version_minor : 3);
	}
	if (!video.open(vc, error))
	{
		logf("Graphics: %s", error.c_str());
		session::fail("failed", "graphics could not start: " + error);
		core.unload_game();
		core.deinit();
		core.unload_library();
		SDL_Quit();
		return 5;
	}
	if (core.hw_requested)
	{
		video.ensure_framebuffer(core.av.geometry.max_width, core.av.geometry.max_height, core.hw.depth,
		                         core.hw.stencil);
		core.context_reset();
	}
	if (!headless && audio.open(core.av.timing.sample_rate, settings.get_int("Audio-Scarab", "Latency")))
	{
		audio.set_volume(float(settings.get_int("Audio-Scarab", "Volume")) / 100.0f);
		audio.set_muted(settings.get_bool("Audio-Scarab", "Mute"));
	}

	// Memory card 1 is the core's save RAM: <game>.srm.
	const fs::path card = saves / fs::u8path(name + ".srm");
	std::vector<uint8_t> card_written;
	if (core.save_ram() && core.save_ram_size())
	{
		std::vector<uint8_t> data;
		if (read_file(card, data) && !data.empty())
		{
			std::memcpy(core.save_ram(), data.data(), std::min(data.size(), core.save_ram_size()));
			logf("Memory card 1: %s", u8(card).c_str());
		}
		card_written.assign(static_cast<uint8_t *>(core.save_ram()),
		                    static_cast<uint8_t *>(core.save_ram()) + core.save_ram_size());
	}
	auto save_card = [&](bool log) {
		if (!core.save_ram() || !core.save_ram_size())
			return;
		const uint8_t *ram = static_cast<const uint8_t *>(core.save_ram());
		if (card_written.size() == core.save_ram_size() &&
		    std::memcmp(card_written.data(), ram, card_written.size()) == 0)
			return; // unchanged since it was loaded or written
		if (write_file(card, ram, core.save_ram_size()))
		{
			card_written.assign(ram, ram + core.save_ram_size());
			if (log)
				logf("Memory card 1 saved");
		}
		else
			logf("Could not write memory card 1 to %s", u8(card).c_str());
	};

	// Menu.
	if (!headless)
		menu.init(u8(exe_dir() / "data" / "fonts"),
		          [&](const unsigned char *rgba, int w, int h) { return video.create_texture(rgba, w, h); },
		          [&](uintptr_t t) { video.destroy_texture(t); });
	menu.set_saves({saves, states, name});
	menu.set_settings(&settings, [&](const Setting &s) {
		if (s.core)
			core.options_changed();
		else if (s.section == "Video-Scarab")
		{
			video.set_vsync(settings.get_bool("Video-Scarab", "VSync"));
			video.set_smooth(settings.get_bool("Video-Scarab", "Smooth"));
			video.set_stretch(settings.get_bool("Video-Scarab", "Stretch"));
		}
		else if (s.section == "Input-Scarab" && (s.key == "Port1" || s.key == "Port2"))
		{
			// Plugged in straight away, as on the console.
			const int port = s.key == "Port1" ? 0 : 1;
			core.set_controller(unsigned(port), input.device(port));
			logf("Port %d: %s", port + 1, s.value.c_str());
		}
		else if (s.section == "Audio-Scarab")
		{
			audio.set_volume(float(settings.get_int("Audio-Scarab", "Volume")) / 100.0f);
			audio.set_muted(settings.get_bool("Audio-Scarab", "Mute"));
		}
	});
	auto slot = [&] { return std::clamp(settings.get_int("Scarab", "StateSlot"), 0, 9); };
	auto state_file = [&](int s) { return states / fs::u8path(name + ".state" + std::to_string(s)); };

	auto save_state = [&](int s) {
		std::vector<uint8_t> data;
		if (!core.serialize(data) || !write_file(state_file(s), data.data(), data.size()))
		{
			menu.notify("Could not save the state");
			logf("Could not save state %d", s);
			return false;
		}
		logf("Saved state %d", s);
		menu.notify("State saved to slot " + std::to_string(s));
		return true;
	};
	auto load_state = [&](int s) {
		std::vector<uint8_t> data;
		if (!read_file(state_file(s), data))
		{
			menu.notify("Slot " + std::to_string(s) + " is empty");
			return;
		}
		if (!core.unserialize(data))
		{
			menu.notify("That state could not be loaded");
			logf("Could not load state %d", s);
			return;
		}
		logf("Loaded state %d", s);
		menu.notify("State loaded from slot " + std::to_string(s));
	};
	auto screenshot = [&] {
		std::vector<uint8_t> rgb;
		int w = 0, h = 0;
		const fs::path file = shots / fs::u8path(name + "-" + timestamp() + ".png");
		if (video.read_frame(rgb, w, h) && write_png(file, rgb, w, h))
		{
			logf("Screenshot: %s", u8(file).c_str());
			menu.notify("Screenshot saved");
		}
		else
			menu.notify("Could not save the screenshot");
	};

	// The freeze detector.
	std::atomic<bool> idle{false};
	if (!headless)
		watchdog::start({[&] { return frames.load(); }, [&] { return idle.load(); },
		                 [&] { return core.describe() + "; " + input.describe(); }});

	// ----- main loop -----
	using clock = std::chrono::steady_clock;
	auto last = clock::now();
	auto last_card_check = clock::now();
	double owed = 0.0; // frames due, when following a timer
	bool paused = false;
	float ui_scale = 1.0f;
	{
		float dpi = 0;
		if (!headless && SDL_GetDisplayDPI(SDL_GetWindowDisplayIndex(video.window()), &dpi, nullptr, nullptr) == 0 &&
		    dpi > 0)
			ui_scale = std::max(1.0f, dpi / 96.0f);
	}
	while (!quit)
	{
		const auto poll_start = clock::now();
		bool guide = false;
		Uint32 guide_delay = 0;
		Hotkeys hot;
		MenuKeys keys;
		SDL_Event e;
		while (SDL_PollEvent(&e))
		{
			if (tv_pad::reject(e)) continue;
			if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE)
				hot.quit = true;
			if (power_on_active() && e.type != SDL_QUIT && e.type != SDL_CONTROLLERDEVICEADDED &&
			    e.type != SDL_CONTROLLERDEVICEREMOVED) continue;
			if (e.type == SDL_CONTROLLERBUTTONDOWN && e.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE)
			{
				guide = true;
				guide_delay = SDL_GetTicks() - e.cbutton.timestamp;
			}
			input.event(e, menu.is_open(), hot, keys);
		}
		if (!power_on_active()) input.update(hot);
		const auto polled = clock::now();
		if (hot.quit)
			break;
		if (hot.fullscreen)
			video.set_fullscreen(!video.fullscreen());

		if (!headless && arcadia_tv::take_pause(!power_on_active()))
		{
			if (!menu.is_open())
				menu.open();
		}
		else if (hot.menu && !headless)
		{
			if (menu.is_open())
				keys.cancel = true;
			else
				menu.open();
		}
		const bool menu_open = menu.is_open();
		input.set_suspended(menu_open);
		if (menu.wants_text())
			SDL_StartTextInput();
		else
			SDL_StopTextInput();
		if (!menu_open)
		{
			if (hot.pause)
			{
				paused = !paused;
				menu.notify(paused ? "Paused" : "Resumed");
			}
			if (hot.next_slot)
			{
				settings.set("Scarab", "StateSlot", std::to_string((slot() + 1) % 10));
				menu.notify("Save state slot " + std::to_string(slot()));
			}
			if (hot.save_state)
				save_state(slot());
			if (hot.load_state)
				load_state(slot());
			if (hot.screenshot)
				screenshot();
		}

		const auto now = clock::now();
		const float dt = std::chrono::duration<float>(now - last).count();
		last = now;

		// The menu, or a toast.
		int dw = 0, dh = 0;
		if (!headless)
			video.drawable_size(dw, dh);
		if (!headless && (menu_open || menu.showing_toast()))
		{
			MenuState ms;
			ms.slot = slot();
			ms.launched_by_arcadia = arcadia;
			ms.ui_scale = ui_scale;
			for (const auto &d : core.discs())
				ms.discs.push_back(d.label);
			ms.disc = int(core.disc_index());
			switch (menu.update(keys, ms, unsigned(std::max(dw, 1)), unsigned(std::max(dh, 1)), dt))
			{
			case MenuAction::Resume:
				menu.close();
				break;
			case MenuAction::SaveState:
				if (save_state(slot())) menu.close();
				break;
			case MenuAction::LoadState:
				settings.set("Scarab", "StateSlot", std::to_string(menu.chosen_slot()));
				menu.close();
				load_state(menu.chosen_slot());
				break;
			case MenuAction::ChangeDisc:
				menu.close();
				if (core.change_disc(unsigned(menu.chosen_disc())))
				{
					logf("Disc %d inserted", menu.chosen_disc() + 1);
					menu.notify("Disc " + std::to_string(menu.chosen_disc() + 1) + " inserted");
				}
				else
					menu.notify("The disc could not be changed");
				break;
			case MenuAction::Screenshot:
				menu.close();
				screenshot();
				break;
			case MenuAction::Restart:
				menu.close();
				core.reset();
				logf("Game restarted");
				break;
			case MenuAction::Quit:
				quit = true;
				break;
			case MenuAction::None:
				break;
			}
			if (!menu.is_open() && settings.dirty())
			{
				settings.save(settings_file);
				settings.mark_saved();
			}
		}

		const bool opening = power_on_active() && power_on_tick(settings.get_bool("Audio-Scarab", "Mute") ? 0 :
		                                  settings.get_int("Audio-Scarab", "Volume"));
		const bool running = !menu.is_open() && !paused && !(opening && opening_ready);
		if (!opening && !first_audio.empty())
		{
			audio.push(first_audio.data(), first_audio.size() / 2);
			first_audio.clear();
		}
		idle = !running || video.minimized();
		const auto laid_out = clock::now();
		if (audio.active())
			audio.pause(!running);
		const auto audio_done = clock::now();
		input.apply_rumble(running);
		const auto input_done = clock::now();

		if (av_changed)
		{
			av_changed = false;
			if (core.hw_requested)
				video.ensure_framebuffer(core.av.geometry.max_width, core.av.geometry.max_height, core.hw.depth,
				                         core.hw.stencil);
			audio.set_core_rate(core.av.timing.sample_rate);
		}

		// How many frames to run: unpaced in tests; one per display refresh when the
		// display runs at the PlayStation's rate (the sound is adjusted to match);
		// otherwise as many as a timer says are due.
		int to_run = 0;
		if (running)
		{
			const double fps = core.av.timing.fps > 1 ? core.av.timing.fps : 60.0;
			const bool follow_display =
			    !headless && settings.get_bool("Video-Scarab", "VSync") && std::fabs(video.refresh_rate() - fps) / fps < 0.02;
			if (headless || follow_display)
			{
				to_run = 1;
				owed = 0;
			}
			else
			{
				owed = std::min(owed + double(dt) * fps, 4.0);
				to_run = int(owed);
				owed -= to_run;
			}
			if (input.fast_forward())
				to_run = std::max(to_run, 1) * 4;
			core.fast_forward = input.fast_forward();
		}
		for (int i = 0; i < to_run && !quit; i++)
		{
			if (!script.empty())
			{
				scripted = 0;
				const unsigned f = frames.load();
				for (const auto &s : script)
					if (f >= s.frame && f < s.frame + s.length)
						scripted = uint16_t(scripted | s.buttons);
			}
			core.run();
			const unsigned f = ++frames;
			if (opening)
			{
				std::vector<uint8_t> rgb;
				int w = 0, h = 0;
				if (video.read_frame(rgb, w, h) && std::any_of(rgb.begin(), rgb.end(), [](uint8_t c) { return c > 3; }))
					opening_ready = true;
				if (opening_ready) { logf("Power On held at guest frame %u", f); break; }
			}
			if (!dump_dir.empty() && f % dump_every == 0)
			{
				std::vector<uint8_t> rgb;
				int w = 0, h = 0;
				fs::create_directories(dump_dir, ec);
				char file[32];
				std::snprintf(file, sizeof(file), "frame%06u.png", f);
				if (video.read_frame(rgb, w, h))
					write_png(dump_dir / file, rgb, w, h);
			}
			if (max_frames && f >= max_frames)
				quit = true;
		}

		const float aspect = core.av.geometry.aspect_ratio > 0
		                         ? core.av.geometry.aspect_ratio
		                         : float(core.av.geometry.base_width) / float(std::max(1u, core.av.geometry.base_height));
		video.present(aspect, headless ? nullptr : menu.draw_data(), menu.veil());
		if (menu_open || hot.menu)
		{
			// The core is intentionally paused here, so the frame watchdog cannot detect a stalled menu.
			const auto presented = clock::now();
			if (hot.menu || presented - poll_start >= std::chrono::milliseconds(250))
			{
				auto ms = [](clock::duration t) { return std::chrono::duration<double, std::milli>(t).count(); };
				logf("Menu %s (%s): Guide queue %u ms, events %.1f ms, UI %.1f ms, audio %.1f ms, "
				     "rumble %.1f ms, frame %.1f ms, focus %d, minimized %d",
				     menu.is_open() ? "open" : "closed", guide ? "Guide" : hot.menu ? "shortcut" : "navigation",
				     unsigned(guide_delay), ms(polled - poll_start), ms(laid_out - polled), ms(audio_done - laid_out),
				     ms(input_done - audio_done),
				     ms(presented - input_done), SDL_GetKeyboardFocus() == video.window(), video.minimized());
			}
		}
		// Without vsync, or when the display didn't wait (minimised), don't spin.
		if (!headless && (to_run == 0 || video.minimized()))
			SDL_Delay(1);

		if (now - last_card_check > std::chrono::seconds(5))
		{
			last_card_check = now;
			save_card(true);
		}
		if (core.shutdown_requested)
			quit = true;
	}

	// ----- shut down -----
	watchdog::stop();
	logf("Stopping after %u frames", frames.load());
	save_card(true);
	if (settings.dirty())
		settings.save(settings_file);
	input.shutdown();
	power_on_cancel();
	audio.close();
	core.unload_game();
	core.context_destroy();
	core.deinit();
	video.close();
	core.unload_library();
	SDL_Quit();
	session::finish();
	log_flush_repeats();
	log_close();
	return 0;
}

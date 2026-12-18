// See core.h.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#include "core.h"
#include "log.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

namespace scarab
{
namespace
{
// ----- C callbacks -----
bool cb_environment(unsigned cmd, void *data)
{
	return Core::get().environment(cmd, data);
}

void cb_video(const void *data, unsigned width, unsigned height, size_t pitch)
{
	if (Core::get().frontend.video)
		Core::get().frontend.video(data, width, height, pitch);
}

void cb_audio_sample(int16_t left, int16_t right)
{
	const int16_t frame[2] = {left, right};
	if (Core::get().frontend.audio)
		Core::get().frontend.audio(frame, 1);
}

size_t cb_audio_batch(const int16_t *data, size_t frames)
{
	if (Core::get().frontend.audio)
		Core::get().frontend.audio(data, frames);
	return frames;
}

void cb_input_poll()
{
	if (Core::get().frontend.input_poll)
		Core::get().frontend.input_poll();
}

int16_t cb_input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
	return Core::get().frontend.input_state ? Core::get().frontend.input_state(port, device, index, id) : 0;
}

bool cb_rumble(unsigned port, retro_rumble_effect effect, uint16_t strength)
{
	return Core::get().frontend.rumble ? Core::get().frontend.rumble(port, effect, strength) : false;
}

uintptr_t cb_framebuffer()
{
	return Core::get().frontend.framebuffer ? Core::get().frontend.framebuffer() : 0;
}

retro_proc_address_t cb_proc_address(const char *name)
{
	return Core::get().frontend.proc_address ? Core::get().frontend.proc_address(name) : nullptr;
}

void cb_log(retro_log_level level, const char *fmt, ...)
{
	char buffer[4096];
	va_list args;
	va_start(args, fmt);
	std::vsnprintf(buffer, sizeof(buffer), fmt, args);
	va_end(args);
	log_from("core", int(level), buffer);
}

retro_time_t cb_time_usec()
{
	using namespace std::chrono;
	return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

uint64_t cb_cpu_features()
{
	return 0;
}

retro_perf_tick_t cb_perf_counter()
{
	return retro_perf_tick_t(cb_time_usec());
}

void cb_perf_noop(retro_perf_counter *)
{
}

void cb_perf_log()
{
}

void *lib_open(const fs::path &file)
{
#ifdef _WIN32
	return reinterpret_cast<void *>(LoadLibraryW(file.c_str()));
#else
	return dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}

void *lib_symbol(void *lib, const char *name)
{
#ifdef _WIN32
	return reinterpret_cast<void *>(GetProcAddress(static_cast<HMODULE>(lib), name));
#else
	return dlsym(lib, name);
#endif
}

void lib_close(void *lib)
{
#ifdef _WIN32
	FreeLibrary(static_cast<HMODULE>(lib));
#else
	dlclose(lib);
#endif
}

std::string lib_error()
{
#ifdef _WIN32
	return "Windows error " + std::to_string(GetLastError());
#else
	const char *e = dlerror();
	return e ? e : "unknown error";
#endif
}

} // namespace

Core &Core::get()
{
	static Core core;
	return core;
}

bool Core::load_library(const fs::path &file, std::string &error)
{
	lib = lib_open(file);
	if (!lib)
	{
		error = "could not load " + file.u8string() + ": " + lib_error();
		return false;
	}
	bool ok = true;
	auto sym = [&](auto &fn, const char *name) {
		fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(lib_symbol(lib, name));
		if (!fn)
		{
			error = std::string("the core has no ") + name;
			ok = false;
		}
	};
	sym(retro_init, "retro_init");
	sym(retro_deinit, "retro_deinit");
	sym(retro_api_version, "retro_api_version");
	sym(retro_get_system_info, "retro_get_system_info");
	sym(retro_get_system_av_info, "retro_get_system_av_info");
	sym(retro_set_environment, "retro_set_environment");
	sym(retro_set_video_refresh, "retro_set_video_refresh");
	sym(retro_set_audio_sample, "retro_set_audio_sample");
	sym(retro_set_audio_sample_batch, "retro_set_audio_sample_batch");
	sym(retro_set_input_poll, "retro_set_input_poll");
	sym(retro_set_input_state, "retro_set_input_state");
	sym(retro_set_controller_port_device, "retro_set_controller_port_device");
	sym(retro_reset, "retro_reset");
	sym(retro_run, "retro_run");
	sym(retro_serialize_size, "retro_serialize_size");
	sym(retro_serialize, "retro_serialize");
	sym(retro_unserialize, "retro_unserialize");
	sym(retro_load_game, "retro_load_game");
	sym(retro_unload_game, "retro_unload_game");
	sym(retro_get_memory_data, "retro_get_memory_data");
	sym(retro_get_memory_size, "retro_get_memory_size");
	if (ok && retro_api_version() != RETRO_API_VERSION)
	{
		error = "the core uses libretro API version " + std::to_string(retro_api_version());
		ok = false;
	}
	if (!ok)
	{
		lib_close(lib);
		lib = nullptr;
	}
	return ok;
}

void Core::unload_library()
{
	if (lib)
		lib_close(lib);
	lib = nullptr;
}

bool Core::init()
{
	retro_set_environment(cb_environment);
	retro_set_video_refresh(cb_video);
	retro_set_audio_sample(cb_audio_sample);
	retro_set_audio_sample_batch(cb_audio_batch);
	retro_set_input_poll(cb_input_poll);
	retro_set_input_state(cb_input_state);
	retro_get_system_info(&system_info);
	retro_init();
	if (settings)
		seen_generation = settings->generation();
	update_option_visibility();
	return true;
}

bool Core::load_game(const fs::path &game, std::string &error)
{
	const auto u8 = game.u8string();
	const std::string path(u8.begin(), u8.end());
	retro_game_info info{};
	info.path = path.c_str();
	std::vector<uint8_t> data;
	if (!system_info.need_fullpath)
	{
		std::FILE *f = nullptr;
#ifdef _WIN32
		f = _wfopen(game.c_str(), L"rb");
#else
		f = std::fopen(game.c_str(), "rb");
#endif
		if (!f)
		{
			error = "could not open the game file";
			return false;
		}
		std::fseek(f, 0, SEEK_END);
		data.resize(size_t(std::ftell(f)));
		std::fseek(f, 0, SEEK_SET);
		if (!data.empty() && std::fread(data.data(), 1, data.size(), f) != data.size())
			data.clear();
		std::fclose(f);
		info.data = data.data();
		info.size = data.size();
	}
	if (!retro_load_game(&info))
	{
		error = "the core could not load the game";
		return false;
	}
	game_loaded = true;
	retro_get_system_av_info(&av);
	return true;
}

void Core::unload_game()
{
	if (game_loaded)
		retro_unload_game();
	game_loaded = false;
}

void Core::deinit()
{
	retro_deinit();
}

void Core::run()
{
	retro_run();
}

void Core::reset()
{
	retro_reset();
}

void Core::context_reset()
{
	if (hw_requested && hw.context_reset)
		hw.context_reset();
}

void Core::context_destroy()
{
	if (hw_requested && hw.context_destroy)
		hw.context_destroy();
}

void Core::set_controller(unsigned port, unsigned device)
{
	retro_set_controller_port_device(port, device);
}

void *Core::save_ram()
{
	return retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
}

size_t Core::save_ram_size()
{
	return retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
}

bool Core::serialize(std::vector<uint8_t> &out)
{
	const size_t size = retro_serialize_size();
	if (!size)
		return false;
	out.resize(size);
	return retro_serialize(out.data(), out.size());
}

bool Core::unserialize(const std::vector<uint8_t> &in)
{
	return !in.empty() && retro_unserialize(in.data(), in.size());
}

std::vector<Disc> Core::discs()
{
	std::vector<Disc> out;
	if (!disk_ext.get_num_images)
		return out;
	const unsigned n = disk_ext.get_num_images();
	for (unsigned i = 0; i < n; i++)
	{
		Disc d;
		char buf[1024] = {};
		if (disk_ext.get_image_label && disk_ext.get_image_label(i, buf, sizeof(buf)) && buf[0])
			d.label = buf;
		buf[0] = 0;
		if (disk_ext.get_image_path && disk_ext.get_image_path(i, buf, sizeof(buf)))
			d.path = buf;
		if (d.label.empty())
		{
			d.label = d.path.empty() ? "Disc " + std::to_string(i + 1) : fs::u8path(d.path).stem().u8string();
		}
		out.push_back(std::move(d));
	}
	return out;
}

unsigned Core::disc_index()
{
	return disk_ext.get_image_index ? disk_ext.get_image_index() : 0;
}

bool Core::change_disc(unsigned index)
{
	if (!disk_ext.set_eject_state || !disk_ext.set_image_index)
		return false;
	if (!disk_ext.set_eject_state(true))
		return false;
	const bool ok = disk_ext.set_image_index(index);
	disk_ext.set_eject_state(false);
	return ok;
}

void Core::options_changed()
{
	update_option_visibility();
}

bool Core::update_option_visibility()
{
	return update_display ? update_display() : false;
}

std::string Core::describe() const
{
	return std::string("core: ") + (system_info.library_name ? system_info.library_name : "?") + " " +
	       (system_info.library_version ? system_info.library_version : "") +
	       (hw_requested ? ", hardware rendering" : ", software rendering");
}

// ----- core options -----

void Core::define_option(const std::string &key, const std::string &label, const std::string &info,
                         const std::string &category, const Choices &values, const std::string &fallback)
{
	if (!settings)
		return;
	Setting s;
	s.section = kCoreSection;
	s.key = key;
	s.label = label;
	s.help = info;
	s.page = category.empty() ? "Emulation" : category;
	s.kind = Kind::Choice;
	s.choices = values;
	s.fallback = fallback.empty() && !values.empty() ? values.front().first : fallback;
	s.core = true;
	s.live = true;
	// Scarab draws with OpenGL; the Vulkan renderer comes later.
	if (key.find("_renderer") != std::string::npos && key.size() > 9 &&
	    key.compare(key.size() - 9, 9, "_renderer") == 0)
	{
		Choices kept;
		for (const auto &v : values)
			if (v.first != "hardware_vk")
				kept.push_back(v);
		s.choices = kept;
		s.fallback = "hardware_gl";
		s.live = false;
	}
	// The BIOS is always the built-in Scarab BIOS (see external/UPSTREAM.txt).
	if (key.find("override_bios") != std::string::npos)
	{
		s.control = Control::ReadOnly;
		s.choices = {{"disabled", "Built-in Scarab BIOS"}};
		s.fallback = "disabled";
		s.help = "Scarab always uses the built-in Scarab BIOS, an open-source replacement for the console's BIOS.";
	}
	// Only display text belongs here. The core still expects its original values.
	if (key == "scarab_use_mednafen_memcard0_method")
	{
		for (auto &choice : s.choices)
		{
			if (choice.first == "libretro")
				choice.second = "Standard (.srm)";
			else if (choice.first == "mednafen")
				choice.second = "Scarab (.mcr)";
		}
		s.help = "Choose the left memory card file extension. Both formats store identical data. "
		         "Rename a copy to switch between .srm and .mcr. Restart required.";
	}
	if (key == "scarab_cpu_dynarec")
		for (auto &choice : s.choices)
			if (choice.first == "disabled")
				choice.second = "Disabled (Scarab Interpreter)";

	auto replace_help = [&](const std::string &from, const std::string &to) {
		const auto pos = s.help.find(from);
		if (pos != std::string::npos)
			s.help.replace(pos, from.size(), to);
	};
	replace_help("Mednafen (.mcr)", "Scarab (.mcr)");
	replace_help("set to Mednafen", "set to Scarab (.mcr)");
	replace_help("'Libretro'", "'Standard (.srm)'");
	replace_help("beetle interpreter", "Scarab interpreter");
	replace_help(" (matches stock Beetle)", "");
	replace_help("the current libretro frontend video driver", "the current video driver");
	replace_help("in the libretro frontend", "in Scarab");
	replace_help("libretro output resolution", "Scarab output resolution");
	settings->define(s);
	option_keys.push_back(key);
}

void Core::register_v2(const retro_core_options_v2 *options)
{
	if (!options)
		return;
	categories.clear();
	if (options->categories)
		for (auto *c = options->categories; c->key; c++)
			categories.emplace_back(c->key, c->desc ? c->desc : c->key);
	for (auto *d = options->definitions; d && d->key; d++)
	{
		std::string category;
		if (d->category_key)
			for (const auto &c : categories)
				if (c.first == d->category_key)
					category = c.second;
		Choices values;
		for (auto *v = d->values; v->value; v++)
			values.emplace_back(v->value, v->label ? v->label : v->value);
		const char *label = d->desc_categorized && category.size() ? d->desc_categorized : d->desc;
		std::string info = d->info_categorized && category.size() ? d->info_categorized : (d->info ? d->info : "");
		define_option(d->key, label ? label : d->key, info, category, values,
		              d->default_value ? d->default_value : "");
	}
}

void Core::register_v1(const retro_core_option_definition *defs)
{
	for (auto *d = defs; d && d->key; d++)
	{
		Choices values;
		for (auto *v = d->values; v->value; v++)
			values.emplace_back(v->value, v->label ? v->label : v->value);
		define_option(d->key, d->desc ? d->desc : d->key, d->info ? d->info : "", "", values,
		              d->default_value ? d->default_value : "");
	}
}

void Core::register_v0(const retro_variable *vars_in)
{
	// "Description; first|second|third"
	for (auto *v = vars_in; v && v->key; v++)
	{
		const std::string text = v->value ? v->value : "";
		const auto semi = text.find(';');
		const std::string desc = semi == std::string::npos ? text : text.substr(0, semi);
		Choices values;
		std::string rest = semi == std::string::npos ? "" : trim(text.substr(semi + 1));
		size_t a = 0;
		while (a <= rest.size())
		{
			const size_t b = rest.find('|', a);
			const std::string item = rest.substr(a, b == std::string::npos ? std::string::npos : b - a);
			if (!item.empty())
				values.emplace_back(item, item);
			if (b == std::string::npos)
				break;
			a = b + 1;
		}
		define_option(v->key, desc, "", "", values, values.empty() ? "" : values.front().first);
	}
}

const char *Core::variable(const char *key)
{
	if (!settings || !key)
		return nullptr;
	const Setting *s = settings->find(kCoreSection, key);
	if (!s)
		return nullptr;
	auto &slot = vars[key];
	slot = s->value;
	return slot.c_str();
}

// ----- environment -----

bool Core::environment(unsigned cmd, void *data)
{
	// Matched exactly: some requests share a number and differ only in the
	// "experimental" flag (SET_HW_SHARED_CONTEXT and SET_SERIALIZATION_QUIRKS).
	const unsigned id = cmd & ~unsigned(RETRO_ENVIRONMENT_EXPERIMENTAL);
	switch (cmd)
	{
	case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
		*static_cast<unsigned *>(data) = 2;
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
		register_v2(static_cast<const retro_core_options_v2 *>(data));
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
	{
		auto *intl = static_cast<const retro_core_options_v2_intl *>(data);
		register_v2(intl ? intl->us : nullptr);
		return true;
	}
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
		register_v1(static_cast<const retro_core_option_definition *>(data));
		return true;
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
	{
		auto *intl = static_cast<const retro_core_options_intl *>(data);
		register_v1(intl ? intl->us : nullptr);
		return true;
	}
	case RETRO_ENVIRONMENT_SET_VARIABLES:
		register_v0(static_cast<const retro_variable *>(data));
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE:
	{
		auto *var = static_cast<retro_variable *>(data);
		var->value = variable(var->key);
		return var->value != nullptr;
	}
	case RETRO_ENVIRONMENT_SET_VARIABLE:
	{
		auto *var = static_cast<const retro_variable *>(data);
		if (!var || !var->key)
			return true; // asks whether SET_VARIABLE is supported
		return settings && var->value && settings->set(kCoreSection, var->key, var->value);
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
	{
		const unsigned g = settings ? settings->generation() : 0;
		*static_cast<bool *>(data) = g != seen_generation;
		seen_generation = g;
		return true;
	}
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
	{
		auto *d = static_cast<const retro_core_option_display *>(data);
		if (settings && d && d->key)
			if (Setting *s = settings->find(kCoreSection, d->key))
				s->visible = d->visible;
		return true;
	}
	case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK:
	{
		auto *cb = static_cast<const retro_core_options_update_display_callback *>(data);
		update_display = cb ? cb->callback : nullptr;
		return true;
	}
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
		*static_cast<const char **>(data) = system_dir.c_str();
		return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*static_cast<const char **>(data) = save_dir.c_str();
		return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		static_cast<retro_log_callback *>(data)->log = cb_log;
		return true;
	case RETRO_ENVIRONMENT_GET_PERF_INTERFACE:
	{
		auto *p = static_cast<retro_perf_callback *>(data);
		p->get_time_usec = cb_time_usec;
		p->get_cpu_features = cb_cpu_features;
		p->get_perf_counter = cb_perf_counter;
		p->perf_register = cb_perf_noop;
		p->perf_start = cb_perf_noop;
		p->perf_stop = cb_perf_noop;
		p->perf_log = cb_perf_log;
		return true;
	}
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
	{
		const auto f = *static_cast<const retro_pixel_format *>(data);
		if (f != RETRO_PIXEL_FORMAT_XRGB8888 && f != RETRO_PIXEL_FORMAT_RGB565 && f != RETRO_PIXEL_FORMAT_0RGB1555)
			return false;
		pixel_format = f;
		return true;
	}
	case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
		*static_cast<unsigned *>(data) = RETRO_HW_CONTEXT_OPENGL_CORE;
		return true;
	case RETRO_ENVIRONMENT_SET_HW_RENDER:
	{
		auto *cb = static_cast<retro_hw_render_callback *>(data);
		if (cb->context_type != RETRO_HW_CONTEXT_OPENGL_CORE && cb->context_type != RETRO_HW_CONTEXT_OPENGL)
		{
			logf("The core asked for graphics context type %d, which Scarab doesn't offer yet",
			     int(cb->context_type));
			return false;
		}
		cb->get_current_framebuffer = cb_framebuffer;
		cb->get_proc_address = cb_proc_address;
		hw = *cb;
		hw_requested = true;
		return true;
	}
	case RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT:
		return true;
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
		av = *static_cast<const retro_system_av_info *>(data);
		if (frontend.av_info_changed)
			frontend.av_info_changed();
		return true;
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
	{
		const auto &g = *static_cast<const retro_game_geometry *>(data);
		av.geometry.base_width = g.base_width;
		av.geometry.base_height = g.base_height;
		av.geometry.aspect_ratio = g.aspect_ratio;
		if (frontend.av_info_changed)
			frontend.av_info_changed();
		return true;
	}
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE:
		disk_ext = *static_cast<const retro_disk_control_ext_callback *>(data);
		return true;
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
	{
		const auto &d = *static_cast<const retro_disk_control_callback *>(data);
		disk_ext = {};
		disk_ext.set_eject_state = d.set_eject_state;
		disk_ext.get_eject_state = d.get_eject_state;
		disk_ext.get_image_index = d.get_image_index;
		disk_ext.set_image_index = d.set_image_index;
		disk_ext.get_num_images = d.get_num_images;
		disk_ext.replace_image_index = d.replace_image_index;
		disk_ext.add_image_index = d.add_image_index;
		return true;
	}
	case RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION:
		*static_cast<unsigned *>(data) = 1;
		return true;
	case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
	{
		controller_types.clear();
		for (auto *p = static_cast<const retro_controller_info *>(data); p && p->types; p++)
		{
			std::vector<ControllerType> types;
			for (unsigned i = 0; i < p->num_types; i++)
				types.push_back({p->types[i].desc ? p->types[i].desc : "", p->types[i].id});
			controller_types.push_back(std::move(types));
		}
		return true;
	}
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
		return true;
	case RETRO_ENVIRONMENT_GET_INPUT_MAX_USERS:
		*static_cast<unsigned *>(data) = 2;
		return true;
	case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE:
		static_cast<retro_rumble_interface *>(data)->set_rumble_state = cb_rumble;
		return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE:
	{
		auto *m = static_cast<const retro_message *>(data);
		if (m && m->msg)
		{
			log_from("core", 1, m->msg);
			if (frontend.message)
				frontend.message(m->msg);
		}
		return true;
	}
	case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:
	{
		auto *m = static_cast<const retro_message_ext *>(data);
		if (m && m->msg)
		{
			if (m->target != RETRO_MESSAGE_TARGET_OSD)
				log_from("core", int(m->level), m->msg);
			if (m->target != RETRO_MESSAGE_TARGET_LOG && frontend.message)
				frontend.message(m->msg);
		}
		return true;
	}
	case RETRO_ENVIRONMENT_GET_MESSAGE_INTERFACE_VERSION:
		*static_cast<unsigned *>(data) = 1;
		return true;
	case RETRO_ENVIRONMENT_GET_LANGUAGE:
		*static_cast<unsigned *>(data) = RETRO_LANGUAGE_ENGLISH;
		return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE:
		*static_cast<bool *>(data) = true;
		return true;
	case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE:
		*static_cast<int *>(data) = 3;
		return true;
	case RETRO_ENVIRONMENT_GET_FASTFORWARDING:
		*static_cast<bool *>(data) = fast_forward;
		return true;
	case RETRO_ENVIRONMENT_GET_TARGET_REFRESH_RATE:
		*static_cast<float *>(data) = frontend.refresh_rate ? frontend.refresh_rate() : 60.0f;
		return true;
	case RETRO_ENVIRONMENT_GET_SAVESTATE_CONTEXT:
		*static_cast<int *>(data) = RETRO_SAVESTATE_CONTEXT_NORMAL;
		return true;
	case RETRO_ENVIRONMENT_SHUTDOWN:
		shutdown_requested = true;
		if (frontend.shutdown)
			frontend.shutdown();
		return true;
	case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
	case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
	case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
	case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
	case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
	case RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE:
	case RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO:
	case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
	case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY:
	case RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE:
		return true;
	default:
		if (g_verbose)
			logf("[host] environment call %u%s not handled", id, cmd != id ? " (experimental)" : "");
		return false;
	}
}
} // namespace scarab

// The libretro host: loads scarab-core.dll (Beetle PSX HW), answers its environment
// requests, and passes video, audio, input and rumble to the rest of Scarab.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "libretro.h"
#include "settings.h"

namespace scarab
{
// Core options are kept in this section of scarab.cfg.
constexpr const char *kCoreSection = "Core-Scarab";

struct Frontend
{
	// A frame: data is pixels (software), RETRO_HW_FRAME_BUFFER_VALID (hardware) or
	// null (repeat the last frame).
	std::function<void(const void *data, unsigned width, unsigned height, size_t pitch)> video;
	std::function<void(const int16_t *data, size_t frames)> audio;
	std::function<void()> input_poll;
	std::function<int16_t(unsigned port, unsigned device, unsigned index, unsigned id)> input_state;
	std::function<bool(unsigned port, retro_rumble_effect effect, uint16_t strength)> rumble;
	// Hardware rendering: the framebuffer the core draws into, and GL entry points.
	std::function<uintptr_t()> framebuffer;
	std::function<retro_proc_address_t(const char *)> proc_address;
	std::function<void()> av_info_changed; // after SET_SYSTEM_AV_INFO or SET_GEOMETRY
	std::function<void(const std::string &)> message;
	std::function<void()> shutdown;
	std::function<bool()> fast_forwarding;
	std::function<float()> refresh_rate;
};

struct Disc
{
	std::string label, path;
};

class Core
{
public:
	static Core &get();

	bool load_library(const std::filesystem::path &file, std::string &error);
	void unload_library();

	// Directories handed to the core.
	std::string system_dir, save_dir;
	Settings *settings = nullptr;
	Frontend frontend;

	// Calls retro_set_environment and retro_init (the core registers its options).
	bool init();
	bool load_game(const std::filesystem::path &game, std::string &error);
	void unload_game();
	void deinit();
	void run();
	void reset();

	retro_system_info system_info{};
	retro_system_av_info av{};
	retro_pixel_format pixel_format = RETRO_PIXEL_FORMAT_0RGB1555;
	bool hw_requested = false;
	retro_hw_render_callback hw{};
	void context_reset();
	void context_destroy();

	// Ports: controller types the core offers, and choosing one.
	struct ControllerType
	{
		std::string name;
		unsigned id;
	};
	std::vector<std::vector<ControllerType>> controller_types;
	void set_controller(unsigned port, unsigned device);

	// Memory card 1 (the core's save RAM), save states.
	void *save_ram();
	size_t save_ram_size();
	bool serialize(std::vector<uint8_t> &out);
	bool unserialize(const std::vector<uint8_t> &in);

	// Discs.
	bool has_discs() const { return disk_ext.get_num_images != nullptr; }
	std::vector<Disc> discs();
	unsigned disc_index();
	bool change_disc(unsigned index);

	// Options changed in the menu: the core rereads them on its next frame.
	void options_changed();
	bool update_option_visibility();

	// The emulator's status, for the freeze detector.
	std::string describe() const;

	bool fast_forward = false;
	bool shutdown_requested = false;

	// Called from the C callbacks.
	bool environment(unsigned cmd, void *data);

private:
	Core() = default;
	void *lib = nullptr;
	unsigned seen_generation = 0;
	std::vector<std::string> option_keys; // the core's options, in its order
	std::vector<std::pair<std::string, std::string>> categories; // key, label
	retro_disk_control_ext_callback disk_ext{};
	retro_core_options_update_display_callback_t update_display = nullptr;
	std::map<std::string, std::string> vars; // values handed to the core (stable storage)
	bool game_loaded = false;

	void register_v2(const retro_core_options_v2 *options);
	void register_v1(const retro_core_option_definition *defs);
	void register_v0(const retro_variable *vars);
	void define_option(const std::string &key, const std::string &label, const std::string &info,
	                   const std::string &category, const Choices &values, const std::string &fallback);
	const char *variable(const char *key);

public:
	// libretro entry points
	void (*retro_init)() = nullptr;
	void (*retro_deinit)() = nullptr;
	unsigned (*retro_api_version)() = nullptr;
	void (*retro_get_system_info)(retro_system_info *) = nullptr;
	void (*retro_get_system_av_info)(retro_system_av_info *) = nullptr;
	void (*retro_set_environment)(retro_environment_t) = nullptr;
	void (*retro_set_video_refresh)(retro_video_refresh_t) = nullptr;
	void (*retro_set_audio_sample)(retro_audio_sample_t) = nullptr;
	void (*retro_set_audio_sample_batch)(retro_audio_sample_batch_t) = nullptr;
	void (*retro_set_input_poll)(retro_input_poll_t) = nullptr;
	void (*retro_set_input_state)(retro_input_state_t) = nullptr;
	void (*retro_set_controller_port_device)(unsigned, unsigned) = nullptr;
	void (*retro_reset)() = nullptr;
	void (*retro_run)() = nullptr;
	size_t (*retro_serialize_size)() = nullptr;
	bool (*retro_serialize)(void *, size_t) = nullptr;
	bool (*retro_unserialize)(const void *, size_t) = nullptr;
	bool (*retro_load_game)(const retro_game_info *) = nullptr;
	void (*retro_unload_game)() = nullptr;
	void *(*retro_get_memory_data)(unsigned) = nullptr;
	size_t (*retro_get_memory_size)(unsigned) = nullptr;
};
} // namespace scarab

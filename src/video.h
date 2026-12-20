// The window and OpenGL: the framebuffer Beetle PSX renders into (or a texture for
// software-rendered frames), presenting the picture letterboxed, screenshots, and
// drawing Dear ImGui (the game menu) over the game.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <SDL.h>

struct ImDrawData;

namespace scarab
{
struct VideoConfig
{
	int width = 960, height = 720;
	bool fullscreen = false;
	bool vsync = true;
	bool smooth = true;   // linear filtering when scaling the picture
	bool stretch = false; // fill the window, ignoring the aspect ratio
	bool hidden = false;  // automated tests: never show the window
	int gl_major = 3, gl_minor = 3;
	bool gl_core = true;
	std::string title = "Scarab";
};

class TVPresenter;
class Video
{
public:
	Video();
	~Video();
	bool open(const VideoConfig &config, std::string &error);
	void close();
	SDL_Window *window() const { return window_; }

	// The hardware framebuffer, at least width x height (grows, never shrinks).
	bool ensure_framebuffer(unsigned width, unsigned height, bool depth, bool stencil);
	uintptr_t framebuffer() const { return fbo_; }

	// A frame from the core. data: pixels, RETRO_HW_FRAME_BUFFER_VALID, or null (dupe).
	void frame(const void *data, unsigned width, unsigned height, size_t pitch, int pixel_format,
	           bool bottom_left_origin);
	// Draws the latest frame and, if given, ImGui's draw data, then swaps.
	void present(float aspect, ImDrawData *overlay = nullptr, float veil = 0.0f);
	bool has_frame() const { return frame_w_ > 0; }

	// The latest frame as top-down RGB, for screenshots and save-state pictures.
	bool read_frame(std::vector<uint8_t> &rgb, int &width, int &height);

	void set_vsync(bool on);
	void set_smooth(bool on) { config_.smooth = on; }
	void set_stretch(bool on) { config_.stretch = on; }
	void set_fullscreen(bool on);
	bool fullscreen() const;
	void set_title(const std::string &title);
	bool minimized() const;
	float refresh_rate() const;
	void drawable_size(int &w, int &h) const;

	// ImGui textures (the menu's font atlas).
	uintptr_t create_texture(const unsigned char *rgba, int width, int height);
	void destroy_texture(uintptr_t texture);

private:
	void swap();
#ifdef _WIN32
	std::unique_ptr<TVPresenter> tv_;
#endif
	VideoConfig config_;
	SDL_Window *window_ = nullptr;
	SDL_GLContext context_ = nullptr;
	// Hardware framebuffer
	unsigned fbo_ = 0, fbo_tex_ = 0, fbo_depth_ = 0, fbo_w_ = 0, fbo_h_ = 0;
	// Software frames
	unsigned intro_tex_ = 0, intro_fbo_ = 0, intro_serial_ = 0;
	unsigned sw_tex_ = 0, sw_fbo_ = 0, sw_w_ = 0, sw_h_ = 0;
	// The frame to show: which framebuffer, its size and orientation.
	unsigned frame_fbo_ = 0, frame_w_ = 0, frame_h_ = 0;
	bool frame_flip_ = false; // image rows run top-down (software frames)
	// ImGui renderer
	unsigned program_ = 0, vao_ = 0, vbo_ = 0, ebo_ = 0;
	int loc_tex_ = -1, loc_proj_ = -1;
	bool init_imgui_renderer(std::string &error);
	void render_imgui(ImDrawData *data, int width, int height);
	void fill(float x0, float y0, float x1, float y1, float alpha, int width, int height);
};
} // namespace scarab

// See video.h.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#include "video.h"
#include "arcadia_tv.h"
#include "tv_presenter.h"
#include "power-on.h"
#include "gl.h"
#include "libretro.h"
#include "log.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "private_tv/sdl_tv.h"
namespace scarab
{
namespace
{
const char *kVertex = R"(#version 330 core
layout (location = 0) in vec2 Position;
layout (location = 1) in vec2 UV;
layout (location = 2) in vec4 Color;
uniform mat4 ProjMtx;
out vec2 Frag_UV;
out vec4 Frag_Color;
void main()
{
	Frag_UV = UV;
	Frag_Color = Color;
	gl_Position = ProjMtx * vec4(Position.xy, 0, 1);
}
)";

const char *kFragment = R"(#version 330 core
in vec2 Frag_UV;
in vec4 Frag_Color;
uniform sampler2D Texture;
layout (location = 0) out vec4 Out_Color;
void main()
{
	Out_Color = Frag_Color * texture(Texture, Frag_UV.st);
}
)";

unsigned compile(GLenum type, const char *source, std::string &error)
{
	const unsigned s = gl::CreateShader(type);
	gl::ShaderSource(s, 1, &source, nullptr);
	gl::CompileShader(s);
	GLint ok = 0;
	gl::GetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok)
	{
		char log[1024] = {};
		gl::GetShaderInfoLog(s, sizeof(log), nullptr, log);
		error = std::string("shader: ") + log;
		gl::DeleteShader(s);
		return 0;
	}
	return s;
}

unsigned white_texture = 0;
} // namespace

Video::Video() = default;
Video::~Video() = default;

bool Video::open(const VideoConfig &config, std::string &error)
{
	config_ = config;
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, std::max(3, config.gl_major));
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, config.gl_major > 3 ? config.gl_minor : std::max(3, config.gl_minor));
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
	Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
	if (tv_pad::private_session()) flags |= SDL_WINDOW_HIDDEN | SDL_WINDOW_BORDERLESS;
	else if (config.hidden)
		flags |= SDL_WINDOW_HIDDEN;
	else if (config.fullscreen)
		flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
	window_ = SDL_CreateWindow(config.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
	                           std::max(320, config.width), std::max(240, config.height), flags);
	if (!window_)
	{
		error = std::string("could not open a window: ") + SDL_GetError();
		return false;
	}
	if (tv_pad::private_session() && !config.hidden && !tv_pad::attach(window_)) return false;
	context_ = SDL_GL_CreateContext(window_);
	if (!context_)
	{
		error = std::string("could not create an OpenGL ") + std::to_string(config.gl_major) + "." +
		        std::to_string(config.gl_minor) + " context: " + SDL_GetError();
		return false;
	}
	SDL_GL_MakeCurrent(window_, context_);
	if (const char *missing = gl::load())
	{
		error = std::string("the OpenGL driver lacks ") + missing;
		return false;
	}
	set_vsync(config.vsync);
	logf("OpenGL: %s, %s", reinterpret_cast<const char *>(gl::GetString(GL_RENDERER)),
	     reinterpret_cast<const char *>(gl::GetString(GL_VERSION)));
	if (!init_imgui_renderer(error))
		return false;
	gl::ClearColor(0, 0, 0, 1);
	gl::Clear(GL_COLOR_BUFFER_BIT);
#ifdef _WIN32
	if (arcadia_tv::active() && !config.hidden)
	{
		tv_ = std::make_unique<TVPresenter>();
		if (!tv_->open(window_))
		{
			logf("TV: DXGI interop unavailable, using the OpenGL window");
			tv_.reset();
		}
	}
#endif
	swap();
	return true;
}

void Video::swap()
{
	if (tv_pad::private_session() && !config_.hidden) private_tv::follow_display(window_);
#ifdef _WIN32
	if (tv_)
	{
		int w, h;
		drawable_size(w, h);
		if (tv_->present(w, h, config_.vsync))
			return;
		logf("TV: DXGI presentation failed, restoring OpenGL swaps");
		tv_.reset();
	}
#endif
	SDL_GL_SwapWindow(window_);
}

void Video::close()
{
	if (context_)
	{
#ifdef _WIN32
		tv_.reset();
#endif
		if (intro_fbo_) gl::DeleteFramebuffers(1, &intro_fbo_);
		if (intro_tex_) gl::DeleteTextures(1, &intro_tex_);
		if (fbo_)
			gl::DeleteFramebuffers(1, &fbo_);
		if (fbo_tex_)
			gl::DeleteTextures(1, &fbo_tex_);
		if (fbo_depth_)
			gl::DeleteRenderbuffers(1, &fbo_depth_);
		if (sw_fbo_)
			gl::DeleteFramebuffers(1, &sw_fbo_);
		if (sw_tex_)
			gl::DeleteTextures(1, &sw_tex_);
		if (program_)
			gl::DeleteProgram(program_);
		if (vao_)
			gl::DeleteVertexArrays(1, &vao_);
		if (vbo_)
			gl::DeleteBuffers(1, &vbo_);
		if (ebo_)
			gl::DeleteBuffers(1, &ebo_);
		if (white_texture)
			gl::DeleteTextures(1, &white_texture);
		white_texture = 0;
		SDL_GL_DeleteContext(context_);
	}
	context_ = nullptr;
	if (window_)
		SDL_DestroyWindow(window_);
	window_ = nullptr;
	fbo_ = fbo_tex_ = fbo_depth_ = sw_fbo_ = sw_tex_ = program_ = vao_ = vbo_ = ebo_ = 0;
}

bool Video::ensure_framebuffer(unsigned width, unsigned height, bool depth, bool stencil)
{
	if (fbo_ && width <= fbo_w_ && height <= fbo_h_)
		return true;
	width = std::max(width, fbo_w_);
	height = std::max(height, fbo_h_);
	if (!fbo_)
	{
		gl::GenFramebuffers(1, &fbo_);
		gl::GenTextures(1, &fbo_tex_);
	}
	gl::BindTexture(GL_TEXTURE_2D, fbo_tex_);
	gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, GLsizei(width), GLsizei(height), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_);
	gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_tex_, 0);
	if (depth || stencil)
	{
		if (!fbo_depth_)
			gl::GenRenderbuffers(1, &fbo_depth_);
		gl::BindRenderbuffer(GL_RENDERBUFFER, fbo_depth_);
		gl::RenderbufferStorage(GL_RENDERBUFFER, stencil ? GL_DEPTH24_STENCIL8 : GL_DEPTH_COMPONENT24, GLsizei(width),
		                        GLsizei(height));
		gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT,
		                            GL_RENDERBUFFER, fbo_depth_);
	}
	const GLenum status = gl::CheckFramebufferStatus(GL_FRAMEBUFFER);
	gl::ClearColor(0, 0, 0, 1);
	gl::Clear(GL_COLOR_BUFFER_BIT);
	gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
	if (status != GL_FRAMEBUFFER_COMPLETE)
	{
		logf("The core's framebuffer is incomplete (0x%x) at %ux%u", status, width, height);
		return false;
	}
	fbo_w_ = width;
	fbo_h_ = height;
	logf("Graphics framebuffer: %ux%u", width, height);
	return true;
}

void Video::frame(const void *data, unsigned width, unsigned height, size_t pitch, int pixel_format,
                  bool bottom_left_origin)
{
	if (!data)
		return; // the previous frame again
	if (data == RETRO_HW_FRAME_BUFFER_VALID)
	{
		frame_fbo_ = fbo_;
		frame_w_ = width;
		frame_h_ = height;
		frame_flip_ = !bottom_left_origin;
		return;
	}
	// Software frame: upload it.
	GLenum format = GL_BGRA, type = GL_UNSIGNED_BYTE;
	unsigned bpp = 4;
	if (pixel_format == RETRO_PIXEL_FORMAT_RGB565)
	{
		format = GL_RGB;
		type = GL_UNSIGNED_SHORT_5_6_5;
		bpp = 2;
	}
	else if (pixel_format == RETRO_PIXEL_FORMAT_0RGB1555)
	{
		format = GL_BGRA;
		type = GL_UNSIGNED_SHORT_1_5_5_5_REV;
		bpp = 2;
	}
	if (!sw_tex_)
	{
		gl::GenTextures(1, &sw_tex_);
		gl::GenFramebuffers(1, &sw_fbo_);
	}
	gl::BindTexture(GL_TEXTURE_2D, sw_tex_);
	if (width > sw_w_ || height > sw_h_)
	{
		sw_w_ = std::max(width, sw_w_);
		sw_h_ = std::max(height, sw_h_);
		gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, GLsizei(sw_w_), GLsizei(sw_h_), 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
		gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		gl::BindFramebuffer(GL_FRAMEBUFFER, sw_fbo_);
		gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sw_tex_, 0);
		gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
	}
	gl::PixelStorei(GL_UNPACK_ALIGNMENT, 1);
	gl::PixelStorei(GL_UNPACK_ROW_LENGTH, GLint(pitch / bpp));
	gl::TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, GLsizei(width), GLsizei(height), format, type, data);
	gl::PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	gl::PixelStorei(GL_UNPACK_ALIGNMENT, 4);
	frame_fbo_ = sw_fbo_;
	frame_w_ = width;
	frame_h_ = height;
	frame_flip_ = true;
}

void Video::drawable_size(int &w, int &h) const
{
	SDL_GL_GetDrawableSize(window_, &w, &h);
#ifdef _WIN32
	if (tv_pad::private_session() && !config_.hidden)
	{
		// SDL2 can cache the old logical bounds across a per-monitor DPI
		// transition. The shared DXGI surface must match the actual client.
		SDL_SysWMinfo info{};
		SDL_VERSION(&info.version);
		RECT client{};
		if (SDL_GetWindowWMInfo(window_, &info) && info.subsystem == SDL_SYSWM_WINDOWS &&
		    GetClientRect(info.info.win.window, &client) && client.right > 0 && client.bottom > 0)
		{
			w = client.right;
			h = client.bottom;
		}
		static thread_local int last_width = 0, last_height = 0;
		if (w != last_width || h != last_height)
		{
			last_width = w;
			last_height = h;
			logf("Private TV drawable: %d x %d", w, h);
		}
	}
#endif
}

void Video::fill(float x0, float y0, float x1, float y1, float alpha, int width, int height)
{
	// A translucent black rectangle, drawn through the ImGui shader with a white texture.
	ImDrawVert v[4];
	const ImU32 colour = IM_COL32(0, 0, 0, int(alpha * 255.0f));
	v[0] = {ImVec2(x0, y0), ImVec2(0, 0), colour};
	v[1] = {ImVec2(x1, y0), ImVec2(1, 0), colour};
	v[2] = {ImVec2(x1, y1), ImVec2(1, 1), colour};
	v[3] = {ImVec2(x0, y1), ImVec2(0, 1), colour};
	const ImDrawIdx idx[6] = {0, 1, 2, 0, 2, 3};
	const float proj[16] = {2.0f / float(width), 0, 0, 0, 0, -2.0f / float(height), 0, 0, 0, 0, -1, 0, -1, 1, 0, 1};
	gl::UseProgram(program_);
	gl::UniformMatrix4fv(loc_proj_, 1, GL_FALSE, proj);
	gl::Uniform1i(loc_tex_, 0);
	gl::ActiveTexture(GL_TEXTURE0);
	gl::BindTexture(GL_TEXTURE_2D, white_texture);
	gl::BindVertexArray(vao_);
	gl::BindBuffer(GL_ARRAY_BUFFER, vbo_);
	gl::BufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STREAM_DRAW);
	gl::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
	gl::BufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STREAM_DRAW);
	gl::DrawElements(GL_TRIANGLES, 6, sizeof(ImDrawIdx) == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, nullptr);
}

void Video::present(float aspect, ImDrawData *overlay, float veil)
{
	if (!window_)
		return;
	if (minimized())
		return; // nothing to draw into; the game keeps running
	int w = 0, h = 0;
	drawable_size(w, h);
	if (w <= 0 || h <= 0)
		return;

	// The core may have left anything bound: set what we use.
	gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
	gl::Disable(GL_SCISSOR_TEST);
	gl::Disable(GL_DEPTH_TEST);
	gl::Disable(GL_STENCIL_TEST);
	gl::Disable(GL_CULL_FACE);
	gl::Disable(GL_BLEND);
	gl::ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	gl::Viewport(0, 0, w, h);
	gl::ClearColor(0, 0, 0, 1);
	gl::Clear(GL_COLOR_BUFFER_BIT);

	if (power_on_active())
	{
		if (power_on_pixels())
		{
			if (!intro_tex_)
			{
				intro_tex_ = unsigned(create_texture(power_on_pixels(), 1280, 720));
				gl::GenFramebuffers(1, &intro_fbo_);
				gl::BindFramebuffer(GL_READ_FRAMEBUFFER, intro_fbo_);
				gl::FramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, intro_tex_, 0);
			}
			else if (intro_serial_ != power_on_serial())
			{
				gl::BindTexture(GL_TEXTURE_2D, intro_tex_);
				gl::PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
				gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1280, 720, 0, GL_RGBA, GL_UNSIGNED_BYTE, power_on_pixels());
			}
			intro_serial_ = power_on_serial();
			gl::BindFramebuffer(GL_READ_FRAMEBUFFER, intro_fbo_);
			const int x = (w - std::min(w, h * 16 / 9)) / 2;
			const int y = (h - std::min(h, w * 9 / 16)) / 2;
			gl::BlitFramebuffer(0, 0, 1280, 720, x, h - y, w - x, y, GL_COLOR_BUFFER_BIT, GL_LINEAR);
			gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
		}
		swap();
		return;
	}
	if (intro_fbo_)
	{
		gl::DeleteFramebuffers(1, &intro_fbo_);
		gl::DeleteTextures(1, &intro_tex_);
		intro_fbo_ = intro_tex_ = 0;
	}
	if (frame_fbo_ && frame_w_ && frame_h_)
	{
		float dw = float(w), dh = float(h);
		if (!config_.stretch)
		{
			const float a = aspect > 0.0f ? aspect : float(frame_w_) / float(frame_h_);
			if (dw / dh > a)
				dw = dh * a;
			else
				dh = dw / a;
		}
		const int x0 = int(std::lround((float(w) - dw) * 0.5f));
		const int y0 = int(std::lround((float(h) - dh) * 0.5f));
		const int x1 = x0 + int(std::lround(dw)), y1 = y0 + int(std::lround(dh));
		gl::BindFramebuffer(GL_READ_FRAMEBUFFER, frame_fbo_);
		gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
		if (frame_flip_)
			gl::BlitFramebuffer(0, 0, GLint(frame_w_), GLint(frame_h_), x0, y1, x1, y0, GL_COLOR_BUFFER_BIT,
			                    config_.smooth ? GL_LINEAR : GL_NEAREST);
		else
			gl::BlitFramebuffer(0, 0, GLint(frame_w_), GLint(frame_h_), x0, y0, x1, y1, GL_COLOR_BUFFER_BIT,
			                    config_.smooth ? GL_LINEAR : GL_NEAREST);
		gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
	}

	if (veil > 0.0f || overlay)
	{
		gl::Enable(GL_BLEND);
		gl::BlendEquation(GL_FUNC_ADD);
		gl::BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		if (veil > 0.0f)
			fill(0, 0, float(w), float(h), veil, w, h);
		if (overlay)
			render_imgui(overlay, w, h);
		gl::Disable(GL_BLEND);
		gl::Disable(GL_SCISSOR_TEST);
	}
	swap();
}

bool Video::read_frame(std::vector<uint8_t> &rgb, int &width, int &height)
{
	if (!frame_fbo_ || !frame_w_ || !frame_h_)
		return false;
	width = int(frame_w_);
	height = int(frame_h_);
	std::vector<uint8_t> rgba(size_t(width) * size_t(height) * 4);
	gl::BindFramebuffer(GL_READ_FRAMEBUFFER, frame_fbo_);
	gl::PixelStorei(GL_PACK_ALIGNMENT, 1);
	gl::ReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
	gl::BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
	rgb.resize(size_t(width) * size_t(height) * 3);
	for (int y = 0; y < height; y++)
	{
		// GL rows run bottom-up; software frames were uploaded top-down.
		const int src = frame_flip_ ? y : height - 1 - y;
		const uint8_t *in = &rgba[size_t(src) * size_t(width) * 4];
		uint8_t *out = &rgb[size_t(y) * size_t(width) * 3];
		for (int x = 0; x < width; x++)
		{
			out[x * 3 + 0] = in[x * 4 + 0];
			out[x * 3 + 1] = in[x * 4 + 1];
			out[x * 3 + 2] = in[x * 4 + 2];
		}
	}
	return true;
}

void Video::set_vsync(bool on)
{
	config_.vsync = on;
	if (!context_)
		return;
	// Adaptive sync when available, so a late frame tears instead of stalling.
	if (!on || SDL_GL_SetSwapInterval(-1) != 0)
		SDL_GL_SetSwapInterval(on ? 1 : 0);
}

void Video::set_fullscreen(bool on)
{
	if (window_ && !config_.hidden)
		if (!tv_pad::private_session()) SDL_SetWindowFullscreen(window_, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

bool Video::fullscreen() const
{
	return window_ && (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
}

void Video::set_title(const std::string &title)
{
	if (window_)
		SDL_SetWindowTitle(window_, title.c_str());
}

bool Video::minimized() const
{
	return window_ && (SDL_GetWindowFlags(window_) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) && !config_.hidden;
}

float Video::refresh_rate() const
{
	SDL_DisplayMode mode{};
	const int display = window_ ? SDL_GetWindowDisplayIndex(window_) : 0;
	if (SDL_GetCurrentDisplayMode(display < 0 ? 0 : display, &mode) == 0 && mode.refresh_rate > 0)
		return float(mode.refresh_rate);
	return 60.0f;
}

// ----- ImGui renderer -----

bool Video::init_imgui_renderer(std::string &error)
{
	const unsigned vs = compile(GL_VERTEX_SHADER, kVertex, error);
	const unsigned fs = vs ? compile(GL_FRAGMENT_SHADER, kFragment, error) : 0;
	if (!vs || !fs)
		return false;
	program_ = gl::CreateProgram();
	gl::AttachShader(program_, vs);
	gl::AttachShader(program_, fs);
	gl::LinkProgram(program_);
	gl::DeleteShader(vs);
	gl::DeleteShader(fs);
	GLint ok = 0;
	gl::GetProgramiv(program_, GL_LINK_STATUS, &ok);
	if (!ok)
	{
		char log[1024] = {};
		gl::GetProgramInfoLog(program_, sizeof(log), nullptr, log);
		error = std::string("menu shader: ") + log;
		return false;
	}
	loc_tex_ = gl::GetUniformLocation(program_, "Texture");
	loc_proj_ = gl::GetUniformLocation(program_, "ProjMtx");
	gl::GenVertexArrays(1, &vao_);
	gl::GenBuffers(1, &vbo_);
	gl::GenBuffers(1, &ebo_);
	gl::BindVertexArray(vao_);
	gl::BindBuffer(GL_ARRAY_BUFFER, vbo_);
	gl::EnableVertexAttribArray(0);
	gl::EnableVertexAttribArray(1);
	gl::EnableVertexAttribArray(2);
	gl::VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(ImDrawVert),
	                        reinterpret_cast<void *>(offsetof(ImDrawVert, pos)));
	gl::VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(ImDrawVert),
	                        reinterpret_cast<void *>(offsetof(ImDrawVert, uv)));
	gl::VertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(ImDrawVert),
	                        reinterpret_cast<void *>(offsetof(ImDrawVert, col)));
	gl::BindVertexArray(0);
	const unsigned char white[4] = {255, 255, 255, 255};
	white_texture = unsigned(create_texture(white, 1, 1));
	return true;
}

uintptr_t Video::create_texture(const unsigned char *rgba, int width, int height)
{
	unsigned t = 0;
	gl::GenTextures(1, &t);
	gl::BindTexture(GL_TEXTURE_2D, t);
	gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	gl::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	gl::PixelStorei(GL_UNPACK_ALIGNMENT, 1);
	gl::PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	gl::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	gl::PixelStorei(GL_UNPACK_ALIGNMENT, 4);
	return t;
}

void Video::destroy_texture(uintptr_t texture)
{
	const unsigned t = unsigned(texture);
	if (t && context_)
		gl::DeleteTextures(1, &t);
}

void Video::render_imgui(ImDrawData *data, int width, int height)
{
	if (!data || data->TotalVtxCount <= 0)
		return;
	const float L = data->DisplayPos.x, R = data->DisplayPos.x + data->DisplaySize.x;
	const float T = data->DisplayPos.y, B = data->DisplayPos.y + data->DisplaySize.y;
	const float proj[16] = {2.0f / (R - L), 0, 0, 0, 0, 2.0f / (T - B), 0, 0, 0, 0, -1, 0,
	                        (R + L) / (L - R), (T + B) / (B - T), 0, 1};
	gl::Enable(GL_SCISSOR_TEST);
	gl::UseProgram(program_);
	gl::Uniform1i(loc_tex_, 0);
	gl::UniformMatrix4fv(loc_proj_, 1, GL_FALSE, proj);
	gl::ActiveTexture(GL_TEXTURE0);
	gl::BindVertexArray(vao_);
	const float sx = data->FramebufferScale.x, sy = data->FramebufferScale.y;
	for (int n = 0; n < data->CmdListsCount; n++)
	{
		const ImDrawList *list = data->CmdLists[n];
		gl::BindBuffer(GL_ARRAY_BUFFER, vbo_);
		gl::BufferData(GL_ARRAY_BUFFER, GLsizeiptr(list->VtxBuffer.Size) * GLsizeiptr(sizeof(ImDrawVert)),
		               list->VtxBuffer.Data, GL_STREAM_DRAW);
		gl::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
		gl::BufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(list->IdxBuffer.Size) * GLsizeiptr(sizeof(ImDrawIdx)),
		               list->IdxBuffer.Data, GL_STREAM_DRAW);
		for (const ImDrawCmd &c : list->CmdBuffer)
		{
			if (c.UserCallback || c.ElemCount == 0)
				continue;
			const float x0 = (c.ClipRect.x - data->DisplayPos.x) * sx, y0 = (c.ClipRect.y - data->DisplayPos.y) * sy;
			const float x1 = (c.ClipRect.z - data->DisplayPos.x) * sx, y1 = (c.ClipRect.w - data->DisplayPos.y) * sy;
			if (x1 <= x0 || y1 <= y0)
				continue;
			gl::Scissor(GLint(x0), GLint(float(height) - y1), GLsizei(x1 - x0), GLsizei(y1 - y0));
			const unsigned tex = unsigned(uintptr_t(c.GetTexID()));
			gl::BindTexture(GL_TEXTURE_2D, tex ? tex : white_texture);
			gl::DrawElements(GL_TRIANGLES, GLsizei(c.ElemCount), sizeof(ImDrawIdx) == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,
			                 reinterpret_cast<void *>(uintptr_t(c.IdxOffset * sizeof(ImDrawIdx))));
		}
	}
	(void)width;
	gl::BindVertexArray(0);
	gl::UseProgram(0);
}
} // namespace scarab

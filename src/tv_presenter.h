// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#ifdef _WIN32
#include "gl.h"
#include "log.h"

#include <SDL_syswm.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

namespace scarab
{
// Some drivers promote fullscreen WGL swaps to direct scanout, leaving the
// desktop duplication stream black. Keep GL rendering and the same window,
// but present the completed picture through a windowed D3D11 swap chain.
// All calls, including destruction, require the current GL context.
class TVPresenter
{
	friend struct TVPresenterTest;
	using Open = HANDLE(WINAPI *)(void *);
	using Close = BOOL(WINAPI *)(HANDLE);
	using Register = HANDLE(WINAPI *)(HANDLE, void *, GLuint, GLenum, GLenum);
	using Unregister = BOOL(WINAPI *)(HANDLE, HANDLE);
	using Lock = BOOL(WINAPI *)(HANDLE, GLint, HANDLE *);
	Open open_ = reinterpret_cast<Open>(SDL_GL_GetProcAddress("wglDXOpenDeviceNV"));
	Close close_ = reinterpret_cast<Close>(SDL_GL_GetProcAddress("wglDXCloseDeviceNV"));
	Register register_ = reinterpret_cast<Register>(SDL_GL_GetProcAddress("wglDXRegisterObjectNV"));
	Unregister unregister_ = reinterpret_cast<Unregister>(SDL_GL_GetProcAddress("wglDXUnregisterObjectNV"));
	Lock lock_ = reinterpret_cast<Lock>(SDL_GL_GetProcAddress("wglDXLockObjectsNV"));
	Lock unlock_ = reinterpret_cast<Lock>(SDL_GL_GetProcAddress("wglDXUnlockObjectsNV"));

	Microsoft::WRL::ComPtr<ID3D11Device> device_;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
	Microsoft::WRL::ComPtr<IDXGISwapChain> chain_;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> target_, back_;
	HANDLE interop_ = nullptr, surface_ = nullptr;
	GLuint fbo_ = 0, buffer_ = 0;
	int width_ = 0, height_ = 0;

	void release_surface()
	{
		if (fbo_)
			gl::DeleteFramebuffers(1, &fbo_);
		if (surface_)
			unregister_(interop_, surface_);
		if (buffer_)
			gl::DeleteRenderbuffers(1, &buffer_);
		fbo_ = buffer_ = 0;
		surface_ = nullptr;
		target_.Reset();
		back_.Reset();
	}

	bool resize(int width, int height)
	{
		release_surface();
		if (FAILED(chain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0)) ||
		    FAILED(chain_->GetBuffer(0, IID_PPV_ARGS(back_.GetAddressOf()))))
			return false;
		D3D11_TEXTURE2D_DESC tex{};
		tex.Width = width;
		tex.Height = height;
		tex.MipLevels = tex.ArraySize = tex.SampleDesc.Count = 1;
		tex.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		tex.BindFlags = D3D11_BIND_RENDER_TARGET;
		if (FAILED(device_->CreateTexture2D(&tex, nullptr, &target_)))
			return false;
		gl::GenRenderbuffers(1, &buffer_);
		constexpr GLenum write_discard = 0x0002; // WGL_ACCESS_WRITE_DISCARD_NV
		surface_ = register_(interop_, target_.Get(), buffer_, GL_RENDERBUFFER, write_discard);
		if (!surface_ || !lock_(interop_, 1, &surface_))
			return false;
		gl::GenFramebuffers(1, &fbo_);
		gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_);
		gl::FramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, buffer_);
		const auto status = gl::CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
		gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
		if (!unlock_(interop_, 1, &surface_) || status != GL_FRAMEBUFFER_COMPLETE)
			return false;
		width_ = width;
		height_ = height;
		logf("TV: sharing %dx%d OpenGL frames with DXGI", width, height);
		return true;
	}

public:
	TVPresenter() = default;
	TVPresenter(const TVPresenter &) = delete;
	TVPresenter &operator=(const TVPresenter &) = delete;
	~TVPresenter()
	{
		release_surface();
		if (interop_)
			close_(interop_);
	}

	bool open(SDL_Window *window)
	{
		SDL_SysWMinfo info{};
		SDL_VERSION(&info.version);
		if (!open_ || !close_ || !register_ || !unregister_ || !lock_ || !unlock_ ||
		    !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS)
			return false;

		DXGI_SWAP_CHAIN_DESC desc{};
		desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		desc.BufferCount = 2;
		desc.OutputWindow = info.info.win.window;
		desc.Windowed = TRUE;
		desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
		if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
		                                        D3D11_SDK_VERSION, &desc, &chain_, &device_, nullptr, &context_)))
			return false;
		Microsoft::WRL::ComPtr<IDXGIFactory> factory;
		if (SUCCEEDED(chain_->GetParent(IID_PPV_ARGS(factory.GetAddressOf()))))
			factory->MakeWindowAssociation(desc.OutputWindow, DXGI_MWA_NO_ALT_ENTER);
		interop_ = open_(device_.Get());
		return interop_ != nullptr;
	}

	bool present(int width, int height, bool vsync)
	{
		if (width <= 0 || height <= 0)
			return true;
		if ((width_ != width || height_ != height) && !resize(width, height))
			return false;
		if (!lock_(interop_, 1, &surface_))
			return false;
		// The default GL back buffer includes the opening, letterboxing and menu.
		// A D3D texture's first row is at the top of the picture.
		gl::BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
		gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo_);
		gl::BlitFramebuffer(0, 0, width, height, 0, height, width, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
		if (!unlock_(interop_, 1, &surface_))
			return false;
		context_->CopyResource(back_.Get(), target_.Get());
		return SUCCEEDED(chain_->Present(vsync ? 1 : 0, 0));
	}
};
} // namespace scarab
#endif

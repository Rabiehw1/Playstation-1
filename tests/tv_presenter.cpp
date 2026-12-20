// Windows GL/DXGI interop test. Requires WGL_NV_DX_interop2.
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <cstdio>
#include "tv_presenter.h"

namespace scarab
{
void logf(const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	std::vprintf(fmt, args);
	std::puts("");
	va_end(args);
}

// Read back only in the test. Verify the color channels and orientation of the
// exact resource copied to the swap chain, including after a resize.
struct TVPresenterTest
{
	static bool check(TVPresenter &p, int width, int height)
	{
		D3D11_TEXTURE2D_DESC desc{};
		p.target_->GetDesc(&desc);
		if (desc.Width != unsigned(width) || desc.Height != unsigned(height))
			return false;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		desc.BindFlags = 0;
		Microsoft::WRL::ComPtr<ID3D11Texture2D> copy;
		if (FAILED(p.device_->CreateTexture2D(&desc, nullptr, &copy)))
			return false;
		p.context_->CopyResource(copy.Get(), p.target_.Get());
		D3D11_MAPPED_SUBRESOURCE view{};
		if (FAILED(p.context_->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &view)))
			return false;
		const auto *top = static_cast<const unsigned char *>(view.pData);
		const auto *bottom = top + (height - 1) * view.RowPitch;
		const bool ok = top[0] == 255 && top[1] == 0 && top[2] == 0 &&
		                bottom[0] == 0 && bottom[1] == 0 && bottom[2] == 255;
		p.context_->Unmap(copy.Get(), 0);
		return ok;
	}
};

static int exercise(SDL_Window *window, bool vsync)
{
	TVPresenter presenter;
	if (!presenter.open(window))
		return 4;
	if (!presenter.present(0, 0, vsync))
		return 5;
	for (int width : {320, 320, 450, 400})
	{
		SDL_SetWindowSize(window, width, 240);
		SDL_PumpEvents();
		gl::Disable(GL_SCISSOR_TEST);
		gl::ClearColor(0, 0, 1, 1);
		gl::Clear(GL_COLOR_BUFFER_BIT);
		gl::Enable(GL_SCISSOR_TEST);
		gl::Scissor(0, 120, width, 120);
		gl::ClearColor(1, 0, 0, 1);
		gl::Clear(GL_COLOR_BUFFER_BIT);
		gl::Disable(GL_SCISSOR_TEST);
		if (!presenter.present(width, 240, vsync))
			return 6;
		if (!TVPresenterTest::check(presenter, width, 240))
			return 7;
	}
	return 0;
}
} // namespace scarab

int main()
{
	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_VIDEO))
		return 1;
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	auto window = SDL_CreateWindow("Scarab TV test", 0, 0, 400, 300, SDL_WINDOW_HIDDEN | SDL_WINDOW_OPENGL);
	if (!window)
		return 2;
	auto ctx = SDL_GL_CreateContext(window);
	int result = 3;
	if (ctx && !scarab::gl::load())
	{
		result = scarab::exercise(window, false);
		if (result == 0)
			result = scarab::exercise(window, true);
	}
	if (ctx)
		SDL_GL_DeleteContext(ctx);
	SDL_DestroyWindow(window);
	SDL_Quit();
	std::printf("TV presentation test result %d\n", result);
	return result;
}

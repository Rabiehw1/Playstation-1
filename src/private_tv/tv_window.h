// SPDX-License-Identifier: MIT
#pragma once
#include "private_display.h"
#include <SDL.h>
#include <SDL_syswm.h>

namespace private_tv {
// Moonlight may reconnect at another size while the library is behind a
// paused game. Resize on the SDL owner thread without taking keyboard focus.
inline void follow_display(SDL_Window *window) {
    static thread_local Uint64 next = 0;
    const auto now = SDL_GetTicks64();
    if (!window || now < next) return;
    next = now + 150;
    SDL_SysWMinfo wm {};
    SDL_VERSION(&wm.version);
    if (!SDL_GetWindowWMInfo(window, &wm) || wm.subsystem != SDL_SYSWM_WINDOWS) return;
    HWND hwnd = wm.info.win.window;
    RECT bounds {};
    MONITORINFOEXW tv {};
    if (!GetWindowRect(hwnd, &bounds) || !locate(tv)) return;
    const RECT &r = tv.rcMonitor;
    // Native bounds are physical pixels. SDL's cached size can be in
    // logical units after a DPI change, so never compare the two here.
    static thread_local HWND last = nullptr;
    static thread_local RECT previous = {};
    const bool changed = last != hwnd || !EqualRect(&previous, &r);
    if (!changed && EqualRect(&bounds, &r)) return;
    // This borderless SDL2 window does not emit SIZE_CHANGED when
    // repositioned by Win32 alone. Notify SDL once per actual mode change.
    if (changed)
        SDL_SetWindowSize(window, r.right-r.left, r.bottom-r.top);
    if (SetWindowPos(hwnd, HWND_TOPMOST, r.left, r.top, r.right-r.left, r.bottom-r.top,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER)) {
        previous = r;
        last = hwnd;
    }
}
}

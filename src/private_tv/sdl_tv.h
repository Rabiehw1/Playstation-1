// SPDX-License-Identifier: MIT
#pragma once
#include "tv_pad.h"
#ifdef _WIN32
#include "tv_window.h"
namespace tv_pad {
inline bool prepare() {
    if (!private_session()) return true;
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    // SDL2 derives resize support from WS_THICKFRAME at creation.
    // Without this it pins the client to its old size in WM_NCCALCSIZE.
    SDL_SetHintWithPriority("SDL_BORDERLESS_RESIZABLE_STYLE", "1", SDL_HINT_OVERRIDE);
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    static thread_local private_tv::ActivationGuard guard;
    MONITORINFOEXW display{};
    return SDL_setenv("SDL_AUDIODRIVER", "dummy", 1) == 0 &&
           private_tv::locate(display) && guard.install();
}
inline bool attach(SDL_Window *window) {
    MONITORINFOEXW monitor{};
    if (!private_tv::locate(monitor)) return false;
    const auto &r = monitor.rcMonitor;
    SDL_SetWindowResizable(window, SDL_TRUE);
    SDL_SetWindowPosition(window, r.left, r.top);
    SDL_SetWindowSize(window, r.right-r.left, r.bottom-r.top);
    SDL_ShowWindow(window);
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    return SDL_GetWindowWMInfo(window, &info) && private_tv::place(info.info.win.window);
}
inline bool reject(const SDL_Event &event) {
    if (!private_session()) return false;
    if ((event.type >= SDL_KEYDOWN && event.type <= SDL_TEXTINPUT) ||
        (event.type >= SDL_MOUSEMOTION && event.type <= SDL_MOUSEWHEEL)) return true;
    if (event.type >= SDL_CONTROLLERAXISMOTION && event.type <= SDL_CONTROLLERBUTTONUP)
        return !event_allowed(event.cdevice.which);
    if (event.type >= SDL_JOYAXISMOTION && event.type <= SDL_JOYBUTTONUP)
        return !event_allowed(event.jdevice.which);
    return false;
}
}
#else
namespace tv_pad {
inline bool prepare() { return true; }
inline bool reject(const SDL_Event &) { return false; }
inline bool attach(SDL_Window *) { return false; }
}
namespace private_tv { inline void follow_display(SDL_Window*) {} }
#endif

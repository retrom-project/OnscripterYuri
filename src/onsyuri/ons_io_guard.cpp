/* -*- C++ -*-
 *
 *  ons_io_guard.cpp - SDL2 event filter and virtual clock for Web Asyncify I/O
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#if defined(WEB)
#include <SDL2/SDL.h>
#include <emscripten.h>
#include "ons_io_guard.h"

namespace {

ons_io_guard::OnsIoGuardState g_io_guard;
bool g_filter_installed = false;
SDL_EventFilter g_prev_filter = nullptr;
void *g_prev_userdata = nullptr;

bool isModifierKey(SDL_Keycode sym) {
    return sym == SDLK_LCTRL || sym == SDLK_RCTRL ||
           sym == SDLK_LSHIFT || sym == SDLK_RSHIFT;
}

int SDLCALL onsWebEventFilter(void *userdata, SDL_Event *event) {
    (void)userdata;
    if (!event) {
        return g_prev_filter ? g_prev_filter(g_prev_userdata, event) : 1;
    }

    using ons_io_guard::InputKind;
    InputKind kind = InputKind::kNone;
    int64_t code = 0;
    bool modifier = false;

    switch (event->type) {
    case SDL_MOUSEBUTTONDOWN:
        kind = InputKind::kMouseButtonDown;
        code = static_cast<int64_t>(event->button.button);
        break;
    case SDL_MOUSEBUTTONUP:
        kind = InputKind::kMouseButtonUp;
        code = static_cast<int64_t>(event->button.button);
        break;
    case SDL_MOUSEMOTION:
        kind = InputKind::kMouseMotion;
        break;
    case SDL_MOUSEWHEEL:
        kind = InputKind::kMouseWheel;
        break;
    case SDL_KEYDOWN:
        kind = InputKind::kKeyDown;
        code = static_cast<int64_t>(event->key.keysym.sym);
        modifier = isModifierKey(event->key.keysym.sym);
        break;
    case SDL_KEYUP:
        kind = InputKind::kKeyUp;
        code = static_cast<int64_t>(event->key.keysym.sym);
        modifier = isModifierKey(event->key.keysym.sym);
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        kind = InputKind::kControllerDown;
        code = static_cast<int64_t>(event->cbutton.button);
        break;
    case SDL_CONTROLLERBUTTONUP:
        kind = InputKind::kControllerUp;
        code = static_cast<int64_t>(event->cbutton.button);
        break;
    case SDL_FINGERDOWN:
        kind = InputKind::kFingerDown;
        code = static_cast<int64_t>(event->tfinger.fingerId);
        break;
    case SDL_FINGERUP:
        kind = InputKind::kFingerUp;
        code = static_cast<int64_t>(event->tfinger.fingerId);
        break;
    case SDL_FINGERMOTION:
        kind = InputKind::kFingerMotion;
        code = static_cast<int64_t>(event->tfinger.fingerId);
        break;
    case SDL_TEXTINPUT:
    case SDL_TEXTEDITING:
        kind = InputKind::kTextInput;
        break;
    case SDL_WINDOWEVENT:
        if (event->window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
            g_io_guard.resetInputTracking();
        }
        break;
    default:
        break;
    }

    if (!g_io_guard.shouldAllowInput(kind, code, modifier)) {
        return 0;
    }
    return g_prev_filter ? g_prev_filter(g_prev_userdata, event) : 1;
}

uint64_t currentRawTicksMs() {
    if (SDL_WasInit(SDL_INIT_TIMER) == 0) {
        return 0;
    }
    return static_cast<uint64_t>(SDL_GetTicks());
}

} // namespace

void onsWebInstallIoGuard() {
    if (g_filter_installed) {
        return;
    }
    if (SDL_WasInit(SDL_INIT_EVENTS) == 0) {
        return;
    }
    SDL_GetEventFilter(&g_prev_filter, &g_prev_userdata);
    SDL_SetEventFilter(onsWebEventFilter, nullptr);
    g_filter_installed = true;
}

void onsWebIoEnter() {
    onsWebInstallIoGuard();
    g_io_guard.enter(currentRawTicksMs());
}

void onsWebIoLeave() {
    g_io_guard.leave(currentRawTicksMs());
}

uint32_t onsGetTicks() {
    return g_io_guard.virtualTicks(currentRawTicksMs());
}

extern "C" EMSCRIPTEN_KEEPALIVE uint32_t onsyuri_host_io_stall_ms() {
    return static_cast<uint32_t>(g_io_guard.totalStallMs());
}
#endif

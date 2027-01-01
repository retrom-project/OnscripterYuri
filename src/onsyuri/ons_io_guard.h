/* -*- C++ -*-
 *
 *  ons_io_guard.h - Web Asyncify on-demand I/O input isolation and virtual clock
 *
 *  During on-demand content reads (ons_content_open / ons_content_read),
 *  Emscripten Asyncify unwinds back to the browser event loop. Without a
 *  guard, taps/clicks/keys during the I/O stall accumulate in SDL's queue and
 *  skip subsequent transitions or dialogue, while raw SDL_GetTicks() jumps by
 *  the network wait duration and collapses timed effects/timers.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef __ONS_IO_GUARD_H__
#define __ONS_IO_GUARD_H__

#include <cstdint>
#include <unordered_set>

namespace ons_io_guard {

enum class InputKind {
    kNone,
    kMouseButtonDown,
    kMouseButtonUp,
    kMouseMotion,
    kMouseWheel,
    kKeyDown,
    kKeyUp,
    kControllerDown,
    kControllerUp,
    kFingerDown,
    kFingerUp,
    kFingerMotion,
    kTextInput,
};

/**
 * Pure C++11 state machine for Web Asyncify I/O stall isolation and virtual
 * clock compensation. Kept header-only and SDL-free so host unit tests can
 * exercise every transition directly.
 */
class OnsIoGuardState {
public:
    void enter(uint64_t raw_ms) {
        if (depth_ == 0) {
            stall_start_ms_ = raw_ms;
        }
        ++depth_;
    }

    void leave(uint64_t raw_ms) {
        if (depth_ == 0) {
            return;
        }
        --depth_;
        if (depth_ == 0 && raw_ms > stall_start_ms_) {
            total_stall_ms_ += (raw_ms - stall_start_ms_);
        }
    }

    bool isStalled() const {
        return depth_ > 0;
    }

    uint32_t depth() const {
        return depth_;
    }

    uint64_t totalStallMs() const {
        return total_stall_ms_;
    }

    uint32_t virtualTicks(uint64_t raw_ms) {
        uint64_t active_stall = 0;
        if (depth_ > 0 && raw_ms > stall_start_ms_) {
            active_stall = raw_ms - stall_start_ms_;
        }
        const uint64_t deducted = total_stall_ms_ + active_stall;
        uint64_t candidate = raw_ms > deducted ? (raw_ms - deducted) : 0;
        if (candidate < last_virtual_ms_) {
            candidate = last_virtual_ms_;
        }
        last_virtual_ms_ = candidate;
        return static_cast<uint32_t>(candidate);
    }

    void resetInputTracking() {
        pressed_mouse_.clear();
        suppressed_mouse_.clear();
        pressed_keys_.clear();
        suppressed_keys_.clear();
        pressed_controller_.clear();
        suppressed_controller_.clear();
        pressed_fingers_.clear();
        suppressed_fingers_.clear();
    }

    bool shouldAllowInput(InputKind kind, int64_t code, bool is_modifier_key = false) {
        switch (kind) {
        case InputKind::kNone:
            return true;

        case InputKind::kMouseMotion:
        case InputKind::kMouseWheel:
        case InputKind::kFingerMotion:
        case InputKind::kTextInput:
            return depth_ == 0;

        case InputKind::kMouseButtonDown:
            return handleDown(code, pressed_mouse_, suppressed_mouse_);
        case InputKind::kMouseButtonUp:
            return handleUp(code, pressed_mouse_, suppressed_mouse_, false);

        case InputKind::kFingerDown:
            return handleDown(code, pressed_fingers_, suppressed_fingers_);
        case InputKind::kFingerUp:
            return handleUp(code, pressed_fingers_, suppressed_fingers_, false);

        case InputKind::kControllerDown:
            return handleDown(code, pressed_controller_, suppressed_controller_);
        case InputKind::kControllerUp:
            return handleUp(code, pressed_controller_, suppressed_controller_, false);

        case InputKind::kKeyDown:
            if (depth_ > 0) {
                // Key-repeat for a key already pressed before the stall stays tracked as pressed
                // (not suppressed) so a pre-stall modifier release can still clear held state.
                if (pressed_keys_.find(code) == pressed_keys_.end()) {
                    suppressed_keys_.insert(code);
                }
                return false;
            }
            suppressed_keys_.erase(code);
            pressed_keys_.insert(code);
            return true;

        case InputKind::kKeyUp:
            return handleUp(code, pressed_keys_, suppressed_keys_, is_modifier_key);
        }
        return true;
    }

private:
    bool handleDown(int64_t code,
                    std::unordered_set<int64_t> &pressed,
                    std::unordered_set<int64_t> &suppressed) {
        if (depth_ > 0) {
            suppressed.insert(code);
            return false;
        }
        suppressed.erase(code);
        pressed.insert(code);
        return true;
    }

    bool handleUp(int64_t code,
                  std::unordered_set<int64_t> &pressed,
                  std::unordered_set<int64_t> &suppressed,
                  bool allow_pre_stall_release_during_stall) {
        if (suppressed.erase(code) > 0) {
            return false;
        }
        const bool was_pressed = pressed.erase(code) > 0;
        if (depth_ > 0) {
            return allow_pre_stall_release_during_stall && was_pressed;
        }
        return true;
    }

    uint32_t depth_ = 0;
    uint64_t stall_start_ms_ = 0;
    uint64_t total_stall_ms_ = 0;
    uint64_t last_virtual_ms_ = 0;
    std::unordered_set<int64_t> pressed_mouse_;
    std::unordered_set<int64_t> suppressed_mouse_;
    std::unordered_set<int64_t> pressed_keys_;
    std::unordered_set<int64_t> suppressed_keys_;
    std::unordered_set<int64_t> pressed_controller_;
    std::unordered_set<int64_t> suppressed_controller_;
    std::unordered_set<int64_t> pressed_fingers_;
    std::unordered_set<int64_t> suppressed_fingers_;
};

} // namespace ons_io_guard

#if defined(WEB)
uint32_t onsGetTicks();
void onsWebInstallIoGuard();
void onsWebIoEnter();
void onsWebIoLeave();

class OnsWebIoScope {
public:
    OnsWebIoScope() { onsWebIoEnter(); }
    ~OnsWebIoScope() { onsWebIoLeave(); }
    OnsWebIoScope(const OnsWebIoScope &) = delete;
    OnsWebIoScope &operator=(const OnsWebIoScope &) = delete;
};
#else
#if !defined(ONS_IO_GUARD_NO_SDL)
inline uint32_t onsGetTicks() { return SDL_GetTicks(); }
#endif
inline void onsWebInstallIoGuard() {}
#endif

#endif // __ONS_IO_GUARD_H__

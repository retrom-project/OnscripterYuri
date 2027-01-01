#!/usr/bin/env python3
"""Host unit tests for src/onsyuri/ons_io_guard.h."""

from __future__ import annotations

import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HEADER_DIR = ROOT / "src" / "onsyuri"

TEST_CPP = r'''
#define ONS_IO_GUARD_NO_SDL 1
#include "ons_io_guard.h"
#include <cassert>
#include <cstdio>

using ons_io_guard::InputKind;
using ons_io_guard::OnsIoGuardState;

int main() {
    // 1. Virtual clock freezes during nested I/O stalls and stays monotonic.
    {
        OnsIoGuardState s;
        assert(!s.isStalled());
        assert(s.virtualTicks(1000) == 1000);
        assert(s.virtualTicks(1200) == 1200);

        s.enter(1200);
        assert(s.isStalled());
        assert(s.virtualTicks(1600) == 1200);
        // Nested enter/leave does not double-deduct.
        s.enter(1600);
        assert(s.depth() == 2);
        assert(s.virtualTicks(2000) == 1200);
        s.leave(2000);
        assert(s.isStalled());
        assert(s.virtualTicks(2200) == 1200);
        s.leave(2200);
        assert(!s.isStalled());
        assert(s.totalStallMs() == 1000);
        assert(s.virtualTicks(2200) == 1200);
        assert(s.virtualTicks(2500) == 1500);
        // Monotonic guard even if raw clock jitters backward.
        assert(s.virtualTicks(2400) == 1500);
    }

    // 2. Stale taps, clicks, wheels, and keys during I/O stall are dropped,
    // including press-during-stall -> release-after-stall pairs.
    {
        OnsIoGuardState s;
        assert(s.shouldAllowInput(InputKind::kNone, 0));
        assert(s.shouldAllowInput(InputKind::kMouseButtonDown, 1));
        assert(s.shouldAllowInput(InputKind::kMouseButtonUp, 1));

        s.enter(500);
        // Non-input events (window/audio/timer) always pass through.
        assert(s.shouldAllowInput(InputKind::kNone, 0));
        // Input during stall is dropped.
        assert(!s.shouldAllowInput(InputKind::kMouseButtonDown, 1));
        assert(!s.shouldAllowInput(InputKind::kMouseButtonUp, 1));
        assert(!s.shouldAllowInput(InputKind::kMouseMotion, 0));
        assert(!s.shouldAllowInput(InputKind::kMouseWheel, 0));
        assert(!s.shouldAllowInput(InputKind::kFingerDown, 42));
        assert(!s.shouldAllowInput(InputKind::kFingerMotion, 42));
        assert(!s.shouldAllowInput(InputKind::kFingerUp, 42));
        assert(!s.shouldAllowInput(InputKind::kKeyDown, 13));
        assert(!s.shouldAllowInput(InputKind::kKeyUp, 13));
        assert(!s.shouldAllowInput(InputKind::kControllerDown, 0));
        assert(!s.shouldAllowInput(InputKind::kControllerUp, 0));
        // Press during stall, release AFTER stall -> release must also be dropped!
        assert(!s.shouldAllowInput(InputKind::kMouseButtonDown, 2));
        assert(!s.shouldAllowInput(InputKind::kKeyDown, 32));
        assert(!s.shouldAllowInput(InputKind::kFingerDown, 99));
        s.leave(1500);

        assert(!s.shouldAllowInput(InputKind::kMouseButtonUp, 2));
        assert(!s.shouldAllowInput(InputKind::kKeyUp, 32));
        assert(!s.shouldAllowInput(InputKind::kFingerUp, 99));

        // Fresh input after stall works immediately.
        assert(s.shouldAllowInput(InputKind::kMouseButtonDown, 2));
        assert(s.shouldAllowInput(InputKind::kMouseButtonUp, 2));
        assert(s.shouldAllowInput(InputKind::kKeyDown, 32));
        assert(s.shouldAllowInput(InputKind::kKeyUp, 32));
    }

    // 3. Pre-stall held modifier (Ctrl/Shift) release during stall passes through so skip never sticks,
    // while pre-stall normal button/key release during stall is dropped so dialogue never advances.
    {
        OnsIoGuardState s;
        const int64_t kLctrl = 1073742048;
        const int64_t kReturn = 13;
        assert(s.shouldAllowInput(InputKind::kKeyDown, kLctrl, true));
        assert(s.shouldAllowInput(InputKind::kKeyDown, kReturn, false));
        assert(s.shouldAllowInput(InputKind::kMouseButtonDown, 1));

        s.enter(100);
        // Key-repeat of held Ctrl during stall is dropped but does not suppress its release.
        assert(!s.shouldAllowInput(InputKind::kKeyDown, kLctrl, true));
        // Pre-stall Ctrl release during stall is allowed to clear ctrl_pressed_status.
        assert(s.shouldAllowInput(InputKind::kKeyUp, kLctrl, true));
        // Duplicate Ctrl release during stall is dropped.
        assert(!s.shouldAllowInput(InputKind::kKeyUp, kLctrl, true));
        // Pre-stall Return and left-click releases during stall are dropped (would skip dialogue).
        assert(!s.shouldAllowInput(InputKind::kKeyUp, kReturn, false));
        assert(!s.shouldAllowInput(InputKind::kMouseButtonUp, 1));
        // A modifier pressed DURING stall has its release dropped (was never delivered to engine).
        assert(!s.shouldAllowInput(InputKind::kKeyDown, kLctrl, true));
        assert(!s.shouldAllowInput(InputKind::kKeyUp, kLctrl, true));
        s.leave(900);
    }

    std::puts("ONS_IO_GUARD_TESTS_OK");
    return 0;
}
'''


def main() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "test_ons_io_guard.cpp"
        exe = Path(tmp) / "test_ons_io_guard"
        src.write_text(TEST_CPP, encoding="utf-8")
        subprocess.run(
            ["g++", "-std=c++11", "-Wall", "-Wextra", "-Werror", f"-I{HEADER_DIR}", str(src), "-o", str(exe)],
            check=True,
        )
        subprocess.run([str(exe)], check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

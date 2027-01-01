#!/usr/bin/env python3
"""Validate the fixed ONScripterYuri fork baseline and host bridge."""

from __future__ import annotations

import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
BASELINE = "08f744b31cc1907b66a15f0402e62321a131ed81"


def require(path: str, markers: tuple[str, ...]) -> None:
    text = (ROOT / path).read_text(encoding="utf-8")
    if any(marker not in text for marker in markers):
        raise SystemExit(f"RPG_RUNTIME_SOURCE_CONTRACT_INVALID:{path}")


def main() -> int:
    manifest = json.loads((ROOT / "retrom-fork.json").read_text(encoding="utf-8"))
    expected = {
        "schemaVersion": 1,
        "forkRepository": "https://github.com/retrom-project/OnscripterYuri",
        "defaultBranch": "retrom/0.7.7beta",
        "upstreamMirrorBranch": "master",
        "upstreams": [
            {
                "role": "engine",
                "repository": "https://github.com/YuriSizuku/OnscripterYuri",
                "refType": "TAG",
                "ref": "v0.7.7beta",
                "commit": BASELINE,
            }
        ],
        "releaseTagPattern": (
            r"^retrom-core-0\.7\.7beta-r[1-9][0-9]*"
            r"(-rc\.[1-9][0-9]*)?$"
        ),
        "adapterAbi": "ons-content-io-v1",
        "releaseAssets": [
            "onsyuri.js", "onsyuri.wasm", "cjk-font.otf", "FONT-OFL.txt",
            "COPYING", "rpg-runtime-release.json",
        ],
    }
    if manifest != expected:
        raise SystemExit("RPG_RUNTIME_FORK_MANIFEST_INVALID")
    require("src/onsyuri/ONScripter.h", (
        "saveGameForHost", "loadGameForHost", "setHostPaused",
        "setHostRestoreSlot", "applyHostRestore", "isHostReady",
        "isHostCheckpointReady", "storeHostWaitFile", "loadHostWaitState",
        "setCjkFontFile", "initTextHookFromHost",
    ))
    require("src/onsyuri/ONScripter_command.cpp", (
        "ONScripter::saveGameForHost", "ONScripter::loadGameForHost",
        "ONScripter::isHostCheckpointReady", "if (!isHostCheckpointReady()) return -1;",
        "applyHostRestore();", "emscripten_force_exit(0);",
    ))
    require("src/onsyuri/onscripter_main.cpp", (
        "onsyuri_host_save", "onsyuri_host_load", "onsyuri_host_set_paused",
        "onsyuri_host_is_ready", "onsyuri_host_did_restore_fail",
        "onsyuri_host_set_restore_slot", "onsyuriHostReady",
        "onsyuri_host_checkpoint_ready",
        "onsyuri_host_flush_save_data",
        "onsyuri_host_stop",
        "setCjkFontFile", "initTextHookFromHost", "-cjk-font",
    ))
    require("src/onsyuri/ONScripter_event.cpp", (
        "while ( host_paused ) SDL_Delay(10);", "mouseOverCheck(x, y);",
        "else if ( (event_mode & WAIT_BUTTON_MODE) &&\n"
        "                  horizontalButtonNavigation(event->keysym.sym)",
        "(!getenter_flag || current_over_button != -1)",
        "SDLK_RETURN,            /* A */", "SDLK_LEFT,              /* DPAD_LEFT */",
    ))
    require("src/onsyuri/ONScripter_sound.cpp", (
        "#if !defined(WEB)\n    unsigned long length = script_h.cBR->getFileLength( filename );",
        "playVideoWeb(absolute_filename, click_flag, loop_flag);",
    ))
    require("src/onsyuri/ons_content_web.cpp", (
        "ons-content-io-v1", "fopencookie", "ons_content_try_read",
        "EM_ASYNC_JS(int, ons_content_read", "OnsWebIoScope",
    ))
    require("src/onsyuri/ons_io_guard.h", (
        "OnsIoGuardState", "onsGetTicks", "onsWebInstallIoGuard", "OnsWebIoScope",
    ))
    require("src/onsyuri/ons_io_guard.cpp", (
        "SDL_SetEventFilter", "onsWebEventFilter", "onsyuri_host_io_stall_ms",
    ))
    require("src/onsyuri/ons_text_hook.h", (
        "kUtf8ShiftOut", "kUtf8ShiftIn", "TextHookTable",
        "RewriteDialogueLine", "RewriteScriptDialogueLine",
    ))
    require("src/onsyuri/ons_text_hook.cpp", (
        "'R', 'T', 'X', 'T', 'T', 'H', 'K', '1'",
        "onsyuri_web_text_hook_byte_length",
        "onsyuri_web_text_hook_copy_bytes",
        "onsyuri_host_text_hook_abi",
        "ArrayBuffer.isView(raw)",
        "[object ArrayBuffer]",
    ))
    require("src/onsyuri/FontInfo.h", (
        "cjk_font_path", "cjk_font_priority", "ttf_fallback",
    ))
    require("src/onsyuri/FontInfo.cpp", (
        "FontInfo::cjk_font_path", "FontInfo::cjk_font_priority",
        "FontInfo::ensureFallbackFont",
    ))
    require("src/onsyuri/ScriptHandler.h", (
        "checkClickstrUtf8", "STRING_BUFFER_LENGTH",
    ))
    require(".github/rpg-runtime/build-web.sh", (
        "cjk-font.otf", "FONT-OFL.txt",
        "faa6c9df652116dde789d351359f3d7e5d2285a2b2a1f04a2d7244df706d5ea9",
        "6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2",
    ))
    require("CMakeLists.txt", (
        "-sEXIT_RUNTIME=1", "src/onsyuri/ons_content_web.cpp",
        "src/onsyuri/ons_io_guard.cpp",
        "src/onsyuri/ons_text_hook.cpp",
    ))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

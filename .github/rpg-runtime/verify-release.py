#!/usr/bin/env python3
"""Validate ONScripterYuri browser assets and emit release metadata."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path


TAG = re.compile(r"^retrom-core-0\.7\.7beta-r[1-9][0-9]*(-rc\.[1-9][0-9]*)?$")
COMMIT = re.compile(r"^[0-9a-f]{40}$")
BUNDLED_CJK_FONT = (
    8_331_336,
    "faa6c9df652116dde789d351359f3d7e5d2285a2b2a1f04a2d7244df706d5ea9",
)
BUNDLED_CJK_LICENSE = (
    4_301,
    "6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2",
)


def digest(path: Path) -> str:
    value = hashlib.sha256()
    with path.open("rb") as source:
        while chunk := source.read(1024 * 1024):
            value.update(chunk)
    return value.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--repository", required=True)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--commit", required=True)
    args = parser.parse_args()
    if TAG.fullmatch(args.tag) is None or COMMIT.fullmatch(args.commit) is None:
        raise SystemExit("RPG_RUNTIME_RELEASE_IDENTITY_INVALID")

    js_path = args.output / "onsyuri.js"
    wasm_path = args.output / "onsyuri.wasm"
    cjk_font_path = args.output / "cjk-font.otf"
    cjk_license_path = args.output / "FONT-OFL.txt"
    license_path = args.output / "COPYING"
    if js_path.is_symlink() or not js_path.is_file() or js_path.stat().st_size < 150_000:
        raise SystemExit("RPG_RUNTIME_RELEASE_JS_INVALID")
    if wasm_path.is_symlink() or not wasm_path.is_file() or wasm_path.stat().st_size < 4_000_000:
        raise SystemExit("RPG_RUNTIME_RELEASE_WASM_INVALID")
    if wasm_path.read_bytes()[:8] != b"\x00asm\x01\x00\x00\x00":
        raise SystemExit("RPG_RUNTIME_RELEASE_WASM_INVALID")
    if (cjk_font_path.is_symlink() or not cjk_font_path.is_file()
            or cjk_font_path.stat().st_size != BUNDLED_CJK_FONT[0]
            or cjk_font_path.read_bytes()[:4] != b"OTTO"
            or digest(cjk_font_path) != BUNDLED_CJK_FONT[1]):
        raise SystemExit("RPG_RUNTIME_RELEASE_CJK_FONT_INVALID")
    if (cjk_license_path.is_symlink() or not cjk_license_path.is_file()
            or cjk_license_path.stat().st_size != BUNDLED_CJK_LICENSE[0]
            or digest(cjk_license_path) != BUNDLED_CJK_LICENSE[1]):
        raise SystemExit("RPG_RUNTIME_RELEASE_CJK_LICENSE_INVALID")
    if license_path.is_symlink() or not license_path.is_file() or license_path.stat().st_size < 10_000:
        raise SystemExit("RPG_RUNTIME_RELEASE_LICENSE_INVALID")
    javascript = js_path.read_text(encoding="utf-8")
    if any(marker not in javascript for marker in (
        "_onsyuri_host_save", "_onsyuri_host_load", "_onsyuri_host_set_paused",
        "_onsyuri_host_is_ready", "_onsyuri_host_set_restore_slot",
        "_onsyuri_host_checkpoint_ready", "_onsyuri_host_flush_save_data",
        "_onsyuri_host_stop", "_onsyuri_host_text_hook_abi",
    )):
        raise SystemExit("RPG_RUNTIME_RELEASE_BRIDGE_INVALID")

    assets = [
        {"filename": path.name, "observedSha256": digest(path), "sizeBytes": path.stat().st_size}
        for path in (js_path, wasm_path, cjk_font_path, cjk_license_path, license_path)
    ]
    metadata = {
        "adapterAbi": "ons-content-io-v1",
        "assets": assets,
        "commit": args.commit,
        "digestPolicy": "OBSERVED_CACHE_INTEGRITY_ONLY",
        "repository": args.repository,
        "schemaVersion": 1,
        "sourceCommits": {"engine": "08f744b31cc1907b66a15f0402e62321a131ed81"},
        "tag": args.tag,
    }
    (args.output / "rpg-runtime-release.json").write_text(
        json.dumps(metadata, ensure_ascii=True, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
output=${1:?output directory is required}
mkdir -p "$output"
output=$(cd "$output" && pwd)

# Pinned static OFL Noto Sans SC Regular (matching kirikiroid2-web provenance).
CJK_FONT_URL="https://raw.githubusercontent.com/notofonts/noto-cjk/f8d157532fbfaeda587e826d4cd5b21a49186f7c/Sans/SubsetOTF/SC/NotoSansSC-Regular.otf"
CJK_FONT_SHA256="faa6c9df652116dde789d351359f3d7e5d2285a2b2a1f04a2d7244df706d5ea9"
CJK_LICENSE_URL="https://raw.githubusercontent.com/notofonts/noto-cjk/f8d157532fbfaeda587e826d4cd5b21a49186f7c/Sans/LICENSE"
CJK_LICENSE_SHA256="6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2"

font_cache_dir=${FONT_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/onsyuri-runtime}
mkdir -p "$font_cache_dir"

sha256_file() {
  sha256sum "$1" | awk '{print $1}'
}

resolve_verified_font_asset() {
  local cache_name=$1
  local expected_sha=$2
  local url=$3
  local sibling_name=$4
  local dest=$5
  local cached="$font_cache_dir/$cache_name"

  if [[ -f "$cached" && "$(sha256_file "$cached")" == "$expected_sha" ]]; then
    install -m 0644 "$cached" "$dest"
    return 0
  fi

  local candidate
  for candidate in \
    "${XDG_CACHE_HOME:-$HOME/.cache}/kirikiroid2-runtime/$cache_name" \
    "${XDG_CACHE_HOME:-$HOME/.cache}/kirikiroid2-runtime/$sibling_name" \
    "$root/../kirikiroid2-web/ui/cocos-studio/$sibling_name"; do
    if [[ -f "$candidate" && "$(sha256_file "$candidate")" == "$expected_sha" ]]; then
      local tmp_cache="${cached}.tmp.$$"
      cp "$candidate" "$tmp_cache"
      mv -f "$tmp_cache" "$cached"
      install -m 0644 "$cached" "$dest"
      return 0
    fi
  done

  local tmp_dl="${cached}.dl.$$"
  if ! curl -fsSL "$url" -o "$tmp_dl"; then
    rm -f "$tmp_dl"
    return 1
  fi
  if [[ "$(sha256_file "$tmp_dl")" != "$expected_sha" ]]; then
    echo "ONS_CJK_FONT_DIGEST_MISMATCH:$cache_name" >&2
    rm -f "$tmp_dl"
    return 1
  fi
  mv -f "$tmp_dl" "$cached"
  install -m 0644 "$cached" "$dest"
}

docker run --rm \
  --platform linux/amd64 \
  --hostname rpg-runtime-ons \
  --user "$(id -u):$(id -g)" \
  --env EMSDK_HOME=/emsdk \
  --env EMSDK_QUIET=1 \
  --env HOME=/tmp/ons-home \
  --volume "$root:/source" \
  --workdir /source/script \
  emscripten/emsdk@sha256:af45409f3199d88db4b1b03af0098532c8fb33a375ac257463eeb0a622870d06 \
  bash -c 'mkdir -p "$HOME" /source/build_web && export EMSDK_HOME=/emsdk && BUILD_TYPE=MinSizeRel TARGETS=all bash -e -o pipefail ./cross_web.sh'

install -m 0644 "$root/build_web/onsyuri.js" "$output/onsyuri.js"
install -m 0644 "$root/build_web/onsyuri.wasm" "$output/onsyuri.wasm"
resolve_verified_font_asset "cjk-font.otf" "$CJK_FONT_SHA256" "$CJK_FONT_URL" "NotoSansSC-Regular.otf" "$output/cjk-font.otf"
resolve_verified_font_asset "FONT-OFL.txt" "$CJK_LICENSE_SHA256" "$CJK_LICENSE_URL" "NotoSansSC-Regular.LICENSE.txt" "$output/FONT-OFL.txt"
install -m 0644 "$root/src/onsyuri/COPYING" "$output/COPYING"

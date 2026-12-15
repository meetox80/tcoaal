#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
zig="${ZIG:-$root/_deps/zig/zig}"
jobs="${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu)}"
version=3.4.22
src_sha=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
dmg_sha=9f5e89a9280b25ed82fc74f647d56fc75e5aac10da3e79851db43c9725365231
deps="$root/_deps/sdl"
base="https://github.com/libsdl-org/SDL/releases/download/release-$version"
targets=("${@:-x86_64-linux-gnu.2.28 aarch64-linux-gnu.2.28 x86_64-linux-musl aarch64-linux-musl x86_64-windows-gnu aarch64-windows-gnu}")
mkdir -p "$deps"
cd "$deps"

fetch() {
  [ -f "$deps/$1" ] || { curl -fL -o "$deps/$1.part" "$base/$1" && mv "$deps/$1.part" "$deps/$1"; }
  echo "$2  $deps/$1" | sha256sum -c --quiet || { rm -f "$deps/$1"; exit 1; }
}

fetch "SDL3-$version.tar.gz" "$src_sha"
[ -d "$deps/src" ] || { mkdir "$deps/src" && tar -xzf "$deps/SDL3-$version.tar.gz" -C "$deps/src" --strip-components=1; }

if [ ! -f "$deps/macos/libSDL3.dylib" ]; then
  fetch "SDL3-$version.dmg" "$dmg_sha"
  rm -rf "$deps/dmg" && mkdir -p "$deps/dmg" "$deps/macos"
  7z x -y -o"$deps/dmg" "$deps/SDL3-$version.dmg" >/dev/null || true
  lib="$(find "$deps/dmg" -path '*macos-arm64_x86_64*' -path '*Versions/A/SDL3' -type f | head -1)"
  [ -n "$lib" ] || { echo "no macOS library in SDL3-$version.dmg"; exit 1; }
  cp "$lib" "$deps/macos/libSDL3.dylib"
  rm -rf "$deps/dmg"
fi

headers="$deps/linux-headers"
if [ ! -d "$headers" ]; then
  mkdir -p "$headers.part"
  for h in X11 xkbcommon libdecor-0 pulse alsa; do
    [ -d "/usr/include/$h" ] && cp -rL "/usr/include/$h" "$headers.part/"
  done
  cp -L /usr/include/wayland-*.h "$headers.part/"
  mv "$headers.part" "$headers"
fi

for t in ${targets[@]}; do
  out="$deps/$t"
  [ -f "$out/lib/libSDL3.a" ] && continue
  tools="$deps/tools/$t"
  mkdir -p "$tools"
  extra=""
  system=Windows
  case "$t" in *linux*) system=Linux; extra="-isystem $headers" ;; esac
  printf '#!/bin/sh\nexec "%s" cc -target %s %s "$@"\n' "$zig" "$t" "$extra" >"$tools/cc"
  printf '#!/bin/sh\nexec "%s" c++ -target %s %s "$@"\n' "$zig" "$t" "$extra" >"$tools/cxx"
  printf '#!/bin/sh\nexec "%s" ar "$@"\n' "$zig" >"$tools/ar"
  printf '#!/bin/sh\nexec "%s" ranlib "$@"\n' "$zig" >"$tools/ranlib"
  printf '#!/bin/sh\nexec "%s" rc "$@"\n' "$zig" >"$tools/rc"
  chmod +x "$tools"/*
  cmake -G Ninja -S "$deps/src" -B "$deps/build/$t" -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_INSTALL_PREFIX="$out" -DCMAKE_INSTALL_LIBDIR=lib \
    -DCMAKE_SYSTEM_NAME=$system -DCMAKE_SYSTEM_PROCESSOR="${t%%-*}" \
    -DCMAKE_C_COMPILER="$tools/cc" -DCMAKE_CXX_COMPILER="$tools/cxx" -DCMAKE_AR="$tools/ar" -DCMAKE_RANLIB="$tools/ranlib" -DCMAKE_RC_COMPILER="$tools/rc" \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL_DOCS=OFF -DSDL_GPU=OFF -DSDL_VULKAN=OFF -DSDL_CAMERA=OFF \
    -DSDL_JOYSTICK=OFF -DSDL_HAPTIC=OFF -DSDL_HIDAPI=OFF -DSDL_SENSOR=OFF -DSDL_DEPS_SHARED=ON -DSDL_JACK=OFF -DSDL_SNDIO=OFF -DSDL_PIPEWIRE=OFF \
    -DSDL_KMSDRM=OFF -DSDL_OPENVR=OFF -DSDL_UNIX_CONSOLE_BUILD=OFF >"$deps/build-$t.log" 2>&1 \
    && cmake --build "$deps/build/$t" -j"$jobs" >>"$deps/build-$t.log" 2>&1 && cmake --install "$deps/build/$t" >>"$deps/build-$t.log" 2>&1 \
    || { tail -25 "$deps/build-$t.log"; exit 1; }
  echo "built SDL $version for $t"
done

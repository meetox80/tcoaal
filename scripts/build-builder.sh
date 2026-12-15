#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
zig="${ZIG:-$root/_deps/zig/zig}"
engines_dir="${ENGINES_DIR:-$root/build}"
jobs="${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)}"
engines=("psp/EBOOT.PBP:embedded_psp_eboot" "vita/eboot.bin:embedded_vita_eboot" "vita/param.sfo:embedded_vita_sfo"
  "3ds/tcoaal.3dsx:embedded_3ds_engine" "3ds/tcoaal.cia:embedded_3ds_cia" "wii/tcoaal.dol:embedded_wii_dol" "wiiu/tcoaal.rpx:embedded_wiiu_rpx"
  "ps2/tcoaal.elf:embedded_ps2_elf" "ps3/EBOOT.BIN:embedded_ps3_eboot" "xenon/xenon.elf:embedded_xenon_elf")
optional=("ps1/tcoaal.exe:embedded_ps1_exe")
arts=("psp.png:embedded_psp_art" "vita.png:embedded_vita_art" "3ds.png:embedded_3ds_art" "wii.png:embedded_wii_art" "wiiu.png:embedded_wiiu_art"
  "ps2.png:embedded_ps2_art" "ds3.png:embedded_ps3_art" "x360.png:embedded_xenon_art")
pads=(psp vita 3ds wii wiiu ps2 ps3 xbox360)
src="$root/tools/builder"
sdl="$root/_deps/sdl"
out="$root/build/builder"
gen="$out/gen"
mkdir -p "$gen/gui"
rm -f "$gen"/embedded_*.c "$gen"/gui/embedded_*.c
for pair in "${engines[@]}"; do
  [ -f "$engines_dir/${pair%%:*}" ] || { echo "engine not found: $engines_dir/${pair%%:*} (run make engines first)"; exit 1; }
done
cc -O2 -o "$gen/embed" "$src/tools/embed.c"
for pair in "${engines[@]}"; do
  "$gen/embed" "$engines_dir/${pair%%:*}" "$gen/${pair##*:}.c" "${pair##*:}"
done
for pair in "${optional[@]}"; do
  if [ -f "$engines_dir/${pair%%:*}" ]; then
    "$gen/embed" "$engines_dir/${pair%%:*}" "$gen/${pair##*:}.c" "${pair##*:}"
  else
    printf '#include <stddef.h>\nconst unsigned char %s[1] = {0};\nconst size_t %s_size = 0;\n' "${pair##*:}" "${pair##*:}" > "$gen/${pair##*:}.c"
  fi
done
for pair in "${arts[@]}"; do
  "$gen/embed" "$src/art/${pair%%:*}" "$gen/${pair##*:}.c" "${pair##*:}"
done
"$gen/embed" "$src/gui/font/Faustina-Regular.ttf" "$gen/gui/embedded_font.c" embedded_font
for pad in "${pads[@]}"; do
  "$gen/embed" "$src/gui/art/$pad.png" "$gen/gui/embedded_pad_$pad.c" "embedded_pad_$pad"
done
targets=("${@:-x86_64-linux-gnu aarch64-linux-gnu x86_64-linux-musl aarch64-linux-musl x86_64-windows-gnu aarch64-windows-gnu x86_64-macos aarch64-macos}")
for t in ${targets[@]}; do
  zt="$t"
  case "$t" in *-linux-gnu) zt="$t.2.28" ;; esac
  name="tcoaal-builder-$t"
  window=0
  [ -f "$sdl/$zt/lib/libSDL3.a" ] && window=1
  defs=(-D_DEFAULT_SOURCE -D_FILE_OFFSET_BITS=64 -DMINIZ_NO_STDIO)
  incs=(-I"$src/src" -I"$src/third_party")
  files=("$src"/src/*.c "$src/third_party/miniz.c" "$gen"/embedded_*.c)
  if [ "$window" = 1 ]; then
    defs+=(-DTB_GUI)
    incs+=(-I"$src/gui" -I"$sdl/$zt/include")
    files+=("$src"/gui/*.c "$gen"/gui/embedded_*.c)
  else
    echo "no SDL for $t in $sdl (run scripts/setup-sdl.sh): building $t without its window"
  fi
  objs="$out/obj/$t"
  rm -rf "$objs"
  mkdir -p "$objs"
  export zig zt objs
  export DEFS="${defs[*]}" INCS="${incs[*]}"
  printf '%s\n' "${files[@]}" | xargs -P "$jobs" -I{} sh -c 'f={}; n=$(basename "$f" .c); "$zig" cc -c -target "$zt" -std=gnu99 -O2 $DEFS $INCS "$f" -o "$objs/$n.o"'
  case "$t" in
    *windows*)
      name="$name.exe"
      libs="-lm -lole32 -lshell32 -luser32 -lgdi32 -ladvapi32 -luuid"
      [ "$window" = 1 ] && libs="-lSDL3 -lm -lkernel32 -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 -lversion -luuid -ladvapi32 -lsetupapi -lshell32"
      "$zig" cc -target "$zt" -s "$objs"/*.o -L"$sdl/$zt/lib" $libs -o "$out/$name"
      rm -f "$out/${name%.exe}.pdb"
      ;;
    *-linux-musl)
      if [ "$window" = 1 ]; then
        "$zig" build-exe -target "$zt" -dynamic -lc -fstrip -femit-bin="$out/$name" "$objs"/*.o -L"$sdl/$zt/lib" -lSDL3 -lm -lpthread
      else
        "$zig" cc -target "$zt" -static -s "$objs"/*.o -lm -lpthread -o "$out/$name"
      fi
      ;;
    *-linux-gnu)
      libs="-lm -lpthread"
      [ "$window" = 1 ] && libs="-lSDL3 -lm -lpthread -ldl"
      "$zig" cc -target "$zt" -s "$objs"/*.o -L"$sdl/$zt/lib" $libs -o "$out/$name"
      ;;
    *)
      "$zig" cc -target "$zt" -s "$objs"/*.o -lm -o "$out/$name"
      ;;
  esac
  rm -rf "$objs"
  echo "built $out/$name"
done
rm -rf "$out/obj"

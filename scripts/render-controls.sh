#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="$root/tools/builder/gui/art"
longest=1000
for tool in resvg magick python3; do
  command -v "$tool" >/dev/null || { echo "$tool is needed to render the controls pictures"; exit 1; }
done
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"
for pair in psp:psp vita:vita 3ds:3ds wii:wii-remote wiiu:wiiu-gamepad ps2:ps2 ps3:ps3 xbox360:xbox360; do
  target="${pair%%:*}"
  svg="$root/.github/controls/${pair##*:}-light.svg"
  python3 -I - "$svg" "$work/$target.svg" <<'PY'
import re, sys
src = open(sys.argv[1], encoding="utf-8").read()
start = src.index("<svg", src.index(">") + 1)
depth, end = 0, start
for m in re.finditer(r"<svg\b|</svg>", src[start:]):
    depth += 1 if m.group(0) == "<svg" else -1
    if depth == 0:
        end = start + m.end()
        break
art = src[start:end]
tag = re.match(r"<svg\b[^>]*>", art).group(0)
width = re.search(r'\swidth="([\d.]+)"', tag).group(1)
height = re.search(r'\sheight="([\d.]+)"', tag).group(1)
box = re.search(r'\sviewBox="([^"]+)"', tag).group(1)
inner = art[len(tag):]
style = re.search(r"<style>.*?</style>", src, re.S).group(0)
open(sys.argv[2], "w", encoding="utf-8").write(
    f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="{width}" height="{height}" viewBox="0 0 {width} {height}">'
    f'{style}<svg x="0" y="0" width="{width}" height="{height}" viewBox="{box}">{inner}</svg>'
)
PY
  turn=0
  [ "$target" = wii ] && turn=-90
  resvg --quiet --width 2400 "$work/$target.svg" "$work/$target.png"
  magick "$work/$target.png" -trim +repage -rotate "$turn" -filter Lanczos -resize "${longest}x${longest}>" "$out/$target.png"
  echo "rendered $out/$target.png"
done

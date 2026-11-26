#!/bin/sh
# Screenshot of the IRIX guest as its display shows it: the iris monitor's
# `screen shot` (the same compositor as the emulator's window, every visual
# decoded, the guest's gamma applied), cropped to Xsgi's 1280x1024 (iris
# reports 1282 columns).
#
#   tools/irix-shot.sh [out.png]      default: ignore/shots/screen.png
#
# Needs ImageMagick (magick) on the host.
ROOT=`cd "\`dirname "$0"\`/.." && pwd`
OUT=${1:-$ROOT/ignore/shots/screen.png}
mkdir -p "`dirname "$OUT"`"
case "$OUT" in /*) ABS=$OUT ;; *) ABS=`pwd`/$OUT ;; esac
python3 "$ROOT/tools/mon.py" "screen shot $ABS.full.png" > /dev/null || exit 1
magick "$ABS.full.png" -crop 1280x1024+0+0 +repage "$ABS" && rm -f "$ABS.full.png" || exit 1
echo "$OUT"

#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
OUT=.pio/previews
mkdir -p "$OUT" docs/images
if [ ! -d .pio/libdeps/native/ArduinoJson ]; then pio pkg install -e native; fi
clang -std=gnu11 -O1 -Ilib/qrcode/src -c lib/qrcode/src/qrcodegen.c -o "$OUT/qrcodegen.o"
clang++ -std=gnu++17 -O1 -Wall -Wextra \
  -Isrc -Isrc/eink -Ilib/core/include -Ilib/qrcode/src -I.pio/libdeps/native/ArduinoJson/src \
  tools/render_previews.cpp src/eink/eink_font.cpp src/eink/eink_layout.cpp src/eink/eink_raster.cpp \
  src/eink/eink_qr.cpp src/eink/fonts/eink_font_*.cpp lib/core/src/timeutil.cpp lib/core/src/lunar.cpp \
  lib/core/src/weather.cpp lib/core/src/wifi_qr.cpp "$OUT/qrcodegen.o" -o "$OUT/render_previews"
"$OUT/render_previews" docs/images
python3 tools/frame_previews.py
rm -f docs/images/*.ppm

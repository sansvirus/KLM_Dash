#!/bin/sh
# Builds the KLM Dash phone app (web app, Bluetooth LE to the ECU-side KLM gateway).
# Usage: tools/phoneapp/build.sh [output dir]   (needs python3 + pip package ziglang, git)
# Same real UI as the simulator (tools/websim), 800x480 layout, plus the radio packet decoder.
# Serve the output directory over HTTPS (Web Bluetooth needs a secure page), e.g. GitHub Pages.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT=${1:-"$ROOT/build_phoneapp"}
mkdir -p "$OUT"
LV="$ROOT/build_websim/lvgl"
[ -d "$LV" ] || git clone -q --depth 1 -b v9.2.2 https://github.com/lvgl/lvgl.git "$LV"
LVGL_SRC=$(find "$LV/src" -name '*.c')
python3 -m ziglang cc -target wasm32-wasi -mexec-model=reactor -O2 -w -DLV_CONF_INCLUDE_SIMPLE \
	-I "$ROOT/tools/websim/stub" -I "$LV" -I "$ROOT/main" -I "$ROOT/components/klm_protocol/include" -I "$ROOT/test/stubs" \
	"$HERE/phone.c" "$ROOT"/main/actions.c "$ROOT"/main/settings.c "$ROOT"/main/dash_state.c \
	"$ROOT"/main/channels.c "$ROOT"/main/layout.c "$ROOT"/main/lang.c "$ROOT"/main/radio_link.c "$ROOT"/main/boot_logo.c \
	"$ROOT"/main/fonts/*.c "$ROOT"/components/klm_protocol/klm_protocol.c "$ROOT"/components/klm_protocol/speeduino_can.c \
	"$ROOT"/components/klm_protocol/radio_format.c $LVGL_SRC \
	-s -Wl,-z,stack-size=1048576 -lm -o "$OUT/klm_dash_phone.wasm"
cp "$HERE/index.html" "$HERE/manifest.webmanifest" "$HERE/sw.js" "$HERE/icon.svg" "$HERE/icon-192.png" "$HERE/icon-512.png" "$OUT/"
# cache name changes with the build, so an updated app replaces the offline copy
V=$(sha256sum "$OUT/klm_dash_phone.wasm" "$OUT/index.html" | sha256sum | cut -c1-12)
sed -i "s/__BUILD__/$V/" "$OUT/sw.js"
echo "built $OUT (klm_dash_phone.wasm $(wc -c < "$OUT/klm_dash_phone.wasm") bytes, cache $V)"

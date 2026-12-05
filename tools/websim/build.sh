#!/bin/sh
# Builds the browser simulator (WebAssembly) from the real UI code.
# Usage: tools/websim/build.sh [output dir]   (needs python3 + pip package ziglang, git)
# Writes klm_dash_800.wasm (S3 boards) and klm_dash_1024.wasm (ESP32-P4 7B) next to index.html.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT=${1:-"$ROOT/build_websim"}
mkdir -p "$OUT"
[ -d "$OUT/lvgl" ] || git clone -q --depth 1 -b v9.2.2 https://github.com/lvgl/lvgl.git "$OUT/lvgl"
LVGL_SRC=$(find "$OUT/lvgl/src" -name '*.c')
for variant in 800 1024; do
	DEFS=""
	[ "$variant" = 1024 ] && DEFS="-DPREVIEW_P4"
	python3 -m ziglang cc -target wasm32-wasi -mexec-model=reactor -O2 -w $DEFS -DLV_CONF_INCLUDE_SIMPLE \
		-I "$HERE/stub" -I "$OUT/lvgl" -I "$ROOT/main" -I "$ROOT/components/klm_protocol/include" -I "$ROOT/test/stubs" \
		"$HERE/websim.c" "$ROOT"/main/actions.c "$ROOT"/main/settings.c "$ROOT"/main/dash_state.c \
		"$ROOT"/main/channels.c "$ROOT"/main/layout.c "$ROOT"/main/lang.c "$ROOT"/main/boot_logo.c "$ROOT"/main/fonts/*.c \
		"$ROOT"/components/klm_protocol/klm_protocol.c "$ROOT"/components/klm_protocol/speeduino_can.c "$ROOT"/components/klm_protocol/epic_can.c $LVGL_SRC \
		-s -Wl,-z,stack-size=1048576 -lm -o "$OUT/klm_dash_$variant.wasm"
	echo "built $OUT/klm_dash_$variant.wasm ($(wc -c < "$OUT/klm_dash_$variant.wasm") bytes)"
done
cp "$HERE/index.html" "$OUT/index.html"

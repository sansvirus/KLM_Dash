#!/bin/sh
# Renders the real UI (main/ui.c, demo mode) on a PC with LVGL 9.2.2 and saves 800x480 PNGs.
# Usage: [KLMDASH=pages.klmdash] tools/preview/preview.sh [--p4] [output dir]   (needs gcc, git, python3 + Pillow)
#   --p4: the ESP32-P4 7B board (1024x600) instead of the 800x480 S3 boards
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
DEFS=""
if [ "$1" = "--p4" ]; then DEFS="-DPREVIEW_P4"; shift; fi
OUT=${1:-"$ROOT/build_preview"}
mkdir -p "$OUT"
[ -d "$OUT/lvgl" ] || git clone -q --depth 1 -b v9.2.2 https://github.com/lvgl/lvgl.git "$OUT/lvgl"
gcc -std=gnu11 -O1 -w $DEFS -DLV_CONF_INCLUDE_SIMPLE -I "$HERE/stub" -I "$OUT/lvgl" -I "$ROOT/main" \
	-I "$ROOT/components/klm_protocol/include" -I "$ROOT/components/klm_pclink/include" -I "$ROOT/test/stubs" "$HERE/preview.c" \
	"$ROOT"/main/actions.c "$ROOT"/main/settings.c "$ROOT"/main/dash_state.c "$ROOT"/main/channels.c \
	"$ROOT"/main/layout.c "$ROOT"/main/lang.c "$ROOT"/main/boot_logo.c "$ROOT"/main/fonts/*.c "$ROOT"/main/pc_link_server.c "$ROOT"/components/klm_pclink/klm_pclink.c "$ROOT"/components/klm_protocol/klm_protocol.c "$ROOT"/components/klm_protocol/speeduino_can.c "$ROOT"/components/klm_protocol/epic_can.c $(find "$OUT/lvgl/src" -name '*.c') \
	-lm -o "$OUT/preview" 2>/dev/null
cd "$OUT" && ./preview
python3 -c "
from PIL import Image
import glob, os
for f in glob.glob('*.ppm'):
    Image.open(f).save(f[:-4] + '.png'); os.remove(f)
"
echo "PNG in $OUT"

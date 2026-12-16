#!/bin/sh
# Preset dashboards for KLM Studio ("Dash prédéfinis"): presets/*.klmdash, presets/index.json and
# presets/*.png (page 1 rendered by the real UI, 800x480, demo values).
# Usage: tools/presets/make_presets.sh   (needs gcc, git, python3 + Pillow; same as tools/preview)
# Copy the presets directory into KLM Studio (resources/presets) after a change.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT="$ROOT/presets"
TMP=$(mktemp -d)
mkdir -p "$OUT"
cd "$ROOT"
gcc -std=gnu11 -Wall -Wextra -Werror -I main -I components/klm_pclink/include -I components/klm_protocol/include -I test/stubs \
	tools/presets/make_presets.c main/settings.c main/layout.c main/actions.c main/lang.c main/channels.c \
	main/pc_link_server.c components/klm_pclink/klm_pclink.c components/klm_protocol/klm_protocol.c -lm -o "$TMP/make_presets"
rm -f "$OUT"/*.klmdash "$OUT"/*.png "$OUT"/index.json
"$TMP/make_presets" "$OUT"
# previews: the preview tool (tools/preview) started from each file
sh tools/preview/preview.sh "$ROOT/build_preview" > "$TMP/preview_build.log"
for f in "$OUT"/*.klmdash; do
	id=$(basename "$f" .klmdash)
	mkdir -p "$TMP/$id"
	(cd "$TMP/$id" && KLMDASH="$f" "$ROOT/build_preview/preview" > /dev/null)
	python3 -c "from PIL import Image; Image.open('$TMP/$id/page1.ppm').save('$OUT/$id.png', optimize=True)"
done
rm -rf "$TMP"
ls -l "$OUT"

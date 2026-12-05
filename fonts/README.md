# Fonts

`ShareTech-Regular.ttf`: Share Tech by Carrois Apostrophe, from Google Fonts
(github.com/google/fonts, `ofl/sharetech`), SIL Open Font License 1.1 (`OFL-ShareTech.txt`).
Used by the round gauges and the dark style ("Sombre").

`main/fonts/font_sharetech_*.c` are generated from it with lv_font_conv 1.5.3:

```sh
npx lv_font_conv@1.5.3 --font fonts/ShareTech-Regular.ttf -r 0x20-0x7E,0xB0 --size 16 --bpp 4 \
    --format lvgl --no-compress --lv-include lvgl.h -o main/fonts/font_sharetech_16.c   # also 22, 30, 40
npx lv_font_conv@1.5.3 --font fonts/ShareTech-Regular.ttf --symbols "0123456789-+.,:NR " --size 56 --bpp 4 \
    --format lvgl --no-compress --lv-include lvgl.h -o main/fonts/font_sharetech_56.c   # also 80 (digits only)
```

`RacingSansOne-Regular.ttf`: Racing Sans One by Pablo Impallari and Rodrigo Fuenzalida, Google Fonts
(`ofl/racingsansone`), SIL OFL 1.1 (`OFL-RacingSansOne.txt`). Only the letters of the "epicEFI" name on
the round rev counter: `--symbols "epicEFI" --size 28` (and 40) -> `main/fonts/font_racing_28.c`, `_40.c`.

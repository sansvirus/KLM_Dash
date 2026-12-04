#pragma once
/* host preview: -DPREVIEW_P4 renders the ESP32-P4 7B board (1024x600) */
#ifdef PREVIEW_P4
#define CONFIG_KLM_BOARD_WAVESHARE_P4_LCD7B 1
#else
#define CONFIG_KLM_BOARD_WAVESHARE_S3_LCD7 1
#endif

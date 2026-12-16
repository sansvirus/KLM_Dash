set(srcs "main.c" "board_common.c" "can_link.c" "dash_state.c" "ui.c" "channels.c" "settings.c" "actions.c" "layout.c" "lang.c" "boot_logo.c" "pc_link.c" "pc_link_server.c" "radio_link.c"
    "fonts/font_sharetech_16.c" "fonts/font_sharetech_22.c" "fonts/font_sharetech_30.c"
    "fonts/font_sharetech_40.c" "fonts/font_sharetech_56.c" "fonts/font_sharetech_80.c"
    "fonts/font_racing_28.c" "fonts/font_racing_40.c")

if(CONFIG_KLM_BOARD_WAVESHARE_P4_LCD7B)
    list(APPEND srcs "board_waveshare_p4_7b.c")
elseif(CONFIG_KLM_BOARD_GUITION_JC8048W550)
    list(APPEND srcs "board_guition_5in.c")
else()
    list(APPEND srcs "board_waveshare_lcd7.c")
endif()

set(extra_requires "")
if(IDF_TARGET STREQUAL "esp32p4")
    list(APPEND extra_requires esp_hosted klm_radio_msg)
endif()

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "."
    REQUIRES klm_protocol klm_pclink nvs_flash esp_lcd esp_driver_i2c esp_driver_gpio esp_driver_ledc driver esp_timer esp_hw_support esp_driver_uart esp_app_format ${extra_requires}
)

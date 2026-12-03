set(srcs "main.c" "board_common.c" "can_link.c" "dash_state.c" "ui.c" "channels.c" "settings.c" "tune_link.c" "ui_tables.c" "actions.c" "layout.c")

if(CONFIG_KLM_BOARD_GUITION_JC8048W550)
    list(APPEND srcs "board_guition_5in.c")
else()
    list(APPEND srcs "board_waveshare_lcd7.c")
endif()

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "."
    REQUIRES klm_protocol nvs_flash esp_lcd esp_driver_i2c esp_driver_gpio driver esp_timer
)

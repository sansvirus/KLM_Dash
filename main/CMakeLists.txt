idf_component_register(
    SRCS "main.c" "board.c" "can_link.c" "dash_state.c" "ui.c"
    INCLUDE_DIRS "."
    REQUIRES klm_protocol esp_lcd esp_driver_i2c esp_driver_gpio driver esp_timer
)

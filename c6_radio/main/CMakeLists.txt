idf_component_register(SRCS "c6_radio.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_hosted esp_wifi nvs_flash esp_event
                       PRIV_REQUIRES klm_radio_msg)

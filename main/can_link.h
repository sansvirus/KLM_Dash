#pragma once

#include "esp_err.h"

/* Starts TWAI at 500 kbit/s and the RX + TX tasks. Must run after the CH422G selected CAN. */
esp_err_t can_link_start(uint32_t base_id);

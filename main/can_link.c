#include "can_link.h"

#include "board.h"
#include "dash_state.h"
#include "settings.h"
#include "driver/twai.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string.h>

static const char* TAG = "can";

#define COMMAND_PERIOD_MS 50 /* 20 Hz, klm_dash.md section 3 */

static uint32_t s_base_id;

static void rx_task(void* arg) {
	(void)arg;
	twai_message_t msg;
	for (;;) {
		if (twai_receive(&msg, pdMS_TO_TICKS(100)) != ESP_OK) {
			continue;
		}
		if (msg.extd || msg.rtr) {
			continue;
		}
		dash_state_on_frame(s_base_id, msg.identifier, msg.data, msg.data_length_code, dash_now_ms());
	}
}

static void handle_bus_state(void) {
	twai_status_info_t st;
	if (twai_get_status_info(&st) != ESP_OK) {
		return;
	}
	switch (st.state) {
	case TWAI_STATE_BUS_OFF:
		dash_state_set_bus_off(true);
		ESP_LOGW(TAG, "bus-off, recovering");
		twai_initiate_recovery();
		break;
	case TWAI_STATE_STOPPED:
		/* recovery finished */
		twai_start();
		dash_state_set_bus_off(false);
		break;
	case TWAI_STATE_RUNNING:
		dash_state_set_bus_off(false);
		break;
	default:
		break;
	}
}

#define EPIC_TICK_MS 5 /* EPIC CAN: requests go out in small groups, never a burst */

static void tx_task(void* arg) {
	(void)arg;
	TickType_t wake = xTaskGetTickCount();
	uint32_t ticks = 0;
	for (;;) {
		vTaskDelayUntil(&wake, pdMS_TO_TICKS(EPIC_TICK_MS));
		if (dash_state_protocol() == ECU_PROTO_EPIC) {
			/* read requests only (0x700 + ecuCanId); never a write to the ECU */
			uint32_t ids[4];
			uint8_t data[4][8];
			const int n = dash_state_epic_requests(dash_now_ms(), ids, data, 4);
			for (int i = 0; i < n; i++) {
				twai_message_t m = { 0 };
				m.identifier = ids[i];
				m.data_length_code = 8;
				memcpy(m.data, data[i], 8);
				dash_state_on_tx(twai_transmit(&m, 0) == ESP_OK);
			}
		}
		if (++ticks % (COMMAND_PERIOD_MS / EPIC_TICK_MS) != 0) {
			continue;
		}
		handle_bus_state();
		if (dash_state_protocol() != ECU_PROTO_KLM) {
			continue; /* Speeduino and EPIC CAN are read-only: no command frame */
		}

		twai_message_t msg = { 0 };
		klm_command_t* cmd = dash_state_command(dash_now_ms());
		msg.identifier = klm_encode_command(cmd, s_base_id, msg.data);
		msg.data_length_code = 8;
		dash_state_on_tx(twai_transmit(&msg, 0) == ESP_OK);
	}
}

esp_err_t can_link_start(uint32_t base_id) {
	s_base_id = base_id;

	twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(BOARD_CAN_TX_GPIO, BOARD_CAN_RX_GPIO, TWAI_MODE_NORMAL);
	g.rx_queue_len = 64;
	g.tx_queue_len = 8;
	twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
	twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();

	ESP_RETURN_ON_ERROR(twai_driver_install(&g, &t, &f), TAG, "twai install");
	ESP_RETURN_ON_ERROR(twai_start(), TAG, "twai start");

	xTaskCreatePinnedToCore(rx_task, "can_rx", 4096, NULL, 10, NULL, 0);
	xTaskCreatePinnedToCore(tx_task, "can_tx", 4096, NULL, 9, NULL, 0);
	ESP_LOGI(TAG, "TWAI 500 kbit/s, KLM base 0x%03lx", (unsigned long)base_id);
	return ESP_OK;
}

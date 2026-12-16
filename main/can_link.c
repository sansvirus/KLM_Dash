#include "can_link.h"

#include "board.h"
#include "dash_state.h"
#include "radio_link.h"
#include "settings.h"
#include "driver/twai.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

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

static void tx_task(void* arg) {
	(void)arg;
	TickType_t wake = xTaskGetTickCount();
	for (;;) {
		vTaskDelayUntil(&wake, pdMS_TO_TICKS(COMMAND_PERIOD_MS));
		handle_bus_state();
		if (dash_state_protocol() == ECU_PROTO_SPEEDUINO) {
			continue; /* read-only: nothing is ever sent on a Speeduino bus */
		}

		twai_message_t msg = { 0 };
		klm_command_t* cmd = dash_state_command(dash_now_ms());
		msg.identifier = klm_encode_command(cmd, s_base_id, msg.data);
		msg.data_length_code = 8;
		if (radio_link_active()) {
			/* by radio: the gateway's klm_dash profile sends B+0x10 at once ("urgent") */
			radio_link_send((uint16_t)msg.identifier, msg.data, 8, true);
			dash_state_on_tx(true);
			continue;
		}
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

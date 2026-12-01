#include "dash_state.h"

#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static SemaphoreHandle_t s_lock;
static klm_ecu_state_t s_ecu;
static klm_command_t s_cmd;
static uint16_t s_latched;
static uint16_t s_held;
static uint32_t s_pulse_until[16];
static uint8_t s_tc_preset;
static bool s_bus_off;
static uint32_t s_tx_count;
static uint32_t s_tx_errors;

uint32_t dash_now_ms(void) {
	return (uint32_t)(esp_timer_get_time() / 1000);
}

void dash_state_init(void) {
	s_lock = xSemaphoreCreateMutex();
	klm_state_init(&s_ecu);
	memset(&s_cmd, 0, sizeof(s_cmd));
}

#define LOCK() xSemaphoreTake(s_lock, portMAX_DELAY)
#define UNLOCK() xSemaphoreGive(s_lock)

void dash_state_on_frame(uint32_t base_id, uint32_t id, const uint8_t* data, uint8_t dlc, uint32_t now_ms) {
	LOCK();
	klm_decode(&s_ecu, base_id, id, data, dlc, now_ms);
	UNLOCK();
}

static uint16_t live_pulses(uint32_t now_ms) {
	uint16_t bits = 0;
	for (int i = 0; i < 16; i++) {
		if (s_pulse_until[i] != 0 && (int32_t)(s_pulse_until[i] - now_ms) > 0) {
			bits |= 1u << i;
		} else {
			s_pulse_until[i] = 0;
		}
	}
	return bits;
}

klm_command_t* dash_state_command(uint32_t now_ms) {
	LOCK();
	s_cmd.buttons = s_latched | s_held | live_pulses(now_ms);
	s_cmd.tc_preset = s_tc_preset;
	UNLOCK();
	return &s_cmd; /* only the CAN task touches s_cmd after this point */
}

void dash_state_on_tx(bool ok) {
	LOCK();
	if (ok) {
		s_tx_count++;
	} else {
		s_tx_errors++;
	}
	UNLOCK();
}

void dash_state_set_bus_off(bool bus_off) {
	LOCK();
	s_bus_off = bus_off;
	UNLOCK();
}

void dash_state_snapshot(dash_snapshot_t* out, uint32_t now_ms) {
	LOCK();
	out->ecu = s_ecu;
	out->ecu_link_ok = klm_ecu_link_ok(&s_ecu, now_ms, DASH_ECU_TIMEOUT_MS);
	out->buttons = s_latched | s_held | live_pulses(now_ms);
	out->tc_preset = s_tc_preset;
	out->bus_off = s_bus_off;
	out->tx_count = s_tx_count;
	out->tx_errors = s_tx_errors;
	UNLOCK();
}

void dash_state_set_latched(uint8_t bit, bool on) {
	LOCK();
	if (on) {
		s_latched |= 1u << bit;
	} else {
		s_latched &= ~(1u << bit);
	}
	UNLOCK();
}

bool dash_state_get_latched(uint8_t bit) {
	LOCK();
	bool on = (s_latched >> bit) & 1;
	UNLOCK();
	return on;
}

void dash_state_set_held(uint8_t bit, bool on) {
	LOCK();
	if (on) {
		s_held |= 1u << bit;
	} else {
		s_held &= ~(1u << bit);
	}
	UNLOCK();
}

void dash_state_pulse(uint8_t bit, uint32_t now_ms) {
	LOCK();
	uint32_t until = now_ms + DASH_PULSE_MS;
	s_pulse_until[bit] = until ? until : 1;
	UNLOCK();
}

void dash_state_set_tc_preset(uint8_t preset) {
	LOCK();
	s_tc_preset = preset <= 4 ? preset : 0;
	UNLOCK();
}

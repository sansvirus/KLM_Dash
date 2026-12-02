#include "dash_state.h"

#include <math.h>
#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "tune_link.h"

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
static bool s_demo;

/* Synthetic data covering every gauge state: ranges, alarms, flags, link. */
static void demo_fill(klm_ecu_state_t* e, uint32_t now_ms) {
	const float t = now_ms / 1000.0f;
	klm_state_init(e);

	const float sweep = 0.5f - 0.5f * cosf(t * 0.7f);
	e->rpm = 900 + sweep * 6900;
	e->rev_limit_rpm = 7500;
	e->gear = 1 + ((int)(t / 6.0f)) % 6;
	e->speed_kph = e->rpm / 1000.0f * e->gear * 9.0f;
	e->map_kpa = 35 + sweep * 190;
	e->tps_pct = sweep * 100;
	e->pedal_pct = sweep * 100;
	e->lambda1 = 0.82f + 0.12f * sinf(t * 1.3f);
	e->lambda2 = 0.84f + 0.11f * sinf(t * 1.1f + 0.5f);
	e->lambda_target = 0.85f;
	e->ign_timing_deg = 28 - sweep * 14;
	e->oil_press_kpa = 80 + sweep * 450;
	e->fuel_press_kpa = 380 + 20 * sinf(t);
	e->vbatt = 13.9f - 2.2f * (sinf(t * 0.09f) > 0.9f ? 1 : 0);
	e->boost_target_kpa = 200;
	e->ethanol_pct = 72;
	e->fuel_level_pct = 50 + 45 * sinf(t * 0.03f);
	e->cut_active = e->rpm > 7450;
	e->shift_light = e->rpm > 7000;
	e->launch_armed = fmodf(t, 30) < 8;
	e->launch_active = fmodf(t, 30) < 2;
	e->als_enabled = true;
	e->als_switch = fmodf(t, 20) < 10;
	e->als_active = e->als_switch && sweep < 0.2f;
	e->als_time_left_s = e->als_active ? 5 * (1 - fmodf(t, 5) / 5) : 0;
	e->als_cut_pct = e->als_active ? 35 : 0;
	e->als_timing_deg = e->als_active ? -20 : 0;
	e->tc_enabled = true;
	e->tc_active = sweep > 0.8f && e->gear <= 2;
	e->tc_trim = 10;
	e->fan1 = true;
	e->fuel_pump = true;
	e->dash_link_ok = true;
	e->cruise_state = 0;

	e->temp_c[KLM_T_CLT] = 88 + 20 * sinf(t * 0.05f);
	e->temp_c[KLM_T_IAT] = 32 + 10 * sweep;
	e->temp_c[KLM_T_OIL] = 105 + 10 * sinf(t * 0.04f);
	e->temp_c[KLM_T_FUEL] = 31;
	e->temp_c[KLM_T_AMBIENT] = 18;
	e->temp_c[KLM_T_COMPRESSOR] = 60 + 90 * sweep;
	e->temp_c[KLM_T_MCU] = 41;
	for (int i = 0; i < 6; i++) {
		e->egt_c[i] = 620 + 340 * sweep + 15 * sinf(t + i);
	}

	e->dtc_count = 1;
	e->dtc[0] = 6052;
	e->proto_major = KLM_PROTOCOL_MAJOR;
	e->proto_minor = KLM_PROTOCOL_MINOR;
	e->uptime_s = (uint16_t)t;
	for (int i = 0; i < KLM_ECU_FRAME_COUNT; i++) {
		e->seen[i] = true;
		e->last_rx_ms[i] = now_ms;
	}
	tune_link_demo_status(e);
}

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
	if (s_demo) {
		demo_fill(&out->ecu, now_ms);
		out->ecu_link_ok = true;
	} else {
		out->ecu = s_ecu;
		out->ecu_link_ok = klm_ecu_link_ok(&s_ecu, now_ms, DASH_ECU_TIMEOUT_MS);
	}
	out->demo = s_demo;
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

void dash_state_set_demo(bool on) {
	LOCK();
	s_demo = on;
	UNLOCK();
}

bool dash_state_get_demo(void) {
	LOCK();
	bool on = s_demo;
	UNLOCK();
	return on;
}

uint8_t dash_state_ts_write_counter(bool* valid) {
	LOCK();
	const uint8_t c = s_ecu.ts_write_counter;
	*valid = s_ecu.seen[KLM_TUNE_STATUS];
	UNLOCK();
	return c;
}

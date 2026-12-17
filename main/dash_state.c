#include "dash_state.h"

#include "settings.h"
#include "speeduino_can.h"

#include <math.h>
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

/* v1.1 button-box commands waiting for a command frame (one per 50 ms frame). */
#define BBOX_QUEUE 8
static uint16_t s_bbox_q[BBOX_QUEUE];
static uint8_t s_bbox_head, s_bbox_count;

/* Demo: what a real ECU would hold after the button-box commands (see demo_apply_bbox). */
static struct {
	float afr_trim;
	uint8_t etb_map;
	uint8_t blend_bits;
	uint16_t toggles;
	uint16_t keyboard;
	int8_t tc_trim;
} s_demo_bb = { 0, 1, 0, 0, 0, 10 };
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
	e->inj_pw_ms = 1.6f + sweep * 13.4f;               /* demo: idle to full boost */
	e->inj_pw2_ms = sweep > 0.6f ? (sweep - 0.6f) * 20 : 0;
	e->inj_duty_pct = e->inj_pw_ms * e->rpm / 1200.0f; /* 120 000 / 100 % */
	e->inj_duty2_pct = e->inj_pw2_ms * e->rpm / 1200.0f;
	e->inj_timing_deg = 360;
	e->tc_enabled = true;
	e->tc_active = sweep > 0.8f && e->gear <= 2;
	e->tc_trim = s_demo_bb.tc_trim;
	e->afr_trim = s_demo_bb.afr_trim;
	e->etb_map = s_demo_bb.etb_map;
	e->blend_bits = s_demo_bb.blend_bits;
	e->can_toggles = s_demo_bb.toggles;
	e->can_keyboard = s_demo_bb.keyboard;
	e->fan1 = true;
	e->fuel_pump = true;
	e->dash_link_ok = true;
	e->cruise_state = 0;
	/* v1.3 function states: the dash's own buttons, the ECU acting on some of them; inputs 13-15
	   set to no function. A button box would add its bits the same way. */
	const uint16_t held = s_latched | s_held;
	for (int n = 0; n < KLM_FN_COUNT; n++) {
		e->fn_state[n] = n >= 13 ? KLM_FN_UNUSED : ((held >> n) & 1) ? KLM_FN_ON : KLM_FN_OFF;
	}
	if (e->fn_state[KLM_BTN_LAUNCH] == KLM_FN_ON && e->launch_active) e->fn_state[KLM_BTN_LAUNCH] = KLM_FN_ENGAGED;
	if (e->fn_state[KLM_BTN_ALS] == KLM_FN_ON && e->als_active) e->fn_state[KLM_BTN_ALS] = KLM_FN_ENGAGED;
	if (e->fn_state[KLM_BTN_TC] == KLM_FN_ON && e->tc_active) e->fn_state[KLM_BTN_TC] = KLM_FN_ENGAGED;
	e->box_link_ok = true;
	e->fn_shift_light = e->shift_light;
	e->fn_cut_active = e->cut_active;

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

static uint8_t s_proto = ECU_PROTO_KLM;

void dash_state_set_protocol(uint8_t proto) {
	LOCK();
	if (proto != s_proto) {
		s_proto = proto;
		klm_state_init(&s_ecu); /* nothing from the other protocol survives */
	}
	UNLOCK();
}

uint8_t dash_state_protocol(void) {
	return s_proto;
}

void dash_state_on_frame(uint32_t base_id, uint32_t id, const uint8_t* data, uint8_t dlc, uint32_t now_ms) {
	LOCK();
	if (s_proto == ECU_PROTO_SPEEDUINO) {
		spd_decode(&s_ecu, id, data, dlc, now_ms);
	} else {
		klm_decode(&s_ecu, base_id, id, data, dlc, now_ms);
	}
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
	if (s_bbox_count > 0) {
		/* a new counter value = one execution on the ECU; repeated frames keep the same counter */
		s_cmd.bbox_cmd = s_bbox_q[s_bbox_head];
		s_cmd.bbox_valid = true;
		s_cmd.bbox_counter = (s_cmd.bbox_counter + 1) & 0x0F;
		s_bbox_head = (s_bbox_head + 1) % BBOX_QUEUE;
		s_bbox_count--;
	}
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

/* Rough imitation of handleButtonBox() for the demo, so the buttons visibly do something. */
static void demo_apply_bbox(uint16_t c) {
	if (c <= 6) {
		if (c == 0 && s_demo_bb.etb_map < 4) s_demo_bb.etb_map++;
		else if (c == 1 && s_demo_bb.etb_map > 0) s_demo_bb.etb_map--;
		else if (c == 2) s_demo_bb.etb_map = 1;
		else if (c >= 3) s_demo_bb.etb_map = (uint8_t)(c - 2);
	} else if (c >= 7 && c <= 12) {
		const float v[] = { s_demo_bb.afr_trim + 0.01f, s_demo_bb.afr_trim - 0.01f, 0, 0.1f, -0.1f, 0 };
		s_demo_bb.afr_trim = fmaxf(-0.1f, fminf(0.1f, v[c - 7]));
		if (c == 12) s_demo_bb.tc_trim = 0;
	} else if (c >= 13 && c <= 20) {
		s_demo_bb.toggles ^= 1u << (c - 13);
	} else if (c >= 25 && c <= 33) {
		const int8_t v[] = { (int8_t)(s_demo_bb.tc_trim + 5), (int8_t)(s_demo_bb.tc_trim - 5), 0, 50, -50, 10, 20, 30, 40 };
		s_demo_bb.tc_trim = v[c - 25] > 50 ? 50 : (v[c - 25] < -50 ? -50 : v[c - 25]);
	} else if (c >= 34 && c <= 41) {
		s_demo_bb.toggles ^= 1u << (8 + c - 34);
	} else if (c >= 42 && c <= 48) {
		s_demo_bb.blend_bits ^= 1u << (c - 42);
	} else if (c >= 55 && c <= 70) {
		s_demo_bb.keyboard ^= 1u << (c - 55);
	}
}

void dash_state_bbox(uint16_t cmd) {
	LOCK();
	if (s_demo) {
		demo_apply_bbox(cmd);
	} else if (s_bbox_count < BBOX_QUEUE) {
		s_bbox_q[(s_bbox_head + s_bbox_count) % BBOX_QUEUE] = cmd;
		s_bbox_count++;
	}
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


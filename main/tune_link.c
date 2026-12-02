#include "tune_link.h"

#include <math.h>
#include <string.h>

#include "dash_state.h"
#include "driver/twai.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "klm_tune_sim.h"

static SemaphoreHandle_t s_lock;
static klm_tune_t s_client;
static klm_sim_t s_sim;
static uint32_t s_base;

/* demo: replies produced by the simulator, delivered on the next tick like a real bus */
static uint8_t s_sim_out[24][8];
static int s_sim_n;

static bool s_demo_active;
static bool s_requested[KLM_TBL_COUNT];
static int s_ts_counter = -1;

static void send_can(void* ctx, uint32_t id, const uint8_t data[8]) {
	(void)ctx;
	twai_message_t msg = { 0 };
	msg.identifier = id;
	msg.data_length_code = 8;
	memcpy(msg.data, data, 8);
	twai_transmit(&msg, 0); /* a lost request is retried by the client */
}

static void send_sim(void* ctx, uint32_t id, const uint8_t data[8]) {
	(void)ctx;
	const int room = (int)(sizeof(s_sim_out) / sizeof(s_sim_out[0])) - s_sim_n;
	if (room > 0) {
		s_sim_n += klm_sim_handle(&s_sim, id, data, &s_sim_out[s_sim_n], room);
	}
}

static void reset_client(void) {
	klm_tune_init(&s_client, s_base);
	memset(s_requested, 0, sizeof(s_requested));
	s_sim_n = 0;
}

void tune_link_init(uint32_t base_id) {
	s_lock = xSemaphoreCreateMutex();
	s_base = base_id;
	klm_sim_init(&s_sim, base_id);
	reset_client();
}

klm_tune_t* tune_link_lock(void) {
	xSemaphoreTake(s_lock, portMAX_DELAY);
	return &s_client;
}

void tune_link_unlock(void) {
	xSemaphoreGive(s_lock);
}

void tune_link_on_reply(const uint8_t* data, uint8_t dlc) {
	if (s_demo_active) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	klm_tune_on_reply(&s_client, data, dlc, dash_now_ms());
	xSemaphoreGive(s_lock);
}

void tune_link_ensure(klm_tune_t* c, uint8_t table) {
	if (table >= KLM_TBL_COUNT || s_requested[table]) {
		return;
	}
	s_requested[table] = true;
	klm_tune_sync(c, table);
}

void tune_link_tick(uint32_t now_ms) {
	const bool demo = dash_state_get_demo();
	int ts = -1;
	if (!demo) {
		bool valid = false;
		const uint8_t counter = dash_state_ts_write_counter(&valid);
		ts = valid ? counter : -1;
	}

	xSemaphoreTake(s_lock, portMAX_DELAY);
	if (demo != s_demo_active) {
		/* real ECU and simulator hold different tables: start over */
		s_demo_active = demo;
		reset_client();
	}
	if (ts >= 0 && s_ts_counter >= 0 && ts != s_ts_counter) {
		/* TunerStudio wrote the tune: our copies may be stale, read them again */
		for (int t = 0; t < KLM_TBL_COUNT; t++) {
			if (s_requested[t]) {
				klm_tune_sync(&s_client, (uint8_t)t);
			}
		}
	}
	if (ts >= 0) {
		s_ts_counter = ts;
	}

	if (demo) {
		for (int i = 0; i < s_sim_n; i++) {
			klm_tune_on_reply(&s_client, s_sim_out[i], 8, now_ms);
		}
		s_sim_n = 0;
		klm_tune_tick(&s_client, now_ms, send_sim, NULL);
	} else {
		klm_tune_tick(&s_client, now_ms, send_can, NULL);
	}
	xSemaphoreGive(s_lock);
}

void tune_link_demo_status(klm_ecu_state_t* e) {
	/* Fake LTFT learning: the cell under the demo engine drifts toward the lambda error. */
	if (!isnan(e->lambda1) && !isnan(e->lambda_target) && e->lambda_target > 0) {
		const float err_pct = (e->lambda1 / e->lambda_target - 1.0f) * 100.0f;
		xSemaphoreTake(s_lock, portMAX_DELAY);
		klm_sim_learn(&s_sim, e->rpm, e->map_kpa, err_pct * 0.02f);
		xSemaphoreGive(s_lock);
	}
	uint8_t f[8];
	xSemaphoreTake(s_lock, portMAX_DELAY);
	const uint32_t id = klm_sim_status(&s_sim, e->map_kpa, e->map_kpa, f);
	xSemaphoreGive(s_lock);
	klm_decode(e, s_base, id, f, 8, 0);
}

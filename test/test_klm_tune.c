/* Host tests: dash table client (klm_tune.c) against the spec-written ECU simulator. */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "klm_protocol.h"
#include "klm_tune.h"
#include "klm_tune_sim.h"

static int g_checks, g_fail;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define BASE 0x640u

/* A bus between client and simulator: replies arrive on the next pump(), some can be dropped. */
typedef struct {
	klm_sim_t sim;
	uint8_t frames[64][8];
	int n;
	int drop_every;  /* 0 = never; k = drop every k-th reply frame */
	int counter;
	int sent;
} bus_t;

static void send_cb(void* ctx, uint32_t id, const uint8_t data[8]) {
	bus_t* b = (bus_t*)ctx;
	b->sent++;
	uint8_t out[32][8];
	const int k = klm_sim_handle(&b->sim, id, data, out, 32);
	for (int i = 0; i < k && b->n < 64; i++) {
		b->counter++;
		if (b->drop_every && b->counter % b->drop_every == 0) {
			continue;
		}
		memcpy(b->frames[b->n++], out[i], 8);
	}
}

/* Runs 10 ms ticks until idle (or a cap). Returns elapsed ms. */
static uint32_t pump(klm_tune_t* c, bus_t* b, uint32_t* now) {
	uint32_t start = *now;
	for (int i = 0; i < 5000; i++) {
		for (int f = 0; f < b->n; f++) {
			klm_tune_on_reply(c, b->frames[f], 8, *now);
		}
		b->n = 0;
		klm_tune_tick(c, *now, send_cb, b);
		if (klm_tune_idle(c) && b->n == 0) {
			break;
		}
		*now += 10;
	}
	return *now - start;
}

static void test_sync_matches_ecu(void) {
	bus_t b = { 0 };
	klm_sim_init(&b.sim, BASE);
	klm_tune_t c;
	klm_tune_init(&c, BASE);
	uint32_t now = 1000;

	klm_tune_sync(&c, KLM_TBL_VE);
	klm_tune_sync(&c, KLM_TBL_IGN);
	pump(&c, &b, &now);

	CHECK(klm_tune_table_ready(&c, KLM_TBL_VE));
	CHECK(klm_tune_table_ready(&c, KLM_TBL_IGN));
	CHECK(c.t[KLM_TBL_VE].rows == KLM_SIM_DIM && c.t[KLM_TBL_VE].cols == KLM_SIM_DIM);
	CHECK(c.t[KLM_TBL_VE].writable && !c.t[KLM_TBL_VE].is_signed);
	CHECK(c.t[KLM_TBL_IGN].is_signed);
	int mismatch = 0;
	for (int r = 0; r < KLM_SIM_DIM; r++) {
		for (int col = 0; col < KLM_SIM_DIM; col++) {
			mismatch += c.t[KLM_TBL_VE].cell[r][col] != b.sim.ve[r][col];
			mismatch += c.t[KLM_TBL_IGN].cell[r][col] != b.sim.ign[r][col];
		}
	}
	CHECK(mismatch == 0);
	CHECK(c.t[KLM_TBL_VE].axis[0][3] == b.sim.rpm_bins[3]);
	CHECK(c.t[KLM_TBL_VE].axis[1][15] == b.sim.load_bins[15]);
	CHECK(c.timeouts == 0);
}

static void test_sync_survives_lost_frames(void) {
	bus_t b = { 0 };
	klm_sim_init(&b.sim, BASE);
	b.drop_every = 7;
	klm_tune_t c;
	klm_tune_init(&c, BASE);
	uint32_t now = 0;

	klm_tune_sync(&c, KLM_TBL_VE);
	pump(&c, &b, &now);
	CHECK(klm_tune_table_ready(&c, KLM_TBL_VE));
	int mismatch = 0;
	for (int r = 0; r < KLM_SIM_DIM; r++)
		for (int col = 0; col < KLM_SIM_DIM; col++)
			mismatch += c.t[KLM_TBL_VE].cell[r][col] != b.sim.ve[r][col];
	CHECK(mismatch == 0);
	CHECK(b.sent > 3 + KLM_SIM_DIM); /* retries happened */
}

static void test_write_and_echo(void) {
	bus_t b = { 0 };
	klm_sim_init(&b.sim, BASE);
	klm_tune_t c;
	klm_tune_init(&c, BASE);
	uint32_t now = 0;
	klm_tune_sync(&c, KLM_TBL_VE);
	klm_tune_sync(&c, KLM_TBL_IGN);
	pump(&c, &b, &now);

	const int32_t ve0 = c.t[KLM_TBL_VE].cell[4][5];
	CHECK(klm_tune_write(&c, KLM_TBL_VE, 4, 5, ve0 + 50));
	CHECK(c.t[KLM_TBL_VE].cell[4][5] == ve0 + 50);      /* shown at once */
	CHECK(c.t[KLM_TBL_VE].pending[4] & (1u << 5));
	pump(&c, &b, &now);
	CHECK(b.sim.ve[4][5] == ve0 + 50);
	CHECK(!(c.t[KLM_TBL_VE].pending[4] & (1u << 5)));
	CHECK(c.last_op == KLM_OP_WRITE_CELL && c.last_status == KLM_ST_OK);

	/* fast taps coalesce into one queued write with the final value */
	const int sent_before = b.sent;
	klm_tune_write(&c, KLM_TBL_IGN, 2, 2, c.t[KLM_TBL_IGN].cell[2][2] + 50);
	klm_tune_write(&c, KLM_TBL_IGN, 2, 2, c.t[KLM_TBL_IGN].cell[2][2] + 50);
	klm_tune_write(&c, KLM_TBL_IGN, 2, 2, c.t[KLM_TBL_IGN].cell[2][2] + 50);
	const int32_t want = c.t[KLM_TBL_IGN].cell[2][2];
	pump(&c, &b, &now);
	CHECK(b.sim.ign[2][2] == want);
	CHECK(b.sent - sent_before == 1);
}

static void test_refusals_restore_the_ecu_value(void) {
	bus_t b = { 0 };
	klm_sim_init(&b.sim, BASE);
	klm_tune_t c;
	klm_tune_init(&c, BASE);
	uint32_t now = 0;
	klm_tune_sync(&c, KLM_TBL_VE);
	klm_tune_sync(&c, KLM_TBL_LTFT1);
	pump(&c, &b, &now);

	const int32_t ve0 = c.t[KLM_TBL_VE].cell[0][0];
	klm_tune_write(&c, KLM_TBL_VE, 0, 0, ve0 + 1001); /* > 10.00 % */
	pump(&c, &b, &now);
	CHECK(c.last_status == KLM_ST_STEP_TOO_LARGE);
	CHECK(c.t[KLM_TBL_VE].cell[0][0] == ve0);
	CHECK(b.sim.ve[0][0] == ve0);

	b.sim.link_ok = false;
	klm_tune_write(&c, KLM_TBL_VE, 0, 0, ve0 + 10);
	pump(&c, &b, &now);
	CHECK(c.last_status == KLM_ST_NO_LINK);
	CHECK(c.t[KLM_TBL_VE].cell[0][0] == ve0);
	b.sim.link_ok = true;

	/* LTFT reports read only in INFO: the client refuses locally */
	CHECK(!c.t[KLM_TBL_LTFT1].writable);
	CHECK(!klm_tune_write(&c, KLM_TBL_LTFT1, 0, 0, 100));

	b.sim.access = 1;
	klm_tune_simple(&c, KLM_OP_BURN, 0);
	pump(&c, &b, &now);
	CHECK(c.last_op == KLM_OP_BURN && c.last_status == KLM_ST_ACCESS_DENIED);
	CHECK(!b.sim.burn_pending);
}

static void test_timeout_rereads_the_row(void) {
	bus_t b = { 0 };
	klm_sim_init(&b.sim, BASE);
	klm_tune_t c;
	klm_tune_init(&c, BASE);
	uint32_t now = 0;
	klm_tune_sync(&c, KLM_TBL_VE);
	pump(&c, &b, &now);

	const int32_t ve0 = c.t[KLM_TBL_VE].cell[1][1];
	b.drop_every = 1; /* the ECU answers nothing */
	klm_tune_write(&c, KLM_TBL_VE, 1, 1, ve0 + 20);
	for (int i = 0; i < 200 && c.last_status != KLM_ST_TIMEOUT; i++) {
		klm_tune_tick(&c, now, send_cb, &b);
		b.n = 0;
		now += 10;
	}
	CHECK(c.last_status == KLM_ST_TIMEOUT);
	CHECK(c.timeouts == 1);
	/* the sim did apply it (only replies were lost): after the bus heals, the re-read shows it */
	b.drop_every = 0;
	pump(&c, &b, &now);
	CHECK(c.t[KLM_TBL_VE].cell[1][1] == b.sim.ve[1][1]);
	CHECK(b.sim.ve[1][1] == ve0 + 20);
}

static void test_ltft_flow(void) {
	bus_t b = { 0 };
	klm_sim_init(&b.sim, BASE);
	klm_tune_t c;
	klm_tune_init(&c, BASE);
	uint32_t now = 0;
	klm_tune_sync(&c, KLM_TBL_VE);
	klm_tune_sync(&c, KLM_TBL_LTFT1);
	pump(&c, &b, &now);

	klm_tune_simple(&c, KLM_OP_LTFT_MODE, 3);
	pump(&c, &b, &now);
	CHECK(b.sim.ltft_learn && b.sim.ltft_correct);

	klm_sim_learn(&b.sim, 2800, 80, 5.0f); /* +5 % near 2800 rpm / 80 kPa */
	klm_tune_refresh_rows(&c, KLM_TBL_LTFT1);
	pump(&c, &b, &now);
	const int col = klm_tune_nearest(c.t[KLM_TBL_LTFT1].axis[0], KLM_SIM_DIM, 2800);
	const int row = klm_tune_nearest(c.t[KLM_TBL_LTFT1].axis[1], KLM_SIM_DIM, 80);
	CHECK(c.t[KLM_TBL_LTFT1].cell[row][col] == 500);

	const uint16_t ve_before = b.sim.ve[row][col];
	b.sim.stopped_10s = false;
	klm_tune_simple(&c, KLM_OP_LTFT_APPLY, 0);
	pump(&c, &b, &now);
	CHECK(c.last_status == KLM_ST_ENGINE_RUNNING);
	CHECK(b.sim.ve[row][col] == ve_before);

	b.sim.stopped_10s = true;
	klm_tune_simple(&c, KLM_OP_LTFT_APPLY, 0);
	pump(&c, &b, &now);
	CHECK(c.last_status == KLM_ST_OK);
	CHECK(b.sim.ve[row][col] == (uint16_t)lroundf(ve_before * 1.05f));
	CHECK(b.sim.ltft[row][col] == 0);
}

static void test_status_frame_decode(void) {
	klm_sim_t sim;
	klm_sim_init(&sim, BASE);
	sim.ltft_learn = true;
	uint8_t f[8];
	const uint32_t id = klm_sim_status(&sim, 85.5f, 42.0f, f);
	klm_ecu_state_t s;
	klm_state_init(&s);
	CHECK(klm_decode(&s, BASE, id, f, 8, 10));
	CHECK(fabsf(s.ve_load - 85.5f) < 0.01f);
	CHECK(fabsf(s.ign_load - 42.0f) < 0.01f);
	CHECK(s.ltft_learn && !s.ltft_correct && s.tune_write_allowed && s.ltft_present && s.stopped_10s);
	f[7] ^= 1;
	CHECK(!klm_decode(&s, BASE, id, f, 8, 20));
}

static void test_encode_matches_spec_layout(void) {
	/* WRITE_CELL VE row 3 col 7 value 8050, seq 9: bytes from klm_dash.md 7.2 */
	uint8_t f[8];
	const uint32_t id = klm_tune_encode(BASE, KLM_OP_WRITE_CELL, 9, 0, 3, 7, 8050, f);
	CHECK(id == BASE + 0x11);
	CHECK(f[0] == 0x04 && f[1] == 9 && f[2] == 0 && f[3] == 3 && f[4] == 7);
	CHECK(f[5] == (8050 & 0xFF) && f[6] == (8050 >> 8));
	CHECK(f[7] == klm_crc8(id, f));
	CHECK(klm_tune_nearest(NULL, 0, 1.0f) == -1);
	const uint16_t bins[4] = { 500, 1000, 2000, 4000 };
	CHECK(klm_tune_nearest(bins, 4, 1400) == 1);
	CHECK(klm_tune_nearest(bins, 4, 1600) == 2);
	CHECK(klm_tune_nearest(bins, 4, 9000) == 3);
}

int main(void) {
	test_sync_matches_ecu();
	test_sync_survives_lost_frames();
	test_write_and_echo();
	test_refusals_restore_the_ecu_value();
	test_timeout_rereads_the_row();
	test_ltft_flow();
	test_status_frame_decode();
	test_encode_matches_spec_layout();
	printf("klm_tune: %d checks, %d failed\n", g_checks, g_fail);
	return g_fail ? 1 : 0;
}

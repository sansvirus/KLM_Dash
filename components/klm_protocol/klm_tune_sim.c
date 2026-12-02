#include "klm_tune_sim.h"

#include "klm_protocol.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void klm_sim_init(klm_sim_t* s, uint32_t base_id) {
	memset(s, 0, sizeof(*s));
	s->base_id = base_id;
	s->link_ok = true;
	s->stopped_10s = true;
	for (int i = 0; i < KLM_SIM_DIM; i++) {
		s->rpm_bins[i] = (uint16_t)(800 + i * 500);  /* 800 .. 8300 */
		s->load_bins[i] = (uint16_t)(20 + i * 15);   /* 20 .. 245 kPa */
	}
	for (int r = 0; r < KLM_SIM_DIM; r++) {
		for (int c = 0; c < KLM_SIM_DIM; c++) {
			/* plausible shapes: VE rises with load and peaks mid range, timing falls with load */
			const float ve = 45.0f + r * 2.2f + 12.0f * sinf((float)c / (KLM_SIM_DIM - 1) * 3.1416f);
			const float ign = 38.0f - r * 1.9f + c * 0.6f;
			s->ve[r][c] = (uint16_t)lroundf(ve * 10) * 10;  /* 0.1 % steps */
			s->ign[r][c] = (int16_t)(lroundf(ign * 2) * 50); /* 0.5 deg steps */
		}
	}
}

static void put(uint8_t* f, uint32_t id, uint8_t op, uint8_t seq, uint8_t b2, uint8_t b3, uint8_t b4, uint16_t v) {
	f[0] = op | 0x80;
	f[1] = seq;
	f[2] = b2;
	f[3] = b3;
	f[4] = b4;
	f[5] = v & 0xFF;
	f[6] = v >> 8;
	f[7] = klm_crc8(id, f);
}

static bool table_ok(uint8_t t) {
	return t <= KLM_TBL_LTFT1;
}

static uint16_t cell_wire(const klm_sim_t* s, uint8_t t, int r, int c) {
	switch (t) {
	case KLM_TBL_VE: return s->ve[r][c];
	case KLM_TBL_IGN: return (uint16_t)s->ign[r][c];
	default: return (uint16_t)s->ltft[r][c];
	}
}

int klm_sim_handle(klm_sim_t* s, uint32_t id, const uint8_t req[8], uint8_t out[][8], int max) {
	const uint32_t req_id = s->base_id + KLM_TUNE_REQUEST;
	const uint32_t rep = s->base_id + KLM_TUNE_REPLY;
	if (id != req_id || klm_crc8(req_id, req) != req[7] || max < 1) {
		return 0;
	}
	const uint8_t op = req[0], seq = req[1], t = req[2];
	const bool read_ok = s->access != 2;
	const bool write_ok = s->access == 0 && s->link_ok;
	const uint8_t write_status = s->access != 0 ? KLM_ST_ACCESS_DENIED : (s->link_ok ? KLM_ST_OK : KLM_ST_NO_LINK);

	switch (op) {
	case KLM_OP_INFO:
		if (!read_ok) {
			put(out[0], rep, op, seq, KLM_ST_ACCESS_DENIED, 0, 0, 0);
		} else if (!table_ok(t)) {
			put(out[0], rep, op, seq, KLM_ST_BAD_TABLE, 0, 0, 0);
		} else {
			const uint8_t flags = (t != KLM_TBL_LTFT1 ? 1 : 0) | (t != KLM_TBL_VE ? 2 : 0);
			put(out[0], rep, op, seq, KLM_ST_OK, KLM_SIM_DIM, KLM_SIM_DIM, (uint16_t)(flags | (2 << 8)));
		}
		return 1;

	case KLM_OP_READ_ROW:
	case KLM_OP_READ_AXIS: {
		const uint8_t a = req[3];
		uint8_t err = KLM_ST_OK;
		if (!read_ok) err = KLM_ST_ACCESS_DENIED;
		else if (!table_ok(t)) err = KLM_ST_BAD_TABLE;
		else if ((op == KLM_OP_READ_ROW && a >= KLM_SIM_DIM) || (op == KLM_OP_READ_AXIS && a > 1)) err = KLM_ST_BAD_INDEX;
		if (err != KLM_ST_OK) {
			put(out[0], rep, op, seq, 0xFF, err, 0, 0);
			return 1;
		}
		int n = 0;
		for (int i = 0; i < KLM_SIM_DIM && n < max; i += 2, n++) {
			uint16_t v0, v1;
			if (op == KLM_OP_READ_ROW) {
				v0 = cell_wire(s, t, a, i);
				v1 = cell_wire(s, t, a, i + 1);
			} else {
				const uint16_t* bins = a == 0 ? s->rpm_bins : s->load_bins;
				v0 = bins[i];
				v1 = bins[i + 1];
			}
			uint8_t* f = out[n];
			f[0] = op | 0x80;
			f[1] = seq;
			f[2] = (uint8_t)i;
			f[3] = v0 & 0xFF;
			f[4] = v0 >> 8;
			f[5] = v1 & 0xFF;
			f[6] = v1 >> 8;
			f[7] = klm_crc8(rep, f);
		}
		return n;
	}

	case KLM_OP_WRITE_CELL: {
		const uint8_t r = req[3], c = req[4];
		const uint16_t w = (uint16_t)(req[5] | (req[6] << 8));
		if (!table_ok(t)) {
			put(out[0], rep, op, seq, KLM_ST_BAD_TABLE, r, c, 0);
			return 1;
		}
		if (r >= KLM_SIM_DIM || c >= KLM_SIM_DIM) {
			put(out[0], rep, op, seq, KLM_ST_BAD_INDEX, r, c, 0);
			return 1;
		}
		const uint16_t cur = cell_wire(s, t, r, c);
		if (!write_ok) {
			put(out[0], rep, op, seq, write_status, r, c, cur);
			return 1;
		}
		if (t == KLM_TBL_LTFT1) {
			put(out[0], rep, op, seq, KLM_ST_READ_ONLY, r, c, cur);
			return 1;
		}
		const bool sgn = t == KLM_TBL_IGN;
		const int32_t v = sgn ? (int16_t)w : (int32_t)w;
		const int32_t now = sgn ? (int16_t)cur : (int32_t)cur;
		const int32_t lo = sgn ? -9000 : 0, hi = sgn ? 9000 : 65000, step = sgn ? 500 : 1000;
		if (v < lo || v > hi) {
			put(out[0], rep, op, seq, KLM_ST_OUT_OF_RANGE, r, c, cur);
			return 1;
		}
		if (labs((long)(v - now)) > step) {
			put(out[0], rep, op, seq, KLM_ST_STEP_TOO_LARGE, r, c, cur);
			return 1;
		}
		if (sgn) {
			s->ign[r][c] = (int16_t)v;
		} else {
			s->ve[r][c] = (uint16_t)v;
		}
		s->writes++;
		put(out[0], rep, op, seq, KLM_ST_OK, r, c, (uint16_t)v);
		return 1;
	}

	case KLM_OP_BURN:
	case KLM_OP_LTFT_MODE:
	case KLM_OP_LTFT_APPLY:
	case KLM_OP_LTFT_RESET: {
		const uint8_t flags_before = (s->ltft_learn ? 1 : 0) | (s->ltft_correct ? 2 : 0);
		if (!write_ok) {
			put(out[0], rep, op, seq, write_status, flags_before, 0, 0);
			return 1;
		}
		if (op == KLM_OP_BURN) {
			s->burn_pending = true;
		} else if (op == KLM_OP_LTFT_MODE) {
			s->ltft_learn = req[2] & 1;
			s->ltft_correct = (req[2] & 2) != 0;
		} else {
			if (!s->stopped_10s) {
				put(out[0], rep, op, seq, KLM_ST_ENGINE_RUNNING, 0, 0, 0);
				return 1;
			}
			if (op == KLM_OP_LTFT_APPLY) {
				for (int r = 0; r < KLM_SIM_DIM; r++) {
					for (int c = 0; c < KLM_SIM_DIM; c++) {
						const float ve = s->ve[r][c] * (1.0f + s->ltft[r][c] / 10000.0f);
						s->ve[r][c] = (uint16_t)fminf(65000, lroundf(ve));
					}
				}
			}
			memset(s->ltft, 0, sizeof(s->ltft));
		}
		const uint8_t flags = (s->ltft_learn ? 1 : 0) | (s->ltft_correct ? 2 : 0);
		put(out[0], rep, op, seq, KLM_ST_OK, op == KLM_OP_LTFT_MODE ? flags : 0, 0, 0);
		return 1;
	}

	default:
		put(out[0], rep, op & 0x7F, seq, KLM_ST_BAD_OP, 0, 0, 0);
		return 1;
	}
}

uint32_t klm_sim_status(const klm_sim_t* s, float ve_load, float ign_load, uint8_t out[8]) {
	const uint32_t id = s->base_id + KLM_TUNE_STATUS;
	const uint16_t vl = isnan(ve_load) ? 0xFFFF : (uint16_t)lroundf(ve_load * 10);
	const uint16_t il = isnan(ign_load) ? 0xFFFF : (uint16_t)lroundf(ign_load * 10);
	out[0] = vl & 0xFF;
	out[1] = vl >> 8;
	out[2] = il & 0xFF;
	out[3] = il >> 8;
	out[4] = (s->ltft_learn ? 1 : 0) | (s->ltft_correct ? 2 : 0) | (s->burn_pending ? 4 : 0)
		| (s->access == 0 && s->link_ok ? 8 : 0) | 16 | (s->stopped_10s ? 32 : 0);
	out[5] = s->access;
	out[6] = 0;
	out[7] = klm_crc8(id, out);
	return id;
}

void klm_sim_learn(klm_sim_t* s, float rpm, float load, float error_pct) {
	if (!s->ltft_learn) {
		return;
	}
	const int c = klm_tune_nearest(s->rpm_bins, KLM_SIM_DIM, rpm);
	const int r = klm_tune_nearest(s->load_bins, KLM_SIM_DIM, load);
	if (r < 0 || c < 0) {
		return;
	}
	const float v = s->ltft[r][c] + error_pct * 100.0f;
	s->ltft[r][c] = (int16_t)fmaxf(-2500, fminf(2500, v));
}

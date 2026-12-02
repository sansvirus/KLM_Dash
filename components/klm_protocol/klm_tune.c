#include "klm_tune.h"

#include "klm_protocol.h"

#include <math.h>
#include <string.h>

static uint16_t rd_u16(const uint8_t* d, int off) {
	return (uint16_t)(d[off] | (d[off + 1] << 8));
}

static int32_t wire_to_raw(const klm_table_t* t, uint16_t w) {
	return t->is_signed ? (int32_t)(int16_t)w : (int32_t)w;
}

void klm_tune_init(klm_tune_t* c, uint32_t base_id) {
	memset(c, 0, sizeof(*c));
	c->base_id = base_id;
	c->last_status = 0xFF;
}

uint32_t klm_tune_encode(uint32_t base_id, uint8_t op, uint8_t seq, uint8_t p2, uint8_t p3, uint8_t p4,
	uint16_t v, uint8_t out[8]) {
	const uint32_t id = base_id + KLM_TUNE_REQUEST;
	out[0] = op;
	out[1] = seq;
	out[2] = p2;
	out[3] = p3;
	out[4] = p4;
	out[5] = v & 0xFF;
	out[6] = v >> 8;
	out[7] = klm_crc8(id, out);
	return id;
}

/* ------------------------------------------------------------------ queue */

static bool push(klm_tune_t* c, klm_job_t j) {
	if (c->q_count >= KLM_TUNE_QUEUE) {
		return false;
	}
	c->queue[(c->q_head + c->q_count) % KLM_TUNE_QUEUE] = j;
	c->q_count++;
	return true;
}

static klm_job_t* queued(klm_tune_t* c, int i) {
	return &c->queue[(c->q_head + i) % KLM_TUNE_QUEUE];
}

/* Drop queued reads of a table (a fresh sync replaces them). Writes and actions stay. */
static void drop_reads(klm_tune_t* c, uint8_t table) {
	klm_job_t keep[KLM_TUNE_QUEUE];
	uint8_t n = 0;
	for (int i = 0; i < c->q_count; i++) {
		klm_job_t* j = queued(c, i);
		const bool read = j->op == KLM_OP_INFO || j->op == KLM_OP_READ_AXIS || j->op == KLM_OP_READ_ROW;
		if (!(read && j->table == table)) {
			keep[n++] = *j;
		}
	}
	c->q_head = 0;
	c->q_count = n;
	memcpy(c->queue, keep, n * sizeof(klm_job_t));
}

static void queue_rows(klm_tune_t* c, uint8_t table, uint8_t rows) {
	for (uint8_t r = 0; r < rows; r++) {
		push(c, (klm_job_t){ .op = KLM_OP_READ_ROW, .table = table, .a = r });
	}
}

void klm_tune_sync(klm_tune_t* c, uint8_t table) {
	if (table >= KLM_TBL_COUNT) {
		return;
	}
	klm_table_t* t = &c->t[table];
	uint32_t pending_backup[KLM_TUNE_MAX_DIM];
	memcpy(pending_backup, t->pending, sizeof(t->pending));
	memset(t, 0, sizeof(*t));
	memcpy(t->pending, pending_backup, sizeof(t->pending));
	drop_reads(c, table);
	push(c, (klm_job_t){ .op = KLM_OP_INFO, .table = table });
	push(c, (klm_job_t){ .op = KLM_OP_READ_AXIS, .table = table, .a = 0 });
	push(c, (klm_job_t){ .op = KLM_OP_READ_AXIS, .table = table, .a = 1 });
	/* rows are queued when INFO answers, once the row count is known */
}

void klm_tune_refresh_rows(klm_tune_t* c, uint8_t table) {
	if (table >= KLM_TBL_COUNT || !c->t[table].info_ok) {
		return;
	}
	for (int i = 0; i < c->q_count; i++) {
		klm_job_t* j = queued(c, i);
		if (j->op == KLM_OP_READ_ROW && j->table == table) {
			return; /* a refresh is already on its way */
		}
	}
	queue_rows(c, table, c->t[table].rows);
}

bool klm_tune_table_ready(const klm_tune_t* c, uint8_t table) {
	if (table >= KLM_TBL_COUNT) {
		return false;
	}
	const klm_table_t* t = &c->t[table];
	if (!t->info_ok || !t->axis_ok[0] || !t->axis_ok[1] || t->rows == 0) {
		return false;
	}
	const uint32_t all = t->rows >= 32 ? 0xFFFFFFFFu : ((1u << t->rows) - 1);
	return (t->row_ok & all) == all;
}

uint8_t klm_tune_rows_loaded(const klm_tune_t* c, uint8_t table) {
	uint8_t n = 0;
	for (int r = 0; r < KLM_TUNE_MAX_DIM; r++) {
		n += (c->t[table].row_ok >> r) & 1;
	}
	return n;
}

bool klm_tune_write(klm_tune_t* c, uint8_t table, uint8_t row, uint8_t col, int32_t value) {
	if (table >= KLM_TBL_COUNT || row >= KLM_TUNE_MAX_DIM || col >= KLM_TUNE_MAX_DIM) {
		return false;
	}
	klm_table_t* t = &c->t[table];
	if (!t->info_ok || !t->writable || row >= t->rows || col >= t->cols) {
		return false;
	}
	for (int i = 0; i < c->q_count; i++) {
		klm_job_t* j = queued(c, i);
		if (j->op == KLM_OP_WRITE_CELL && j->table == table && j->a == row && j->b == col) {
			j->value = value;
			t->cell[row][col] = value;
			return true;
		}
	}
	if (!push(c, (klm_job_t){ .op = KLM_OP_WRITE_CELL, .table = table, .a = row, .b = col, .value = value })) {
		return false;
	}
	t->pending[row] |= 1u << col;
	t->cell[row][col] = value;
	return true;
}

bool klm_tune_simple(klm_tune_t* c, uint8_t op, uint8_t bits) {
	if (op != KLM_OP_BURN && op != KLM_OP_LTFT_MODE && op != KLM_OP_LTFT_APPLY && op != KLM_OP_LTFT_RESET) {
		return false;
	}
	return push(c, (klm_job_t){ .op = op, .a = bits });
}

bool klm_tune_idle(const klm_tune_t* c) {
	return !c->busy && c->q_count == 0;
}

/* ------------------------------------------------------------------ results */

static bool is_user_action(uint8_t op) {
	return op == KLM_OP_WRITE_CELL || op == KLM_OP_BURN || op == KLM_OP_LTFT_MODE || op == KLM_OP_LTFT_APPLY
		|| op == KLM_OP_LTFT_RESET;
}

static void report(klm_tune_t* c, uint8_t op, uint8_t status, uint32_t now_ms) {
	if (status != KLM_ST_OK && status != KLM_ST_TIMEOUT) {
		c->refused++;
	}
	if (is_user_action(op) || status != KLM_ST_OK) {
		c->last_op = op;
		c->last_status = status;
		c->last_status_ms = now_ms;
		c->result_counter++;
	}
}

static void finish(klm_tune_t* c) {
	c->busy = false;
}

static void give_up(klm_tune_t* c, uint32_t now_ms) {
	c->timeouts++;
	if (c->cur.op == KLM_OP_WRITE_CELL) {
		/* Unknown outcome: re-read that row so the cache shows what the ECU really has. */
		klm_table_t* t = &c->t[c->cur.table];
		t->pending[c->cur.a] &= ~(1u << c->cur.b);
		t->row_ok &= ~(1u << c->cur.a);
		push(c, (klm_job_t){ .op = KLM_OP_READ_ROW, .table = c->cur.table, .a = c->cur.a });
	}
	report(c, c->cur.op, KLM_ST_TIMEOUT, now_ms);
	finish(c);
}

void klm_tune_tick(klm_tune_t* c, uint32_t now_ms, klm_send_fn send, void* ctx) {
	if (c->busy && !c->need_send && (uint32_t)(now_ms - c->sent_ms) > KLM_TUNE_TIMEOUT_MS) {
		if (++c->cur.tries >= KLM_TUNE_TRIES) {
			give_up(c, now_ms);
		} else {
			c->need_send = true; /* retry: every op is safe to repeat */
		}
	}

	if (!c->busy && c->q_count > 0) {
		c->cur = c->queue[c->q_head];
		c->q_head = (c->q_head + 1) % KLM_TUNE_QUEUE;
		c->q_count--;
		c->busy = true;
		c->need_send = true;
		c->cur.tries = 0;
		c->stream_mask = 0; /* kept across retries: a retry only has to fill the gaps */
	}

	if (c->busy && c->need_send) {
		c->seq++;
		uint8_t out[8];
		const klm_job_t* j = &c->cur;
		uint32_t id;
		switch (j->op) {
		case KLM_OP_WRITE_CELL:
			id = klm_tune_encode(c->base_id, j->op, c->seq, j->table, j->a, j->b, (uint16_t)j->value, out);
			break;
		case KLM_OP_INFO:
			id = klm_tune_encode(c->base_id, j->op, c->seq, j->table, 0, 0, 0, out);
			break;
		case KLM_OP_READ_ROW:
		case KLM_OP_READ_AXIS:
			id = klm_tune_encode(c->base_id, j->op, c->seq, j->table, j->a, 0, 0, out);
			break;
		default: /* BURN, LTFT_*: mode bits in byte 2 */
			id = klm_tune_encode(c->base_id, j->op, c->seq, j->a, 0, 0, 0, out);
			break;
		}
		send(ctx, id, out);
		c->sent_ms = now_ms;
		c->need_send = false;
	}
}

static uint8_t stream_count(const klm_tune_t* c) {
	const klm_table_t* t = &c->t[c->cur.table];
	if (c->cur.op == KLM_OP_READ_ROW) {
		return t->cols;
	}
	return c->cur.a == 0 ? t->cols : t->rows;
}

bool klm_tune_on_reply(klm_tune_t* c, const uint8_t d[8], uint8_t dlc, uint32_t now_ms) {
	if (dlc != 8 || klm_crc8(c->base_id + KLM_TUNE_REPLY, d) != d[7]) {
		return false;
	}
	if (!c->busy || d[0] != (uint8_t)(c->cur.op | 0x80) || d[1] != c->seq) {
		return false; /* late answer to a retried or abandoned request */
	}
	klm_job_t* j = &c->cur;
	klm_table_t* t = &c->t[j->table < KLM_TBL_COUNT ? j->table : 0];
	const uint8_t status = d[2];
	c->sent_ms = now_ms; /* a live stream keeps the timeout away */

	switch (j->op) {
	case KLM_OP_INFO:
		if (status == KLM_ST_OK && d[3] <= KLM_TUNE_MAX_DIM && d[4] <= KLM_TUNE_MAX_DIM) {
			t->rows = d[3];
			t->cols = d[4];
			t->writable = d[5] & 1;
			t->is_signed = (d[5] >> 1) & 1;
			t->info_ok = true;
			queue_rows(c, j->table, t->rows);
		}
		report(c, j->op, status, now_ms);
		finish(c);
		return true;

	case KLM_OP_READ_ROW:
	case KLM_OP_READ_AXIS: {
		if (d[2] == 0xFF) {
			report(c, j->op, d[3], now_ms);
			finish(c);
			return true;
		}
		if (!t->info_ok) {
			finish(c);
			return true;
		}
		const uint8_t count = stream_count(c);
		const uint8_t idx = d[2];
		for (int k = 0; k < 2; k++) {
			const uint8_t i = idx + k;
			if (i >= count || i >= KLM_TUNE_MAX_DIM) {
				break;
			}
			const uint16_t w = rd_u16(d, 3 + 2 * k);
			if (j->op == KLM_OP_READ_ROW) {
				/* a cell with a write in flight keeps the user's value */
				if (!((t->pending[j->a] >> i) & 1)) {
					t->cell[j->a][i] = wire_to_raw(t, w);
				}
			} else {
				t->axis[j->a][i] = w;
			}
			c->stream_mask |= 1u << i;
		}
		const uint32_t all = count >= 32 ? 0xFFFFFFFFu : ((1u << count) - 1);
		if ((c->stream_mask & all) == all) {
			if (j->op == KLM_OP_READ_ROW) {
				t->row_ok |= 1u << j->a;
			} else {
				t->axis_ok[j->a] = true;
			}
			finish(c);
		}
		return true;
	}

	case KLM_OP_WRITE_CELL: {
		/* The echo is the value now in ECU RAM, accepted or not: the cache follows it. */
		const uint8_t row = d[3], col = d[4];
		if (row == j->a && col == j->b && row < KLM_TUNE_MAX_DIM && col < KLM_TUNE_MAX_DIM) {
			t->pending[row] &= ~(1u << col);
			bool newer = false;
			for (int i = 0; i < c->q_count; i++) {
				klm_job_t* q = queued(c, i);
				if (q->op == KLM_OP_WRITE_CELL && q->table == j->table && q->a == row && q->b == col) {
					newer = true;
					t->pending[row] |= 1u << col;
				}
			}
			if (!newer) {
				t->cell[row][col] = wire_to_raw(t, rd_u16(d, 5));
			}
		}
		if (status == KLM_ST_OK) {
			c->writes_ok++;
		}
		report(c, j->op, status, now_ms);
		finish(c);
		return true;
	}

	default:
		report(c, j->op, status, now_ms);
		finish(c);
		return true;
	}
}

const char* klm_tune_status_text(uint8_t status) {
	switch (status) {
	case KLM_ST_OK: return "OK";
	case KLM_ST_BAD_OP: return "Operation inconnue de l'ECU";
	case KLM_ST_BAD_TABLE: return "Table inconnue de l'ECU";
	case KLM_ST_BAD_INDEX: return "Case hors table";
	case KLM_ST_OUT_OF_RANGE: return "Valeur hors limites";
	case KLM_ST_STEP_TOO_LARGE: return "Pas trop grand, refuse";
	case KLM_ST_READ_ONLY: return "Table en lecture seule";
	case KLM_ST_ENGINE_RUNNING: return "Arreter le moteur 10 s";
	case KLM_ST_ACCESS_DENIED: return "Acces refuse (reglage ECU)";
	case KLM_ST_LOCKED: return "Tune verrouille";
	case KLM_ST_NO_LINK: return "Pas de liaison dash";
	case KLM_ST_NO_LTFT: return "LTFT absent du firmware";
	case KLM_ST_TIMEOUT: return "Pas de reponse de l'ECU";
	default: return "Erreur inconnue";
	}
}

int klm_tune_nearest(const uint16_t* bins, uint8_t n, float v) {
	if (n == 0 || isnan(v)) {
		return -1;
	}
	int best = 0;
	float best_d = fabsf(v - bins[0]);
	for (int i = 1; i < n; i++) {
		const float dist = fabsf(v - bins[i]);
		if (dist < best_d) {
			best_d = dist;
			best = i;
		}
	}
	return best;
}

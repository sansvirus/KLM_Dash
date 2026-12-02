/*
 * KL Motorsport dash, protocol v1.1 table service, dash side (client).
 *
 * Wire spec: sansvirus/epicefi_fw firmware/controllers/can/klm_dash.md section 7.
 * ECU side: firmware/controllers/can/can_dash_klm_tune.cpp.
 *
 * Keeps a local copy of the VE, ignition and LTFT (bank 1) tables, and runs one request at a
 * time to the ECU with timeout + retry. Portable C99 and not thread-safe: the caller serialises
 * every call (the dash wraps it in a mutex).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KLM_TUNE_MAX_DIM 32
#define KLM_TUNE_QUEUE 64
#define KLM_TUNE_TIMEOUT_MS 250
#define KLM_TUNE_TRIES 3

/* Table numbers on the wire. */
enum { KLM_TBL_VE = 0, KLM_TBL_IGN = 1, KLM_TBL_LTFT1 = 2, KLM_TBL_COUNT = 3 };

/* Operations (request byte 0). */
enum {
	KLM_OP_INFO = 0x01,
	KLM_OP_READ_ROW = 0x02,
	KLM_OP_READ_AXIS = 0x03,
	KLM_OP_WRITE_CELL = 0x04,
	KLM_OP_BURN = 0x05,
	KLM_OP_LTFT_MODE = 0x06,
	KLM_OP_LTFT_APPLY = 0x07,
	KLM_OP_LTFT_RESET = 0x08,
};

/* Status codes (reply byte 2). 0xFE is local: no answer after KLM_TUNE_TRIES. */
enum {
	KLM_ST_OK = 0,
	KLM_ST_BAD_OP = 1,
	KLM_ST_BAD_TABLE = 2,
	KLM_ST_BAD_INDEX = 3,
	KLM_ST_OUT_OF_RANGE = 4,
	KLM_ST_STEP_TOO_LARGE = 5,
	KLM_ST_READ_ONLY = 6,
	KLM_ST_ENGINE_RUNNING = 7,
	KLM_ST_ACCESS_DENIED = 8,
	KLM_ST_LOCKED = 9,
	KLM_ST_NO_LINK = 10,
	KLM_ST_NO_LTFT = 11,
	KLM_ST_TIMEOUT = 0xFE,
};

/* Raw cell units: VE 0.01 %, ignition 0.01 deg, LTFT 0.01 %. */
typedef struct {
	bool info_ok;
	uint8_t rows;
	uint8_t cols;
	bool writable;
	bool is_signed;
	bool axis_ok[2];                          /* 0 = RPM (columns), 1 = load (rows) */
	uint16_t axis[2][KLM_TUNE_MAX_DIM];
	uint32_t row_ok;                          /* bit r: row r loaded */
	int32_t cell[KLM_TUNE_MAX_DIM][KLM_TUNE_MAX_DIM];
	uint32_t pending[KLM_TUNE_MAX_DIM];       /* bit c of row r: a write is queued or in flight */
} klm_table_t;

typedef struct {
	uint8_t op;
	uint8_t table;
	uint8_t a;      /* row / axis / LTFT mode bits */
	uint8_t b;      /* column */
	int32_t value;
	uint8_t tries;
} klm_job_t;

typedef void (*klm_send_fn)(void* ctx, uint32_t id, const uint8_t data[8]);

typedef struct {
	uint32_t base_id;
	klm_table_t t[KLM_TBL_COUNT];

	klm_job_t queue[KLM_TUNE_QUEUE];
	uint8_t q_head;
	uint8_t q_count;

	bool busy;
	klm_job_t cur;
	uint8_t seq;
	uint32_t sent_ms;
	bool need_send;
	uint32_t stream_mask; /* indexes received in the current READ stream */

	/* Last result of a user action (write, burn, LTFT): what the UI shows. */
	uint8_t last_op;
	uint8_t last_status;
	uint32_t last_status_ms;
	uint32_t result_counter; /* bumps on every user-action result */

	uint32_t writes_ok;
	uint32_t refused;
	uint32_t timeouts;
} klm_tune_t;

void klm_tune_init(klm_tune_t* c, uint32_t base_id);

/* Forget a table and queue INFO, both axes and every row. */
void klm_tune_sync(klm_tune_t* c, uint8_t table);
/* Re-read the rows only (LTFT live view); needs INFO already. */
void klm_tune_refresh_rows(klm_tune_t* c, uint8_t table);
bool klm_tune_table_ready(const klm_tune_t* c, uint8_t table);
/* rows loaded / rows total, for a progress readout */
uint8_t klm_tune_rows_loaded(const klm_tune_t* c, uint8_t table);

/*
 * Queue an absolute write. A write already queued for the same cell is updated instead, so fast
 * taps coalesce. The cached value shows the request at once and is corrected by the ECU's echo.
 */
bool klm_tune_write(klm_tune_t* c, uint8_t table, uint8_t row, uint8_t col, int32_t value);

/* BURN, LTFT_MODE (mode bits in `bits`), LTFT_APPLY, LTFT_RESET. */
bool klm_tune_simple(klm_tune_t* c, uint8_t op, uint8_t bits);

bool klm_tune_idle(const klm_tune_t* c);

/* Call every few ms: sends the next request, handles timeouts and retries. */
void klm_tune_tick(klm_tune_t* c, uint32_t now_ms, klm_send_fn send, void* ctx);

/* Feed a frame received on base+KLM_TUNE_REPLY. Returns true if it was ours and applied. */
bool klm_tune_on_reply(klm_tune_t* c, const uint8_t d[8], uint8_t dlc, uint32_t now_ms);

/* Builds a request frame; returns the CAN ID. */
uint32_t klm_tune_encode(uint32_t base_id, uint8_t op, uint8_t seq, uint8_t p2, uint8_t p3, uint8_t p4,
	uint16_t v, uint8_t out[8]);

/* French, no accents (LVGL fonts), short enough for one line. */
const char* klm_tune_status_text(uint8_t status);

/* Index of the bin nearest to v (bins ascending), -1 if the axis is not loaded. */
int klm_tune_nearest(const uint16_t* bins, uint8_t n, float v);

#ifdef __cplusplus
}
#endif

#pragma once
/*
 * epicEFI ECU, read-only, over its own "EPIC CAN" variable interface: works with a standard
 * epicEFI firmware, nothing to add to the ECU.
 *
 * Source: epicEFI/epicefi_fw firmware/controllers/can/epic_can.{h,cpp}, master c9ce881
 * (2026-11-30). Standard 11-bit IDs, big endian, one variable per frame:
 *   request  0x700 + ecuCanId   [0..3] djb2 hash of the lower-cased variable name
 *   response 0x720 + ecuCanId   [0..3] same hash, [4..7] value as float32
 * ecuCanId: low 4 bits, 1 by default. The ECU answers from its live data first, then its
 * settings, only for names its lua_hash_policy.tsv marks readable; anything else gets NO answer
 * (so a variable this firmware does not have stays "--"). The same response ID also carries the
 * unsolicited MEGA_EPIC_1_OUT_SLOW word, which is ignored here (unknown hash).
 * ECU side needs CAN read enabled and the bus not in listen-only mode. Writes (0x780) are never
 * sent: this dash only reads.
 *
 * Each variable is polled at its own period; one that never answers is asked again only every
 * EPIC_RETRY_SLOW_MS, so a missing name costs almost nothing on the bus.
 */
#include <stdbool.h>
#include <stdint.h>

#include "klm_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EPIC_ID_VAR_REQ 0x700
#define EPIC_ID_VAR_RES 0x720
#define EPIC_MISS_LIMIT 5            /* unanswered requests in a row before slowing down */
#define EPIC_RETRY_SLOW_MS 2000

typedef struct {
	const char* name;  /* epicEFI output channel (or setting) name */
	int32_t hash;      /* filled by epic_poll_init() */
	uint16_t period_ms;
	uint8_t field;     /* EPIC_F_* */
} epic_var_t;

#define EPIC_VAR_MAX 40

typedef struct {
	uint8_t ecu_id;
	uint32_t next_ms[EPIC_VAR_MAX];
	uint8_t misses[EPIC_VAR_MAX];
	bool answered[EPIC_VAR_MAX];
	uint32_t requests;
	uint32_t answers;
	bool started;
} epic_poll_t;

/* djb2 over the lower-cased name, as epicEFI's djb2lowerCase() (efilib.cpp). */
int32_t epic_hash(const char* name);

int epic_var_count(void);
const epic_var_t* epic_var_at(int i);

void epic_poll_init(epic_poll_t* p, uint8_t ecu_id);

/*
 * Requests due at now_ms, most urgent first, at most max: writes the CAN id and 8 data bytes of
 * each into ids[] / data[][8] and returns how many. Call often (every few ms).
 */
int epic_poll(epic_poll_t* p, uint32_t now_ms, uint32_t* ids, uint8_t (*data)[8], int max);

/* Decodes one frame into s if it is an answer for a polled variable. Returns true if used. */
bool epic_decode(epic_poll_t* p, klm_ecu_state_t* s, uint32_t id, const uint8_t* d, uint8_t dlc, uint32_t now_ms);

/* Variables this ECU has answered, and the name of the i-th one that never answered (NULL past the end). */
int epic_answered_count(const epic_poll_t* p);
const char* epic_missing_name(const epic_poll_t* p, int i);

#ifdef __cplusplus
}
#endif

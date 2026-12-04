/*
 * What a dash button does. Used by the bottom bar slots and by button tiles on the COURSE page.
 *
 * Ids are stored in NVS, so they never change meaning:
 *   1..63         built-in functions on the command frame bits (launch, ALS, pit, cruise...)
 *   0x100 + n     ECU button-box command n (ts_buttonbox_e in the firmware, protocol v1.1)
 *   0             empty slot
 * Pure C, no LVGL: tested on the host (test/test_actions.c).
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "klm_protocol.h"

#define ACTION_NONE 0
#define ACTION_BBOX_BASE 0x100

typedef enum {
	ACT_LATCH,     /* press = on/off, the dash keeps the level (bit of the command frame) */
	ACT_HOLD,      /* on while pressed */
	ACT_PULSE,     /* short pulse per press */
	ACT_TC_CYCLE,  /* TC preset 1 -> 2 -> 3 -> 4 */
	ACT_BBOX,      /* one ECU button-box command per press */
} action_kind_t;

typedef struct {
	uint16_t id;
	const char* name;   /* short, fits a 120 px button; no accents (LVGL fonts) */
	const char* group;  /* picker section */
	action_kind_t kind;
	uint16_t arg;       /* bit number (LATCH/HOLD/PULSE) or button-box command (BBOX) */
	uint32_t color;     /* background when on */
} action_t;

/* NULL for an unknown id or ACTION_NONE. */
const action_t* action_get(uint16_t id);
int action_count(void);
const action_t* action_at(int index);

/*
 * What the ECU says about it: 1 on, 0 off, -1 the ECU reports no state for this action.
 * `latched` is the dash's own level for ACT_LATCH.
 */
int action_ecu_state(const action_t* a, const klm_ecu_state_t* e);

/* Lambda trim shown x this factor (stoich when the dash shows AFR, else 1). */
void actions_set_mixture_scale(float k);

/* A live value worth showing under the name (lambda trim, ETB map, TC trim); false if none. */
bool action_value_text(const action_t* a, const klm_ecu_state_t* e, char* buf, size_t n);

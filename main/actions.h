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

/*
 * v1.3: what the ECU says the function behind this button is doing (B+0x0F, KLM_FN_*), counting
 * the KLM button box too; -1 when it does not apply (button-box command, TC cycle) or the ECU
 * has not sent B+0x0F (firmware before v1.3).
 */
int action_fn_state(const action_t* a, const klm_ecu_state_t* e);

/* Lambda trim shown x this factor (stoich when the dash shows AFR, else 1). */
void actions_set_mixture_scale(float k);

/* A live value worth showing under the name (lambda trim, ETB map, TC trim); false if none. */
bool action_value_text(const action_t* a, const klm_ecu_state_t* e, char* buf, size_t n);

/*
 * Indicators: on/off states the ECU reports (status tiles). Ids are stored in NVS, never reuse.
 */
enum {
	IND_ALS_TUNE = 1, IND_ALS_SWITCH = 2, IND_ALS_ACTIVE = 3, IND_ALS_IDLE = 4, IND_ALS_TIMEOUT = 5,
	IND_LAUNCH_ARMED = 6, IND_LAUNCH_ACTIVE = 7, IND_FLAT_SHIFT = 8, IND_TC_ON = 9, IND_TC_ACTIVE = 10,
	IND_PIT = 11, IND_MAP2 = 12, IND_DFCO = 13, IND_FAN1 = 14, IND_FAN2 = 15, IND_PUMP = 16,
	IND_CUT = 17, IND_CEL = 18, IND_SHIFT = 19, IND_CRUISE = 20, IND_LINK = 21, IND_BOX_LINK = 22,
};

typedef struct {
	uint16_t id;
	const char* name;
	const char* group;
	uint32_t on_bg;
	uint32_t on_fg;
} indicator_t;

int indicator_count(void);
const indicator_t* indicator_at(int index);
const indicator_t* indicator_get(uint16_t id);
/* 1 on, 0 off. `text` gets the label to show (the name, or a state word for multi-state ones). */
int indicator_state(const indicator_t* ind, const klm_ecu_state_t* e, char* text, size_t n);

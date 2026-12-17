#include "actions.h"
#include "lang.h"

#include <math.h>
#include <stdio.h>

/* ts_buttonbox_e, firmware/controllers/algo/engine_types.h (epicefi_fw). Order is ABI. */
enum {
	BB_ETB_MAP_UP = 0, BB_ETB_MAP_DOWN, BB_ETB_MAP_RESET, BB_ETB_MAP_1, BB_ETB_MAP_2, BB_ETB_MAP_3, BB_ETB_MAP_4,
	BB_AFR_UP = 7, BB_AFR_DOWN, BB_AFR_RESET, BB_AFR_MAX, BB_AFR_MIN, BB_ALL_TRIM_RESET,
	BB_TOGGLE1 = 13,       /* ..20 = toggle 8 */
	BB_LUA1 = 21,          /* ..24 */
	BB_TC_UP = 25, BB_TC_DOWN, BB_TC_RESET, BB_TC_MAX, BB_TC_MIN, BB_TC_1, BB_TC_2, BB_TC_3, BB_TC_4,
	BB_TOGGLE9 = 34,       /* ..41 = toggle 16 */
	BB_BLEND_VE1 = 42,     /* ..48 */
	BB_KB0 = 55,           /* ..70 */
	BB_TRIP_A_KM = 76, BB_TRIP_B_KM, BB_TRIP_C_KM, BB_TRIP_A_FUEL, BB_TRIP_B_FUEL, BB_TRIP_C_FUEL,
};

#define BB(n) (ACTION_BBOX_BASE + (n))
#define C_BLUE 0x0C447C
#define C_CORAL 0x712B13
#define C_TEAL 0x085041
#define C_PURPLE 0x3C3489
#define C_AMBER 0x633806
#define C_NAVY 0x042C53
#define C_GREY 0x2C2C2A

static const action_t s_actions[] = {
	/* built-in, command frame bits */
	{ 1, "LAUNCH", "Course", ACT_LATCH, KLM_BTN_LAUNCH, C_BLUE },
	{ 2, "ALS", "Course", ACT_LATCH, KLM_BTN_ALS, C_CORAL },
	{ 3, "TC", "Course", ACT_LATCH, KLM_BTN_TC, C_TEAL },
	{ 4, "MAP 2", "Course", ACT_LATCH, KLM_BTN_MAP2, C_PURPLE },
	{ 8, "TC P-", "Course", ACT_TC_CYCLE, 0, C_TEAL },
	{ 5, "PIT", "Pit limiter", ACT_HOLD, KLM_BTN_PIT1, C_AMBER },
	{ 6, "PIT 2", "Pit limiter", ACT_HOLD, KLM_BTN_PIT2, C_AMBER },
	{ 7, "PIT 3", "Pit limiter", ACT_HOLD, KLM_BTN_PIT3, C_AMBER },
	{ 13, "CRUISE ON", "Cruise", ACT_PULSE, KLM_BTN_CRUISE_ENABLE, C_NAVY },
	{ 14, "SET", "Cruise", ACT_PULSE, KLM_BTN_CRUISE_SET, C_NAVY },
	{ 15, "RES", "Cruise", ACT_PULSE, KLM_BTN_CRUISE_RESUME, C_NAVY },
	{ 16, "CRUISE +", "Cruise", ACT_PULSE, KLM_BTN_CRUISE_INC, C_NAVY },
	{ 17, "CRUISE -", "Cruise", ACT_PULSE, KLM_BTN_CRUISE_DEC, C_NAVY },
	{ 18, "CRUISE OFF", "Cruise", ACT_PULSE, KLM_BTN_CRUISE_OFF, C_NAVY },

	/* ECU button box (protocol v1.1) */
	{ BB(BB_TC_UP), "TC +", "Trim TC", ACT_BBOX, BB_TC_UP, C_TEAL },
	{ BB(BB_TC_DOWN), "TC -", "Trim TC", ACT_BBOX, BB_TC_DOWN, C_TEAL },
	{ BB(BB_TC_RESET), "TC 0", "Trim TC", ACT_BBOX, BB_TC_RESET, C_TEAL },
	{ BB(BB_TC_MAX), "TC max", "Trim TC", ACT_BBOX, BB_TC_MAX, C_TEAL },
	{ BB(BB_TC_MIN), "TC min", "Trim TC", ACT_BBOX, BB_TC_MIN, C_TEAL },
	{ BB(BB_TC_1), "TC P1", "Trim TC", ACT_BBOX, BB_TC_1, C_TEAL },
	{ BB(BB_TC_2), "TC P2", "Trim TC", ACT_BBOX, BB_TC_2, C_TEAL },
	{ BB(BB_TC_3), "TC P3", "Trim TC", ACT_BBOX, BB_TC_3, C_TEAL },
	{ BB(BB_TC_4), "TC P4", "Trim TC", ACT_BBOX, BB_TC_4, C_TEAL },

	{ BB(BB_AFR_UP), "Lambda +", "Trim lambda", ACT_BBOX, BB_AFR_UP, C_PURPLE },
	{ BB(BB_AFR_DOWN), "Lambda -", "Trim lambda", ACT_BBOX, BB_AFR_DOWN, C_PURPLE },
	{ BB(BB_AFR_RESET), "Lambda 0", "Trim lambda", ACT_BBOX, BB_AFR_RESET, C_PURPLE },
	{ BB(BB_AFR_MAX), "Lambda max", "Trim lambda", ACT_BBOX, BB_AFR_MAX, C_PURPLE },
	{ BB(BB_AFR_MIN), "Lambda min", "Trim lambda", ACT_BBOX, BB_AFR_MIN, C_PURPLE },
	{ BB(BB_ALL_TRIM_RESET), "RAZ trims", "Trim lambda", ACT_BBOX, BB_ALL_TRIM_RESET, C_GREY },

	{ BB(BB_ETB_MAP_UP), "ETB +", "Map ETB", ACT_BBOX, BB_ETB_MAP_UP, C_BLUE },
	{ BB(BB_ETB_MAP_DOWN), "ETB -", "Map ETB", ACT_BBOX, BB_ETB_MAP_DOWN, C_BLUE },
	{ BB(BB_ETB_MAP_RESET), "ETB reset", "Map ETB", ACT_BBOX, BB_ETB_MAP_RESET, C_BLUE },
	{ BB(BB_ETB_MAP_1), "ETB 1", "Map ETB", ACT_BBOX, BB_ETB_MAP_1, C_BLUE },
	{ BB(BB_ETB_MAP_2), "ETB 2", "Map ETB", ACT_BBOX, BB_ETB_MAP_2, C_BLUE },
	{ BB(BB_ETB_MAP_3), "ETB 3", "Map ETB", ACT_BBOX, BB_ETB_MAP_3, C_BLUE },
	{ BB(BB_ETB_MAP_4), "ETB 4", "Map ETB", ACT_BBOX, BB_ETB_MAP_4, C_BLUE },

	{ BB(BB_TOGGLE1 + 0), "Toggle 1", "Toggles CAN", ACT_BBOX, BB_TOGGLE1 + 0, C_NAVY },
	{ BB(BB_TOGGLE1 + 1), "Toggle 2", "Toggles CAN", ACT_BBOX, BB_TOGGLE1 + 1, C_NAVY },
	{ BB(BB_TOGGLE1 + 2), "Toggle 3", "Toggles CAN", ACT_BBOX, BB_TOGGLE1 + 2, C_NAVY },
	{ BB(BB_TOGGLE1 + 3), "Toggle 4", "Toggles CAN", ACT_BBOX, BB_TOGGLE1 + 3, C_NAVY },
	{ BB(BB_TOGGLE1 + 4), "Toggle 5", "Toggles CAN", ACT_BBOX, BB_TOGGLE1 + 4, C_NAVY },
	{ BB(BB_TOGGLE1 + 5), "Toggle 6", "Toggles CAN", ACT_BBOX, BB_TOGGLE1 + 5, C_NAVY },
	{ BB(BB_TOGGLE1 + 6), "Toggle 7", "Toggles CAN", ACT_BBOX, BB_TOGGLE1 + 6, C_NAVY },
	{ BB(BB_TOGGLE1 + 7), "Toggle 8", "Toggles CAN", ACT_BBOX, BB_TOGGLE1 + 7, C_NAVY },
	{ BB(BB_TOGGLE9 + 0), "Toggle 9", "Toggles CAN", ACT_BBOX, BB_TOGGLE9 + 0, C_NAVY },
	{ BB(BB_TOGGLE9 + 1), "Toggle 10", "Toggles CAN", ACT_BBOX, BB_TOGGLE9 + 1, C_NAVY },
	{ BB(BB_TOGGLE9 + 2), "Toggle 11", "Toggles CAN", ACT_BBOX, BB_TOGGLE9 + 2, C_NAVY },
	{ BB(BB_TOGGLE9 + 3), "Toggle 12", "Toggles CAN", ACT_BBOX, BB_TOGGLE9 + 3, C_NAVY },
	{ BB(BB_TOGGLE9 + 4), "Toggle 13", "Toggles CAN", ACT_BBOX, BB_TOGGLE9 + 4, C_NAVY },
	{ BB(BB_TOGGLE9 + 5), "Toggle 14", "Toggles CAN", ACT_BBOX, BB_TOGGLE9 + 5, C_NAVY },
	{ BB(BB_TOGGLE9 + 6), "Toggle 15", "Toggles CAN", ACT_BBOX, BB_TOGGLE9 + 6, C_NAVY },
	{ BB(BB_TOGGLE9 + 7), "Toggle 16", "Toggles CAN", ACT_BBOX, BB_TOGGLE9 + 7, C_NAVY },

	{ BB(BB_BLEND_VE1 + 0), "Blend VE 1", "Blends", ACT_BBOX, BB_BLEND_VE1 + 0, C_PURPLE },
	{ BB(BB_BLEND_VE1 + 1), "Blend VE 2", "Blends", ACT_BBOX, BB_BLEND_VE1 + 1, C_PURPLE },
	{ BB(BB_BLEND_VE1 + 2), "Blend IGN 1", "Blends", ACT_BBOX, BB_BLEND_VE1 + 2, C_PURPLE },
	{ BB(BB_BLEND_VE1 + 3), "Blend IGN 2", "Blends", ACT_BBOX, BB_BLEND_VE1 + 3, C_PURPLE },
	{ BB(BB_BLEND_VE1 + 4), "Blend AFR", "Blends", ACT_BBOX, BB_BLEND_VE1 + 4, C_PURPLE },
	{ BB(BB_BLEND_VE1 + 5), "Blend boost CL", "Blends", ACT_BBOX, BB_BLEND_VE1 + 5, C_PURPLE },
	{ BB(BB_BLEND_VE1 + 6), "Blend boost OL", "Blends", ACT_BBOX, BB_BLEND_VE1 + 6, C_PURPLE },

	{ BB(BB_LUA1 + 0), "Lua 1", "Commandes Lua", ACT_BBOX, BB_LUA1 + 0, C_GREY },
	{ BB(BB_LUA1 + 1), "Lua 2", "Commandes Lua", ACT_BBOX, BB_LUA1 + 1, C_GREY },
	{ BB(BB_LUA1 + 2), "Lua 3", "Commandes Lua", ACT_BBOX, BB_LUA1 + 2, C_GREY },
	{ BB(BB_LUA1 + 3), "Lua 4", "Commandes Lua", ACT_BBOX, BB_LUA1 + 3, C_GREY },

	{ BB(BB_KB0 + 0), "Clavier 0", "Clavier CAN", ACT_BBOX, BB_KB0 + 0, C_GREY },
	{ BB(BB_KB0 + 1), "Clavier 1", "Clavier CAN", ACT_BBOX, BB_KB0 + 1, C_GREY },
	{ BB(BB_KB0 + 2), "Clavier 2", "Clavier CAN", ACT_BBOX, BB_KB0 + 2, C_GREY },
	{ BB(BB_KB0 + 3), "Clavier 3", "Clavier CAN", ACT_BBOX, BB_KB0 + 3, C_GREY },
	{ BB(BB_KB0 + 4), "Clavier 4", "Clavier CAN", ACT_BBOX, BB_KB0 + 4, C_GREY },
	{ BB(BB_KB0 + 5), "Clavier 5", "Clavier CAN", ACT_BBOX, BB_KB0 + 5, C_GREY },
	{ BB(BB_KB0 + 6), "Clavier 6", "Clavier CAN", ACT_BBOX, BB_KB0 + 6, C_GREY },
	{ BB(BB_KB0 + 7), "Clavier 7", "Clavier CAN", ACT_BBOX, BB_KB0 + 7, C_GREY },
	{ BB(BB_KB0 + 8), "Clavier 8", "Clavier CAN", ACT_BBOX, BB_KB0 + 8, C_GREY },
	{ BB(BB_KB0 + 9), "Clavier 9", "Clavier CAN", ACT_BBOX, BB_KB0 + 9, C_GREY },
	{ BB(BB_KB0 + 10), "Clavier 10", "Clavier CAN", ACT_BBOX, BB_KB0 + 10, C_GREY },
	{ BB(BB_KB0 + 11), "Clavier 11", "Clavier CAN", ACT_BBOX, BB_KB0 + 11, C_GREY },
	{ BB(BB_KB0 + 12), "Clavier 12", "Clavier CAN", ACT_BBOX, BB_KB0 + 12, C_GREY },
	{ BB(BB_KB0 + 13), "Clavier 13", "Clavier CAN", ACT_BBOX, BB_KB0 + 13, C_GREY },
	{ BB(BB_KB0 + 14), "Clavier 14", "Clavier CAN", ACT_BBOX, BB_KB0 + 14, C_GREY },
	{ BB(BB_KB0 + 15), "Clavier 15", "Clavier CAN", ACT_BBOX, BB_KB0 + 15, C_GREY },

	{ BB(BB_TRIP_A_KM), "RAZ trip A", "Compteurs", ACT_BBOX, BB_TRIP_A_KM, C_GREY },
	{ BB(BB_TRIP_B_KM), "RAZ trip B", "Compteurs", ACT_BBOX, BB_TRIP_B_KM, C_GREY },
	{ BB(BB_TRIP_C_KM), "RAZ trip C", "Compteurs", ACT_BBOX, BB_TRIP_C_KM, C_GREY },
	{ BB(BB_TRIP_A_FUEL), "RAZ conso A", "Compteurs", ACT_BBOX, BB_TRIP_A_FUEL, C_GREY },
	{ BB(BB_TRIP_B_FUEL), "RAZ conso B", "Compteurs", ACT_BBOX, BB_TRIP_B_FUEL, C_GREY },
	{ BB(BB_TRIP_C_FUEL), "RAZ conso C", "Compteurs", ACT_BBOX, BB_TRIP_C_FUEL, C_GREY },
};

#define ACTION_TOTAL ((int)(sizeof(s_actions) / sizeof(s_actions[0])))

static float s_mixture_scale = 1.0f;

void actions_set_mixture_scale(float k) {
	s_mixture_scale = k > 0 ? k : 1.0f;
}

const action_t* action_get(uint16_t id) {
	if (id == ACTION_NONE) {
		return NULL;
	}
	for (int i = 0; i < ACTION_TOTAL; i++) {
		if (s_actions[i].id == id) {
			return &s_actions[i];
		}
	}
	return NULL;
}

int action_count(void) {
	return ACTION_TOTAL;
}

const action_t* action_at(int index) {
	return index >= 0 && index < ACTION_TOTAL ? &s_actions[index] : NULL;
}

int action_ecu_state(const action_t* a, const klm_ecu_state_t* e) {
	if (!a) {
		return -1;
	}
	switch (a->kind) {
	case ACT_LATCH:
		switch (a->arg) {
		case KLM_BTN_LAUNCH: return e->launch_armed;
		case KLM_BTN_ALS: return e->als_switch;
		case KLM_BTN_TC: return e->tc_enabled;
		case KLM_BTN_MAP2: return e->table_switch;
		default: return -1;
		}
	case ACT_HOLD:
		return e->pit_limiter;
	case ACT_BBOX: {
		if (!e->seen[KLM_BUTTON_BOX]) {
			return -1;
		}
		const uint16_t c = a->arg;
		if (c >= BB_TOGGLE1 && c < BB_TOGGLE1 + 8) return (e->can_toggles >> (c - BB_TOGGLE1)) & 1;
		if (c >= BB_TOGGLE9 && c < BB_TOGGLE9 + 8) return (e->can_toggles >> (8 + c - BB_TOGGLE9)) & 1;
		if (c >= BB_BLEND_VE1 && c < BB_BLEND_VE1 + 7) return (e->blend_bits >> (c - BB_BLEND_VE1)) & 1;
		if (c >= BB_KB0 && c < BB_KB0 + 16) return (e->can_keyboard >> (c - BB_KB0)) & 1;
		if (c >= BB_ETB_MAP_1 && c <= BB_ETB_MAP_4) return e->etb_map == (c - BB_ETB_MAP_1 + 1);
		return -1;
	}
	default:
		return -1;
	}
}

int action_fn_state(const action_t* a, const klm_ecu_state_t* e) {
	if (!a || !e->seen[KLM_FUNCTIONS]) {
		return -1;
	}
	if (a->kind != ACT_LATCH && a->kind != ACT_HOLD && a->kind != ACT_PULSE) {
		return -1;
	}
	return a->arg < KLM_FN_COUNT ? e->fn_state[a->arg] : -1;
}

bool action_value_text(const action_t* a, const klm_ecu_state_t* e, char* buf, size_t n) {
	if (!a) {
		return false;
	}
	if (a->kind == ACT_TC_CYCLE || (a->kind == ACT_BBOX && a->arg >= BB_TC_UP && a->arg <= BB_TC_4)) {
		snprintf(buf, n, "%+d %%", e->tc_trim);
		return true;
	}
	if (a->kind != ACT_BBOX || !e->seen[KLM_BUTTON_BOX]) {
		return false;
	}
	if (a->arg >= BB_AFR_UP && a->arg <= BB_AFR_MIN && !isnan(e->afr_trim)) {
		snprintf(buf, n, "%+.2f", (double)(e->afr_trim * s_mixture_scale));
		return true;
	}
	if (a->arg <= BB_ETB_MAP_RESET) { /* BB_ETB_MAP_UP is 0 */
		snprintf(buf, n, "map %u", e->etb_map);
		return true;
	}
	return false;
}

/* ------------------------------------------------------------------ indicators */

#define IND_ALS_BG 0x4A1B0C
#define IND_ALS_FG 0xF0997B
#define IND_BLUE_BG 0x0C447C
#define IND_BLUE_FG 0xB5D4F4
#define IND_WARN_BG 0x633806
#define IND_WARN_FG 0xFAC775
#define IND_RED_BG 0x501313
#define IND_RED_FG 0xF7C1C1
#define IND_OK_BG 0x173404
#define IND_OK_FG 0xC0DD97


static const indicator_t s_ind[] = {
	{ IND_ALS_TUNE, "ALS tune", "ALS", IND_ALS_BG, IND_ALS_FG },
	{ IND_ALS_SWITCH, "ALS switch", "ALS", IND_ALS_BG, IND_ALS_FG },
	{ IND_ALS_ACTIVE, "ALS actif", "ALS", IND_ALS_BG, IND_ALS_FG },
	{ IND_ALS_IDLE, "ALS idle", "ALS", IND_ALS_BG, IND_ALS_FG },
	{ IND_ALS_TIMEOUT, "ALS temps max", "ALS", IND_WARN_BG, IND_WARN_FG },
	{ IND_LAUNCH_ARMED, "Launch arme", "Launch", IND_BLUE_BG, IND_BLUE_FG },
	{ IND_LAUNCH_ACTIVE, "Launch actif", "Launch", IND_BLUE_BG, IND_BLUE_FG },
	{ IND_FLAT_SHIFT, "Flat shift", "Launch", IND_BLUE_BG, IND_BLUE_FG },
	{ IND_TC_ON, "TC actif", "Launch", IND_BLUE_BG, IND_BLUE_FG },
	{ IND_TC_ACTIVE, "TC intervient", "Launch", IND_WARN_BG, IND_WARN_FG },
	{ IND_PIT, "Pit limiter", "Moteur", IND_WARN_BG, IND_WARN_FG },
	{ IND_MAP2, "Map 2", "Moteur", IND_BLUE_BG, IND_BLUE_FG },
	{ IND_DFCO, "DFCO", "Moteur", IND_BLUE_BG, IND_BLUE_FG },
	{ IND_FAN1, "Ventilo 1", "Moteur", IND_OK_BG, IND_OK_FG },
	{ IND_FAN2, "Ventilo 2", "Moteur", IND_OK_BG, IND_OK_FG },
	{ IND_PUMP, "Pompe", "Moteur", IND_OK_BG, IND_OK_FG },
	{ IND_CUT, "Coupure", "Moteur", IND_RED_BG, IND_RED_FG },
	{ IND_CEL, "Check engine", "Moteur", IND_WARN_BG, IND_WARN_FG },
	{ IND_SHIFT, "Shift light", "Moteur", IND_RED_BG, IND_RED_FG },
	{ IND_LINK, "Liaison dash", "Moteur", IND_OK_BG, IND_OK_FG },
	{ IND_BOX_LINK, "Liaison boite", "Moteur", IND_OK_BG, IND_OK_FG },
	{ IND_CRUISE, "Cruise", "Cruise", IND_OK_BG, IND_OK_FG },
};

#define IND_TOTAL ((int)(sizeof(s_ind) / sizeof(s_ind[0])))

int indicator_count(void) {
	return IND_TOTAL;
}

const indicator_t* indicator_at(int index) {
	return index >= 0 && index < IND_TOTAL ? &s_ind[index] : NULL;
}

const indicator_t* indicator_get(uint16_t id) {
	for (int i = 0; i < IND_TOTAL; i++) {
		if (s_ind[i].id == id) {
			return &s_ind[i];
		}
	}
	return NULL;
}

int indicator_state(const indicator_t* ind, const klm_ecu_state_t* e, char* text, size_t n) {
	if (!ind) {
		snprintf(text, n, "--");
		return 0;
	}
	snprintf(text, n, "%s", T(ind->name));
	switch (ind->id) {
	case IND_ALS_TUNE: return e->als_enabled;
	case IND_ALS_SWITCH: return e->als_switch;
	case IND_ALS_ACTIVE: return e->als_active;
	case IND_ALS_IDLE: return e->als_armed_idle;
	case IND_ALS_TIMEOUT: return e->als_timed_out;
	case IND_LAUNCH_ARMED: return e->launch_armed;
	case IND_LAUNCH_ACTIVE: return e->launch_active;
	case IND_FLAT_SHIFT: return e->flat_shift;
	case IND_TC_ON: return e->tc_enabled;
	case IND_TC_ACTIVE: return e->tc_active;
	case IND_PIT: return e->pit_limiter;
	case IND_MAP2: return e->table_switch;
	case IND_DFCO: return e->dfco;
	case IND_FAN1: return e->fan1;
	case IND_FAN2: return e->fan2;
	case IND_PUMP: return e->fuel_pump;
	case IND_CUT: return e->cut_active;
	case IND_CEL: return e->check_engine;
	case IND_SHIFT: return e->shift_light;
	case IND_LINK: return e->dash_link_ok;
	case IND_BOX_LINK: return e->box_link_ok;
	case IND_CRUISE: {
		static const char* words[4] = { "Cruise off", "Cruise arme", "Cruise engage", "Cruise suspendu" };
		snprintf(text, n, "%s", T(e->cruise_state < 4 ? words[e->cruise_state] : "Cruise ?"));
		return e->cruise_state == 2;
	}
	default: return 0;
	}
}

#include "epic_can.h"

#include <ctype.h>
#include <math.h>
#include <string.h>

enum {
	EPIC_F_RPM,
	EPIC_F_MAP,
	EPIC_F_TPS,
	EPIC_F_PEDAL,
	EPIC_F_SPEED,
	EPIC_F_GEAR,
	EPIC_F_LAMBDA1,
	EPIC_F_LAMBDA2,
	EPIC_F_LAMBDA_TARGET,
	EPIC_F_TIMING,
	EPIC_F_OIL_PRESS,
	EPIC_F_FUEL_PRESS,
	EPIC_F_VBATT,
	EPIC_F_BOOST_TARGET,
	EPIC_F_ETHANOL,
	EPIC_F_FUEL_LEVEL,
	EPIC_F_REV_LIMIT,
	EPIC_F_LAUNCH,
	EPIC_F_FUEL_PUMP,
	EPIC_F_CHECK_ENGINE,
	EPIC_F_TEMP,       /* + KLM_T_* */
	EPIC_F_EGT = EPIC_F_TEMP + KLM_TEMP_COUNT, /* + 0..7 */
};

/*
 * Names checked readable (R) in epicEFI master's lua_hash_policy.tsv (c9ce881); units from
 * output_channels.txt: kPa, %, deg C, V, km/h, lambda. rpmHardLimit is a setting (read through
 * the ECU's settings fallback). About 330 requests a second in all, so about 660 frames with the
 * answers: roughly 17 % of a 500 kbit/s bus (computed from frame sizes, not measured).
 */
static epic_var_t VARS[] = {
	{ "RPMValue", 0, 20, EPIC_F_RPM },
	{ "MAPValue", 0, 20, EPIC_F_MAP },
	{ "TPSValue", 0, 20, EPIC_F_TPS },
	{ "throttlePedalPosition", 0, 100, EPIC_F_PEDAL },
	{ "vehicleSpeedKph", 0, 50, EPIC_F_SPEED },
	{ "detectedGear", 0, 100, EPIC_F_GEAR },
	{ "lambdaValue", 0, 50, EPIC_F_LAMBDA1 },
	{ "lambdaValue2", 0, 100, EPIC_F_LAMBDA2 },
	{ "targetLambda", 0, 100, EPIC_F_LAMBDA_TARGET },
	{ "ignitionAdvanceCyl1", 0, 50, EPIC_F_TIMING },
	{ "oilPressure", 0, 100, EPIC_F_OIL_PRESS },
	{ "lowFuelPressure", 0, 100, EPIC_F_FUEL_PRESS },
	{ "VBatt", 0, 200, EPIC_F_VBATT },
	{ "boostboostControlTarget", 0, 200, EPIC_F_BOOST_TARGET },
	{ "flexPercent", 0, 500, EPIC_F_ETHANOL },
	{ "fuelTankLevel", 0, 1000, EPIC_F_FUEL_LEVEL },
	{ "rpmHardLimit", 0, 1000, EPIC_F_REV_LIMIT },
	{ "isLaunchCondition", 0, 100, EPIC_F_LAUNCH },
	{ "fuelPumpisFuelPumpOn", 0, 500, EPIC_F_FUEL_PUMP },
	{ "hasCriticalError", 0, 500, EPIC_F_CHECK_ENGINE },
	{ "coolant", 0, 500, EPIC_F_TEMP + KLM_T_CLT },
	{ "intake", 0, 500, EPIC_F_TEMP + KLM_T_IAT },
	{ "oilTemp", 0, 500, EPIC_F_TEMP + KLM_T_OIL },
	{ "fuelTemp", 0, 1000, EPIC_F_TEMP + KLM_T_FUEL },
	{ "ambientTemp", 0, 1000, EPIC_F_TEMP + KLM_T_AMBIENT },
	{ "auxTemp1", 0, 1000, EPIC_F_TEMP + KLM_T_AUX1 },
	{ "auxTemp2", 0, 1000, EPIC_F_TEMP + KLM_T_AUX2 },
	{ "internalMcuTemperature", 0, 1000, EPIC_F_TEMP + KLM_T_MCU },
	{ "egt1", 0, 200, EPIC_F_EGT + 0 },
	{ "egt2", 0, 200, EPIC_F_EGT + 1 },
	{ "egt3", 0, 200, EPIC_F_EGT + 2 },
	{ "egt4", 0, 200, EPIC_F_EGT + 3 },
	{ "egt5", 0, 200, EPIC_F_EGT + 4 },
	{ "egt6", 0, 200, EPIC_F_EGT + 5 },
	{ "egt7", 0, 200, EPIC_F_EGT + 6 },
	{ "egt8", 0, 200, EPIC_F_EGT + 7 },
};

#define N ((int)(sizeof(VARS) / sizeof(VARS[0])))
_Static_assert(sizeof(VARS) / sizeof(VARS[0]) <= EPIC_VAR_MAX, "EPIC_VAR_MAX too small");

int32_t epic_hash(const char* name) {
	uint32_t h = 5381;
	for (const unsigned char* c = (const unsigned char*)name; *c; c++) {
		h = h * 33u + (uint32_t)tolower(*c);
	}
	return (int32_t)h;
}

static void hashes_once(void) {
	if (VARS[0].hash == 0) {
		for (int i = 0; i < N; i++) {
			VARS[i].hash = epic_hash(VARS[i].name);
		}
	}
}

int epic_var_count(void) {
	return N;
}

const epic_var_t* epic_var_at(int i) {
	hashes_once();
	return i >= 0 && i < N ? &VARS[i] : NULL;
}

void epic_poll_init(epic_poll_t* p, uint8_t ecu_id) {
	hashes_once();
	memset(p, 0, sizeof(*p));
	p->ecu_id = ecu_id & 0x0F;
}

int epic_poll(epic_poll_t* p, uint32_t now_ms, uint32_t* ids, uint8_t (*data)[8], int max) {
	if (!p->started) {
		/* spread the first requests over 20 ms so they do not all leave at once */
		for (int i = 0; i < N; i++) {
			p->next_ms[i] = now_ms + (uint32_t)(i % 4) * 5u;
		}
		p->started = true;
	}
	int n = 0;
	while (n < max) {
		/* the most overdue variable first: fast ones keep their rate when the budget is short */
		int best = -1;
		int32_t late = -1;
		for (int i = 0; i < N; i++) {
			const int32_t l = (int32_t)(now_ms - p->next_ms[i]);
			if (l >= 0 && l > late) {
				late = l;
				best = i;
			}
		}
		if (best < 0) {
			break;
		}
		const epic_var_t* v = &VARS[best];
		const bool slow = !p->answered[best] && p->misses[best] >= EPIC_MISS_LIMIT;
		p->next_ms[best] = now_ms + (slow ? EPIC_RETRY_SLOW_MS : v->period_ms);
		if (p->misses[best] < 255) {
			p->misses[best]++; /* cleared by the answer */
		}
		ids[n] = EPIC_ID_VAR_REQ + (uint32_t)p->ecu_id;
		const uint32_t h = (uint32_t)v->hash;
		data[n][0] = (uint8_t)(h >> 24);
		data[n][1] = (uint8_t)(h >> 16);
		data[n][2] = (uint8_t)(h >> 8);
		data[n][3] = (uint8_t)h;
		data[n][4] = data[n][5] = data[n][6] = data[n][7] = 0;
		p->requests++;
		n++;
	}
	return n;
}

static void mark(klm_ecu_state_t* s, uint8_t slot, uint32_t now_ms) {
	s->last_rx_ms[slot] = now_ms;
	s->seen[slot] = true;
	s->rx_good++;
}

static void apply(klm_ecu_state_t* s, uint8_t field, float v, uint32_t now_ms) {
	if (field >= EPIC_F_EGT) {
		s->egt_c[field - EPIC_F_EGT] = v;
		mark(s, field - EPIC_F_EGT < 4 ? KLM_EGT_1_4 : KLM_EGT_5_8, now_ms);
		return;
	}
	if (field >= EPIC_F_TEMP) {
		s->temp_c[field - EPIC_F_TEMP] = v;
		mark(s, KLM_TEMP_A, now_ms);
		return;
	}
	switch (field) {
	case EPIC_F_RPM: s->rpm = v; mark(s, KLM_FAST, now_ms); break;
	case EPIC_F_MAP: s->map_kpa = v; mark(s, KLM_FAST, now_ms); break;
	case EPIC_F_TPS: s->tps_pct = v; mark(s, KLM_FAST, now_ms); break;
	case EPIC_F_PEDAL: s->pedal_pct = v; mark(s, KLM_FAST, now_ms); break;
	case EPIC_F_SPEED: s->speed_kph = v; mark(s, KLM_SPEED, now_ms); break;
	case EPIC_F_GEAR: s->gear = (int8_t)lroundf(v); mark(s, KLM_STATUS, now_ms); break;
	case EPIC_F_LAMBDA1: s->lambda1 = v > 0.0f ? v : NAN; mark(s, KLM_MIXTURE, now_ms); break;
	case EPIC_F_LAMBDA2: s->lambda2 = v > 0.0f ? v : NAN; mark(s, KLM_MIXTURE, now_ms); break;
	case EPIC_F_LAMBDA_TARGET: s->lambda_target = v; mark(s, KLM_MIXTURE, now_ms); break;
	case EPIC_F_TIMING: s->ign_timing_deg = v; mark(s, KLM_MIXTURE, now_ms); break;
	case EPIC_F_OIL_PRESS: s->oil_press_kpa = v; mark(s, KLM_PRESSURES, now_ms); break;
	case EPIC_F_FUEL_PRESS: s->fuel_press_kpa = v; mark(s, KLM_PRESSURES, now_ms); break;
	case EPIC_F_VBATT: s->vbatt = v; mark(s, KLM_PRESSURES, now_ms); break;
	case EPIC_F_BOOST_TARGET: s->boost_target_kpa = v; mark(s, KLM_PRESSURES, now_ms); break;
	case EPIC_F_ETHANOL: s->ethanol_pct = v; mark(s, KLM_SPEED, now_ms); break;
	case EPIC_F_FUEL_LEVEL: s->fuel_level_pct = v; mark(s, KLM_SPEED, now_ms); break;
	case EPIC_F_REV_LIMIT: s->rev_limit_rpm = v; mark(s, KLM_SPEED, now_ms); break;
	case EPIC_F_LAUNCH: s->launch_active = v != 0.0f; mark(s, KLM_STATUS, now_ms); break;
	case EPIC_F_FUEL_PUMP: s->fuel_pump = v != 0.0f; mark(s, KLM_STATUS, now_ms); break;
	case EPIC_F_CHECK_ENGINE: s->check_engine = v != 0.0f; mark(s, KLM_STATUS, now_ms); break;
	default: break;
	}
}

bool epic_decode(epic_poll_t* p, klm_ecu_state_t* s, uint32_t id, const uint8_t* d, uint8_t dlc, uint32_t now_ms) {
	if (id != EPIC_ID_VAR_RES + (uint32_t)p->ecu_id || dlc < 8) {
		return false;
	}
	const int32_t hash = (int32_t)(((uint32_t)d[0] << 24) | ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) | d[3]);
	for (int i = 0; i < N; i++) {
		if (VARS[i].hash != hash) {
			continue;
		}
		const uint32_t bits = ((uint32_t)d[4] << 24) | ((uint32_t)d[5] << 16) | ((uint32_t)d[6] << 8) | d[7];
		float v;
		memcpy(&v, &bits, sizeof(v));
		if (!isfinite(v)) {
			return true; /* answered, but nothing to show */
		}
		p->answered[i] = true;
		p->misses[i] = 0;
		p->answers++;
		apply(s, VARS[i].field, v, now_ms);
		return true;
	}
	return false; /* MEGA_EPIC_1_OUT_SLOW, or a variable another device asked for */
}

int epic_answered_count(const epic_poll_t* p) {
	int n = 0;
	for (int i = 0; i < N; i++) {
		n += p->answered[i];
	}
	return n;
}

const char* epic_missing_name(const epic_poll_t* p, int i) {
	for (int k = 0; k < N; k++) {
		if (!p->answered[k] && p->misses[k] >= EPIC_MISS_LIMIT && i-- == 0) {
			return VARS[k].name;
		}
	}
	return NULL;
}

#include "speeduino_can.h"

#include <math.h>

static uint16_t be16(const uint8_t* d) {
	return (uint16_t)((d[0] << 8) | d[1]);
}

static int16_t be16s(const uint8_t* d) {
	return (int16_t)be16(d);
}

static void mark(klm_ecu_state_t* s, uint8_t slot, uint32_t now_ms) {
	s->last_rx_ms[slot] = now_ms;
	s->seen[slot] = true;
	s->rx_good++;
}

/* Kelvin x10 -> degC; 0 means "not sent" (Speeduino's oil temperature, or a sensor it lacks). */
static float kelvin10(const uint8_t* d) {
	const uint16_t raw = be16(d);
	return raw == 0 ? NAN : (float)raw / 10.0f - 273.0f;
}

/* Absolute kPa x10 -> gauge kPa, as the KLM protocol and the pressure tiles use. */
static float gauge10(const uint8_t* d) {
	return (float)be16(d) / 10.0f - 101.3f;
}

static float lambda1000(const uint8_t* d) {
	const uint16_t raw = be16(d);
	return raw == 0 ? NAN : (float)raw / 1000.0f;
}

bool spd_decode(klm_ecu_state_t* s, uint32_t id, const uint8_t* d, uint8_t dlc, uint32_t now_ms) {
	if (dlc < 8) {
		return false;
	}
	switch (id) {
	case SPD_DATA1:
		s->rpm = (float)be16(d);
		s->map_kpa = (float)be16(d + 2) / 10.0f;
		s->tps_pct = (float)be16(d + 4) / 10.0f;
		mark(s, KLM_FAST, now_ms);
		return true;
	case SPD_DATA2:
		s->fuel_press_kpa = gauge10(d);
		s->oil_press_kpa = gauge10(d + 2);
		mark(s, KLM_PRESSURES, now_ms);
		return true;
	case SPD_DATA3:
		s->ign_timing_deg = (float)be16s(d + 4) / 10.0f;
		mark(s, KLM_MIXTURE, now_ms);
		return true;
	case SPD_LAMBDA:
		s->lambda1 = lambda1000(d);
		s->lambda2 = lambda1000(d + 2);
		mark(s, KLM_MIXTURE, now_ms);
		return true;
	case SPD_VSS:
		s->speed_kph = (float)be16(d) / 10.0f;
		s->gear = (int8_t)d[3];
		mark(s, KLM_SPEED, now_ms);
		return true;
	case SPD_DATA4:
		s->vbatt = (float)be16(d) / 10.0f;
		s->boost_target_kpa = (float)be16(d + 4) / 10.0f;
		mark(s, KLM_PRESSURES, now_ms);
		return true;
	case SPD_DATA5:
		s->temp_c[KLM_T_CLT] = kelvin10(d);
		s->temp_c[KLM_T_IAT] = kelvin10(d + 2);
		s->temp_c[KLM_T_FUEL] = kelvin10(d + 4);
		s->temp_c[KLM_T_OIL] = kelvin10(d + 6);
		mark(s, KLM_TEMP_A, now_ms);
		return true;
	default:
		return false; /* 0x364 pulse widths, 0x369 (no own content), anything else on the bus */
	}
}

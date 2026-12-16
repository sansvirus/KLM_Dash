#include "channels.h"
#include "lang.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>

#define FIELD_GETTER(fn, field) \
	static float fn(const klm_ecu_state_t* s) { return s->field; }

FIELD_GETTER(g_rpm, rpm)
FIELD_GETTER(g_map, map_kpa)
FIELD_GETTER(g_tps, tps_pct)
FIELD_GETTER(g_pedal, pedal_pct)
FIELD_GETTER(g_l1, lambda1)
FIELD_GETTER(g_l2, lambda2)
FIELD_GETTER(g_lt, lambda_target)
FIELD_GETTER(g_timing, ign_timing_deg)
FIELD_GETTER(g_oilp, oil_press_kpa)
FIELD_GETTER(g_fuelp, fuel_press_kpa)
FIELD_GETTER(g_vbatt, vbatt)
FIELD_GETTER(g_boost, boost_target_kpa)
FIELD_GETTER(g_speed, speed_kph)
FIELD_GETTER(g_cruise, cruise_target_kph)
FIELD_GETTER(g_revlim, rev_limit_rpm)
FIELD_GETTER(g_eth, ethanol_pct)
FIELD_GETTER(g_fuellvl, fuel_level_pct)
FIELD_GETTER(g_als_time, als_time_left_s)
FIELD_GETTER(g_als_cut, als_cut_pct)
FIELD_GETTER(g_als_timing, als_timing_deg)
FIELD_GETTER(g_inj_pw, inj_pw_ms)
FIELD_GETTER(g_inj_pw2, inj_pw2_ms)
FIELD_GETTER(g_inj_duty, inj_duty_pct)
FIELD_GETTER(g_inj_duty2, inj_duty2_pct)
FIELD_GETTER(g_inj_timing, inj_timing_deg)

static float g_tc_trim(const klm_ecu_state_t* s) { return (float)s->tc_trim; }

#define TEMP_GETTER(fn, idx) \
	static float fn(const klm_ecu_state_t* s) { return s->temp_c[idx]; }
TEMP_GETTER(g_t_clt, KLM_T_CLT)
TEMP_GETTER(g_t_iat, KLM_T_IAT)
TEMP_GETTER(g_t_oil, KLM_T_OIL)
TEMP_GETTER(g_t_fuel, KLM_T_FUEL)
TEMP_GETTER(g_t_amb, KLM_T_AMBIENT)
TEMP_GETTER(g_t_aux1, KLM_T_AUX1)
TEMP_GETTER(g_t_aux2, KLM_T_AUX2)
TEMP_GETTER(g_t_comp, KLM_T_COMPRESSOR)
TEMP_GETTER(g_t_trans, KLM_T_TRANS)
TEMP_GETTER(g_t_mcu, KLM_T_MCU)

#define EGT_GETTER(fn, idx) \
	static float fn(const klm_ecu_state_t* s) { return s->egt_c[idx]; }
EGT_GETTER(g_egt1, 0)
EGT_GETTER(g_egt2, 1)
EGT_GETTER(g_egt3, 2)
EGT_GETTER(g_egt4, 3)
EGT_GETTER(g_egt5, 4)
EGT_GETTER(g_egt6, 5)
EGT_GETTER(g_egt7, 6)
EGT_GETTER(g_egt8, 7)

static float g_egt_max(const klm_ecu_state_t* s) {
	float m = NAN;
	for (int i = 0; i < KLM_EGT_COUNT; i++) {
		if (!isnan(s->egt_c[i]) && (isnan(m) || s->egt_c[i] > m)) {
			m = s->egt_c[i];
		}
	}
	return m;
}

#define OFF NAN

/* name, unit, fmt, category, bar min, bar max, alarm lo, alarm hi, step, getter */
static float g_afr_trim(const klm_ecu_state_t* s) {
	return s->afr_trim;
}

static float g_etb_map(const klm_ecu_state_t* s) {
	return s->seen[KLM_BUTTON_BOX] ? (float)s->etb_map : NAN;
}

static const channel_t s_channels[CH_COUNT] = {
	[CH_RPM] = { "Regime", "tr/min", "%.0f", CAT_ENGINE, 0, 9000, OFF, OFF, 100, g_rpm },
	[CH_MAP] = { "MAP", "kPa", "%.0f", CAT_PRESSURE, 0, 300, OFF, OFF, 5, g_map },
	[CH_TPS] = { "Papillon", "%", "%.0f", CAT_ENGINE, 0, 100, OFF, OFF, 1, g_tps },
	[CH_PEDAL] = { "Pedale", "%", "%.0f", CAT_ENGINE, 0, 100, OFF, OFF, 1, g_pedal },
	[CH_LAMBDA1] = { "Lambda 1", "", "%.3f", CAT_MIXTURE, 0.6f, 1.4f, OFF, OFF, 0.01f, g_l1 },
	[CH_LAMBDA2] = { "Lambda 2", "", "%.3f", CAT_MIXTURE, 0.6f, 1.4f, OFF, OFF, 0.01f, g_l2 },
	[CH_LAMBDA_TARGET] = { "Lambda cible", "", "%.3f", CAT_MIXTURE, 0.6f, 1.4f, OFF, OFF, 0.01f, g_lt },
	[CH_TIMING] = { "Avance", "deg", "%.1f", CAT_ENGINE, -10, 50, OFF, OFF, 1, g_timing },
	[CH_OIL_PRESS] = { "Pression huile", "kPa", "%.0f", CAT_PRESSURE, 0, 800, 100, OFF, 10, g_oilp },
	[CH_FUEL_PRESS] = { "Pression essence", "kPa", "%.0f", CAT_PRESSURE, 0, 800, OFF, OFF, 10, g_fuelp },
	[CH_VBATT] = { "Batterie", "V", "%.1f", CAT_ELEC, 10, 16, 12, 15.5f, 0.1f, g_vbatt },
	[CH_BOOST_TARGET] = { "Consigne boost", "kPa", "%.0f", CAT_PRESSURE, 0, 300, OFF, OFF, 5, g_boost },
	[CH_SPEED] = { "Vitesse", "km/h", "%.0f", CAT_ENGINE, 0, 300, OFF, OFF, 5, g_speed },
	[CH_CRUISE_TARGET] = { "Consigne cruise", "km/h", "%.0f", CAT_ENGINE, 0, 300, OFF, OFF, 5, g_cruise },
	[CH_REV_LIMIT] = { "Limiteur", "tr/min", "%.0f", CAT_ENGINE, 0, 9000, OFF, OFF, 100, g_revlim },
	[CH_ETHANOL] = { "Ethanol", "%", "%.0f", CAT_FUEL, 0, 100, OFF, OFF, 1, g_eth },
	[CH_FUEL_LEVEL] = { "Niveau essence", "%", "%.0f", CAT_FUEL, 0, 100, 10, OFF, 1, g_fuellvl },
	[CH_ALS_TIME] = { "ALS restant", "s", "%.1f", CAT_ALS, 0, 30, OFF, OFF, 0.5f, g_als_time },
	[CH_ALS_CUT] = { "ALS coupure", "%", "%.0f", CAT_ALS, 0, 100, OFF, OFF, 1, g_als_cut },
	[CH_ALS_TIMING] = { "ALS avance", "deg", "%.1f", CAT_ALS, -40, 20, OFF, OFF, 1, g_als_timing },
	[CH_TC_TRIM] = { "Trim TC", "%", "%.0f", CAT_ENGINE, -50, 50, OFF, OFF, 1, g_tc_trim },
	[CH_T_CLT] = { "Eau", "C", "%.0f", CAT_TEMP, 40, 140, OFF, 105, 1, g_t_clt },
	[CH_T_IAT] = { "Air admission", "C", "%.0f", CAT_TEMP, -20, 80, OFF, 70, 1, g_t_iat },
	[CH_T_OIL] = { "Temp huile", "C", "%.0f", CAT_TEMP, 40, 160, OFF, 130, 1, g_t_oil },
	[CH_T_FUEL] = { "Temp essence", "C", "%.0f", CAT_TEMP, -20, 100, OFF, 60, 1, g_t_fuel },
	[CH_T_AMBIENT] = { "Ambiante", "C", "%.0f", CAT_TEMP, -20, 60, OFF, OFF, 1, g_t_amb },
	[CH_T_AUX1] = { "Aux 1", "C", "%.0f", CAT_TEMP, 0, 150, OFF, OFF, 1, g_t_aux1 },
	[CH_T_AUX2] = { "Aux 2", "C", "%.0f", CAT_TEMP, 0, 150, OFF, OFF, 1, g_t_aux2 },
	[CH_T_COMPRESSOR] = { "Sortie turbo", "C", "%.0f", CAT_TEMP, 0, 250, OFF, 180, 1, g_t_comp },
	[CH_T_TRANS] = { "Temp boite", "C", "%.0f", CAT_TEMP, 0, 150, OFF, 120, 1, g_t_trans },
	[CH_T_MCU] = { "Temp ECU", "C", "%.0f", CAT_TEMP, 0, 100, OFF, 85, 1, g_t_mcu },
	[CH_EGT1] = { "EGT 1", "C", "%.0f", CAT_TEMP, 0, 1100, OFF, 950, 10, g_egt1 },
	[CH_EGT2] = { "EGT 2", "C", "%.0f", CAT_TEMP, 0, 1100, OFF, 950, 10, g_egt2 },
	[CH_EGT3] = { "EGT 3", "C", "%.0f", CAT_TEMP, 0, 1100, OFF, 950, 10, g_egt3 },
	[CH_EGT4] = { "EGT 4", "C", "%.0f", CAT_TEMP, 0, 1100, OFF, 950, 10, g_egt4 },
	[CH_EGT5] = { "EGT 5", "C", "%.0f", CAT_TEMP, 0, 1100, OFF, 950, 10, g_egt5 },
	[CH_EGT6] = { "EGT 6", "C", "%.0f", CAT_TEMP, 0, 1100, OFF, 950, 10, g_egt6 },
	[CH_EGT7] = { "EGT 7", "C", "%.0f", CAT_TEMP, 0, 1100, OFF, 950, 10, g_egt7 },
	[CH_EGT8] = { "EGT 8", "C", "%.0f", CAT_TEMP, 0, 1100, OFF, 950, 10, g_egt8 },
	[CH_EGT_MAX] = { "EGT max", "C", "%.0f", CAT_TEMP, 0, 1100, OFF, 950, 10, g_egt_max },
	[CH_AFR_TRIM] = { "Trim lambda", "lambda", "%+.3f", CAT_MIXTURE, -0.2f, 0.2f, OFF, OFF, 0.01f, g_afr_trim },
	[CH_ETB_MAP] = { "Map ETB", "", "%.0f", CAT_ENGINE, 0, 4, OFF, OFF, 1, g_etb_map },
	/* v1.2, B+0x0E: duty alarm at 85 % by default (injectors near their limit), editable */
	[CH_INJ_PW] = { "Temps inj", "ms", "%.2f", CAT_FUEL, 0, 25, OFF, OFF, 0.5f, g_inj_pw },
	[CH_INJ_PW2] = { "Temps inj et.2", "ms", "%.2f", CAT_FUEL, 0, 25, OFF, OFF, 0.5f, g_inj_pw2 },
	[CH_INJ_DUTY] = { "Duty inj", "%", "%.0f", CAT_FUEL, 0, 100, OFF, 85, 1, g_inj_duty },
	[CH_INJ_DUTY2] = { "Duty inj et.2", "%", "%.0f", CAT_FUEL, 0, 100, OFF, 85, 1, g_inj_duty2 },
	[CH_INJ_TIMING] = { "Phase inj", "deg", "%.0f", CAT_FUEL, -360, 720, OFF, OFF, 10, g_inj_timing },
};

/* ------------------------------------------------------------------ display units */

static channel_t s_view[CH_COUNT];
static bool s_view_ready;
static uint8_t s_pressure = PRESSURE_KPA;
static uint8_t s_mixture = MIXTURE_LAMBDA;
static float s_stoich = 14.7f;

static bool is_pressure(uint8_t id) {
	return id == CH_MAP || id == CH_OIL_PRESS || id == CH_FUEL_PRESS || id == CH_BOOST_TARGET;
}

static bool is_lambda(uint8_t id) {
	return id == CH_LAMBDA1 || id == CH_LAMBDA2 || id == CH_LAMBDA_TARGET || id == CH_AFR_TRIM;
}

/* display = base * scale (no offsets: kPa/bar/psi and lambda/AFR are all proportional) */
static float scale_of(uint8_t id) {
	if (is_pressure(id)) {
		return s_pressure == PRESSURE_BAR ? 0.01f : (s_pressure == PRESSURE_PSI ? 0.145038f : 1.0f);
	}
	if (is_lambda(id) && s_mixture == MIXTURE_AFR) {
		return s_stoich;
	}
	return 1.0f;
}

static void rebuild_view(void) {
	for (uint8_t id = 0; id < CH_COUNT; id++) {
		channel_t* v = &s_view[id];
		*v = s_channels[id];
		const float k = scale_of(id);
		v->min *= k;
		v->max *= k;
		/* alarm_lo / alarm_hi stay in base units on purpose (see channels.h) */
		if (is_pressure(id) && s_pressure == PRESSURE_BAR) {
			v->unit = "bar";
			v->fmt = "%.2f";
			v->step = s_channels[id].step * 0.01f; /* 5 kPa -> 0.05 bar */
		} else if (is_pressure(id) && s_pressure == PRESSURE_PSI) {
			v->unit = "psi";
			v->fmt = "%.1f";
			v->step = 1.0f;
		} else if (is_lambda(id) && s_mixture == MIXTURE_AFR) {
			v->step = 0.1f;
			switch (id) {
			case CH_LAMBDA1: v->name = "AFR 1"; v->fmt = "%.1f"; break;
			case CH_LAMBDA2: v->name = "AFR 2"; v->fmt = "%.1f"; break;
			case CH_LAMBDA_TARGET: v->name = "AFR cible"; v->fmt = "%.1f"; break;
			default: v->name = "Trim AFR"; v->unit = "AFR"; v->fmt = "%+.2f"; break;
			}
		}
		v->name = T(v->name); /* screen language (lang.h) */
		v->unit = T(v->unit);
	}
	s_view_ready = true;
}

void channels_set_units(uint8_t pressure, uint8_t mixture, float stoich) {
	s_pressure = pressure < PRESSURE_UNIT_COUNT ? pressure : PRESSURE_KPA;
	s_mixture = mixture < MIXTURE_UNIT_COUNT ? mixture : MIXTURE_LAMBDA;
	s_stoich = (stoich >= 5.0f && stoich <= 20.0f) ? stoich : 14.7f;
	rebuild_view();
}

const char* channels_pressure_unit_name(uint8_t pressure) {
	static const char* names[PRESSURE_UNIT_COUNT] = { "kPa", "bar", "psi" };
	return pressure < PRESSURE_UNIT_COUNT ? names[pressure] : names[0];
}

const channel_t* channel_base(uint8_t id) {
	return id < CH_COUNT ? &s_channels[id] : &s_channels[CH_RPM];
}

const channel_t* channel_get(uint8_t id) {
	if (!s_view_ready) {
		rebuild_view();
	}
	return id < CH_COUNT ? &s_view[id] : &s_view[CH_RPM];
}

float channel_to_display(uint8_t id, float base) {
	return isnan(base) ? NAN : base * scale_of(id);
}

float channel_from_display(uint8_t id, float shown) {
	return isnan(shown) ? NAN : shown / scale_of(id);
}

float channel_value(uint8_t id, const klm_ecu_state_t* s) {
	return channel_to_display(id, channel_base(id)->get(s));
}

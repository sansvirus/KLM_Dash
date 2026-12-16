/*
 * Catalogue of every value a customisable tile can show. Channel ids are stored in flash
 * (settings.c): append new channels at the end, never reorder or remove.
 */

#pragma once

#include <stdint.h>

#include "klm_protocol.h"

typedef enum {
	CAT_ENGINE,   /* blue */
	CAT_MIXTURE,  /* purple */
	CAT_PRESSURE, /* teal */
	CAT_TEMP,     /* amber */
	CAT_ELEC,     /* gray */
	CAT_ALS,      /* coral */
	CAT_FUEL,     /* green */
	CAT_COUNT,
} channel_cat_t;

typedef struct {
	const char* name;   /* tile title, French, short */
	const char* unit;
	const char* fmt;    /* printf format for the value */
	channel_cat_t cat;
	float min, max;     /* range of the tile's level bar */
	float alarm_lo;     /* default thresholds, NAN = off */
	float alarm_hi;
	float step;         /* threshold edit step */
	float (*get)(const klm_ecu_state_t* s);
} channel_t;

enum {
	CH_RPM,
	CH_MAP,
	CH_TPS,
	CH_PEDAL,
	CH_LAMBDA1,
	CH_LAMBDA2,
	CH_LAMBDA_TARGET,
	CH_TIMING,
	CH_OIL_PRESS,
	CH_FUEL_PRESS,
	CH_VBATT,
	CH_BOOST_TARGET,
	CH_SPEED,
	CH_CRUISE_TARGET,
	CH_REV_LIMIT,
	CH_ETHANOL,
	CH_FUEL_LEVEL,
	CH_ALS_TIME,
	CH_ALS_CUT,
	CH_ALS_TIMING,
	CH_TC_TRIM,
	CH_T_CLT,
	CH_T_IAT,
	CH_T_OIL,
	CH_T_FUEL,
	CH_T_AMBIENT,
	CH_T_AUX1,
	CH_T_AUX2,
	CH_T_COMPRESSOR,
	CH_T_TRANS,
	CH_T_MCU,
	CH_EGT1,
	CH_EGT2,
	CH_EGT3,
	CH_EGT4,
	CH_EGT5,
	CH_EGT6,
	CH_EGT7,
	CH_EGT8,
	CH_EGT_MAX,
	CH_AFR_TRIM, /* v1.1 button-box state */
	CH_ETB_MAP,
	CH_INJ_PW, /* v1.2 injection frame B+0x0E */
	CH_INJ_PW2,
	CH_INJ_DUTY,
	CH_INJ_DUTY2,
	CH_INJ_TIMING,
	CH_COUNT,
};

/*
 * Display units (2026-12-04). channel_get() returns the channel as shown: name, unit, fmt, min,
 * max and step in the chosen units. Values, alarm thresholds and alarm defaults stay in BASE
 * units everywhere they are stored or compared (kPa, lambda); convert only for display.
 */
typedef enum { PRESSURE_KPA = 0, PRESSURE_BAR = 1, PRESSURE_PSI = 2, PRESSURE_UNIT_COUNT } pressure_unit_t;
typedef enum { MIXTURE_LAMBDA = 0, MIXTURE_AFR = 1, MIXTURE_UNIT_COUNT } mixture_unit_t;

void channels_set_units(uint8_t pressure, uint8_t mixture, float stoich);
const char* channels_pressure_unit_name(uint8_t pressure);

const channel_t* channel_get(uint8_t id);       /* display units */
const channel_t* channel_base(uint8_t id);      /* stored units (kPa, lambda) */
float channel_to_display(uint8_t id, float base);
float channel_from_display(uint8_t id, float shown);
/* Current value in display units, NAN if absent. */
float channel_value(uint8_t id, const klm_ecu_state_t* s);

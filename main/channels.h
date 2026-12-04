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
	CH_COUNT,
};

const channel_t* channel_get(uint8_t id);

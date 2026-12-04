/*
 * Speeduino "Haltech" CAN broadcast -> dash. The encoders below copy Speeduino's own formulas
 * (comms_CAN.cpp DashMessage(), commit b186186, 2026-12-04) for a known engine state, so the
 * decoder is checked against what a real Speeduino puts on the wire.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "speeduino_can.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, tol) (fabsf((float)(a) - (float)(b)) <= (tol))

/* Speeduino currentStatus / configPage fields used by DashMessage() */
typedef struct {
	uint16_t RPM;
	uint16_t MAP;          /* kPa */
	uint8_t TPS;           /* 0.5 % steps */
	uint16_t fuelPressure; /* psi */
	uint16_t oilPressure;  /* psi */
	int16_t advance;       /* deg */
	uint8_t O2, O2_2;      /* AFR x10 */
	uint8_t stoich;        /* AFR x10 */
	uint16_t vss;          /* km/h */
	uint8_t gear;
	uint8_t battery10;     /* V x10 */
	uint16_t boostTarget;  /* kPa */
	uint16_t baro;
	int16_t coolant, IAT, fuelTemp; /* degC */
} spd_status_t;

static void put16(uint8_t* b, uint16_t v) {
	b[0] = (uint8_t)(v >> 8); /* highByte */
	b[1] = (uint8_t)v;        /* lowByte */
}

static uint16_t div100(uint32_t v) { return (uint16_t)(v / 100); }

static void encode(const spd_status_t* st, uint32_t id, uint8_t b[8]) {
	memset(b, 0, 8);
	switch (id) {
	case SPD_DATA1:
		put16(b, st->RPM);
		put16(b + 2, (uint16_t)(st->MAP * 10U));
		put16(b + 4, (uint16_t)(st->TPS * 5U));
		break;
	case SPD_DATA2:
		put16(b, (uint16_t)(div100(st->fuelPressure * 6894UL) + 1013));
		put16(b + 2, (uint16_t)(div100(st->oilPressure * 6894UL) + 1013));
		break;
	case SPD_DATA3:
		put16(b + 4, (uint16_t)(st->advance * 10));
		break;
	case SPD_LAMBDA:
		put16(b, (uint16_t)((st->O2 * 1000U) / st->stoich));
		put16(b + 2, (uint16_t)((st->O2_2 * 1000U) / st->stoich));
		break;
	case SPD_VSS:
		put16(b, (uint16_t)(st->vss * 10U));
		b[3] = st->gear;
		break;
	case SPD_DATA4:
		b[1] = st->battery10;
		put16(b + 4, (uint16_t)(st->boostTarget * 10U));
		put16(b + 6, (uint16_t)(st->baro * 10U));
		break;
	case SPD_DATA5:
		put16(b, (uint16_t)((st->coolant + 273U) * 10U));
		put16(b + 2, (uint16_t)((st->IAT + 273U) * 10U));
		put16(b + 4, (uint16_t)((st->fuelTemp + 273U) * 10U));
		break;
	}
}

static const uint32_t IDS[] = { SPD_DATA1, SPD_DATA2, SPD_DATA3, SPD_LAMBDA, SPD_VSS, SPD_DATA4, SPD_DATA5 };

static void feed(klm_ecu_state_t* s, const spd_status_t* st, uint32_t now) {
	for (size_t i = 0; i < sizeof(IDS) / sizeof(IDS[0]); i++) {
		uint8_t b[8];
		encode(st, IDS[i], b);
		CHECK(spd_decode(s, IDS[i], b, 8, now));
	}
}

static void test_values(void) {
	const spd_status_t st = {
		.RPM = 6420, .MAP = 185, .TPS = 157 /* 78.5 % */, .fuelPressure = 43, .oilPressure = 65,
		.advance = -4, .O2 = 125, .O2_2 = 147, .stoich = 147, .vss = 187, .gear = 4,
		.battery10 = 138, .boostTarget = 200, .baro = 98, .coolant = 92, .IAT = 41, .fuelTemp = 35,
	};
	klm_ecu_state_t s;
	klm_state_init(&s);
	CHECK(!klm_ecu_link_ok(&s, 1000, 500));
	feed(&s, &st, 1000);

	CHECK(NEAR(s.rpm, 6420, 0.5f));
	CHECK(NEAR(s.map_kpa, 185, 0.05f));
	CHECK(NEAR(s.tps_pct, 78.5f, 0.05f));
	/* psi -> kPa, Speeduino's 6894/100 truncation: 43 psi = 296.4 kPa, 65 psi = 448.1 kPa */
	CHECK(NEAR(s.fuel_press_kpa, 296.4f, 0.2f));
	CHECK(NEAR(s.oil_press_kpa, 448.1f, 0.2f));
	CHECK(NEAR(s.ign_timing_deg, -4.0f, 0.05f)); /* signed */
	CHECK(NEAR(s.lambda1, 0.850f, 0.001f));
	CHECK(NEAR(s.lambda2, 1.000f, 0.001f));
	CHECK(NEAR(s.speed_kph, 187, 0.05f));
	CHECK(s.gear == 4);
	CHECK(NEAR(s.vbatt, 13.8f, 0.01f));
	CHECK(NEAR(s.boost_target_kpa, 200, 0.05f));
	CHECK(NEAR(s.temp_c[KLM_T_CLT], 92, 0.05f));
	CHECK(NEAR(s.temp_c[KLM_T_IAT], 41, 0.05f));
	CHECK(NEAR(s.temp_c[KLM_T_FUEL], 35, 0.05f));
	CHECK(isnan(s.temp_c[KLM_T_OIL])); /* Speeduino sends 0 there */
	/* not in the Speeduino broadcast: stay "--" */
	CHECK(isnan(s.egt_c[0]) && isnan(s.rev_limit_rpm) && isnan(s.lambda_target) && isnan(s.pedal_pct));

	/* link: alive on 0x360 within the timeout, lost after */
	CHECK(klm_ecu_link_ok(&s, 1400, 500));
	CHECK(!klm_ecu_link_ok(&s, 1600, 500));
	CHECK(!s.dash_link_ok); /* Speeduino never acknowledges dash commands */
}

static void test_no_sensor_and_noise(void) {
	spd_status_t st = { .RPM = 900, .MAP = 35, .stoich = 147, .battery10 = 140, .coolant = -10, .IAT = -20 };
	klm_ecu_state_t s;
	klm_state_init(&s);
	feed(&s, &st, 10);
	CHECK(isnan(s.lambda1) && isnan(s.lambda2)); /* O2 = 0: no sensor */
	CHECK(NEAR(s.oil_press_kpa, 0.0f, 0.05f));    /* 0 psi = 101.3 kPa absolute */
	CHECK(NEAR(s.temp_c[KLM_T_CLT], -10, 0.05f)); /* below zero */
	CHECK(NEAR(s.temp_c[KLM_T_IAT], -20, 0.05f));

	/* 0x369 carries the previous frame's bytes in Speeduino: must not change anything */
	uint8_t junk[8] = { 0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0 };
	klm_ecu_state_t before = s;
	CHECK(!spd_decode(&s, SPD_TRIGGER, junk, 8, 20));
	CHECK(!spd_decode(&s, SPD_PW, junk, 8, 20));
	CHECK(!spd_decode(&s, 0x316, junk, 8, 20));     /* other traffic, e.g. BMW cluster */
	CHECK(!spd_decode(&s, KLM_DEFAULT_BASE_ID, junk, 8, 20)); /* KLM frames ignored in this mode */
	CHECK(!spd_decode(&s, SPD_DATA1, junk, 4, 20)); /* short frame */
	CHECK(memcmp(&before, &s, sizeof(s)) == 0);
}

int main(void) {
	test_values();
	test_no_sensor_and_noise();
	printf("speeduino: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}

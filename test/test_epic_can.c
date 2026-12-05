/* EPIC CAN (epicEFI variable reads): hashes as the ECU computes them, frames, scheduling, decode. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "epic_can.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void be32(uint8_t* d, uint32_t v) {
	d[0] = (uint8_t)(v >> 24); d[1] = (uint8_t)(v >> 16); d[2] = (uint8_t)(v >> 8); d[3] = (uint8_t)v;
}

/* the ECU's answer to a request for name: hash echoed, value float32 big endian */
static void answer(uint8_t out[8], const char* name, float v) {
	uint32_t bits;
	memcpy(&bits, &v, 4);
	be32(out, (uint32_t)epic_hash(name));
	be32(out + 4, bits);
}

static int index_of(const char* name) {
	for (int i = 0; i < epic_var_count(); i++) {
		if (strcmp(epic_var_at(i)->name, name) == 0) return i;
	}
	return -1;
}

int main(void) {
	/* hashes hard-coded in epicEFI epic_can.cpp (djb2lowerCase), and a case-insensitive name */
	CHECK(epic_hash("MEGA_EPIC_1_OUT_SLOW") == 1430780106);
	CHECK(epic_hash("MEGA_EPIC_1_D22_D37") == 2138825443);
	CHECK(epic_hash("RPMValue") == epic_hash("rpmvalue"));
	CHECK(epic_hash("RPMValue") == 1699696209);

	/* every name unique */
	for (int i = 0; i < epic_var_count(); i++)
		for (int j = 0; j < i; j++) CHECK(epic_var_at(i)->hash != epic_var_at(j)->hash);

	epic_poll_t p;
	klm_ecu_state_t s;
	klm_state_init(&s);
	epic_poll_init(&p, 1);

	/* requests: 0x701, hash big endian, zero padding; never more than asked for */
	uint32_t ids[64];
	uint8_t data[64][8];
	int n = epic_poll(&p, 1000, ids, data, 4);
	CHECK(n == 4);
	for (int i = 0; i < n; i++) CHECK(ids[i] == 0x701 && data[i][4] == 0 && data[i][7] == 0);
	CHECK(((uint32_t)data[0][0] << 24 | (uint32_t)data[0][1] << 16 | (uint32_t)data[0][2] << 8 | data[0][3]) == (uint32_t)epic_hash("RPMValue"));

	/* rates over 2 s, every 5 ms with 4 per tick, and every variable answered at once */
	epic_poll_init(&p, 1);
	int asked[64] = { 0 };
	int total = 0;
	for (uint32_t t = 0; t < 2000; t += 5) {
		n = epic_poll(&p, 5000 + t, ids, data, 4);
		total += n;
		for (int i = 0; i < n; i++) {
			const int32_t h = (int32_t)((uint32_t)data[i][0] << 24 | (uint32_t)data[i][1] << 16 | (uint32_t)data[i][2] << 8 | data[i][3]);
			for (int k = 0; k < epic_var_count(); k++) {
				if (epic_var_at(k)->hash == h) {
					asked[k]++;
					uint8_t a[8];
					answer(a, epic_var_at(k)->name, 1.0f);
					CHECK(epic_decode(&p, &s, 0x721, a, 8, 5000 + t));
				}
			}
		}
	}
	const int rpm = index_of("RPMValue"), clt = index_of("coolant");
	printf("2 s: %d requests (%.0f/s), RPMValue %d, coolant %d\n", total, total / 2.0, asked[rpm], asked[clt]);
	CHECK(asked[rpm] >= 95 && asked[rpm] <= 101);   /* 50 Hz */
	CHECK(asked[clt] >= 4 && asked[clt] <= 5);      /* 2 Hz */
	CHECK(total < 2 * 400);                         /* under 400 requests a second */
	CHECK(epic_answered_count(&p) == epic_var_count());
	CHECK(epic_missing_name(&p, 0) == NULL);

	/* decode: values land in the dash's fields, the link counts as alive */
	klm_state_init(&s);
	epic_poll_init(&p, 1);
	uint8_t a[8];
	answer(a, "RPMValue", 6543.0f); CHECK(epic_decode(&p, &s, 0x721, a, 8, 100)); CHECK(s.rpm == 6543.0f);
	answer(a, "coolant", 91.5f); epic_decode(&p, &s, 0x721, a, 8, 100); CHECK(s.temp_c[KLM_T_CLT] == 91.5f);
	answer(a, "lambdaValue", 0.87f); epic_decode(&p, &s, 0x721, a, 8, 100); CHECK(fabsf(s.lambda1 - 0.87f) < 1e-6f);
	answer(a, "lambdaValue2", 0.0f); epic_decode(&p, &s, 0x721, a, 8, 100); CHECK(isnan(s.lambda2)); /* no sensor */
	answer(a, "detectedGear", 3.0f); epic_decode(&p, &s, 0x721, a, 8, 100); CHECK(s.gear == 3);
	answer(a, "egt6", 812.0f); epic_decode(&p, &s, 0x721, a, 8, 100); CHECK(s.egt_c[5] == 812.0f);
	answer(a, "rpmHardLimit", 7200.0f); epic_decode(&p, &s, 0x721, a, 8, 100); CHECK(s.rev_limit_rpm == 7200.0f);
	answer(a, "hasCriticalError", 1.0f); epic_decode(&p, &s, 0x721, a, 8, 100); CHECK(s.check_engine);
	CHECK(klm_ecu_link_ok(&s, 150, 500));

	/* not for us: another ECU id, a short frame, the MEGA_EPIC broadcast, an unknown hash, NaN */
	answer(a, "RPMValue", 1.0f);
	CHECK(!epic_decode(&p, &s, 0x722, a, 8, 200));
	CHECK(!epic_decode(&p, &s, 0x721, a, 7, 200));
	CHECK(s.rpm == 6543.0f);
	answer(a, "MEGA_EPIC_1_OUT_SLOW", 5.0f); CHECK(!epic_decode(&p, &s, 0x721, a, 8, 200));
	answer(a, "noSuchVariable", 5.0f); CHECK(!epic_decode(&p, &s, 0x721, a, 8, 200));
	answer(a, "RPMValue", NAN); CHECK(epic_decode(&p, &s, 0x721, a, 8, 200)); CHECK(s.rpm == 6543.0f);

	/* ECU id: requests and answers follow it (low 4 bits) */
	epic_poll_init(&p, 3);
	n = epic_poll(&p, 0, ids, data, 1);
	CHECK(n == 1 && ids[0] == 0x703);
	answer(a, "RPMValue", 900.0f);
	CHECK(!epic_decode(&p, &s, 0x721, a, 8, 10) && epic_decode(&p, &s, 0x723, a, 8, 10) && s.rpm == 900.0f);

	/* a variable this ECU never answers: asked EPIC_MISS_LIMIT times, then every 2 s, and listed */
	epic_poll_init(&p, 1);
	const int egt8 = index_of("egt8");
	int egt8_asked = 0;
	for (uint32_t t = 0; t < 10000; t += 5) {
		n = epic_poll(&p, t, ids, data, 4);
		for (int i = 0; i < n; i++) {
			const int32_t h = (int32_t)((uint32_t)data[i][0] << 24 | (uint32_t)data[i][1] << 16 | (uint32_t)data[i][2] << 8 | data[i][3]);
			if (h == epic_var_at(egt8)->hash) { egt8_asked++; continue; } /* silence */
			for (int k = 0; k < epic_var_count(); k++) {
				if (epic_var_at(k)->hash == h) { answer(a, epic_var_at(k)->name, 1.0f); epic_decode(&p, &s, 0x721, a, 8, t); }
			}
		}
	}
	printf("egt8 never answered: asked %d times in 10 s (50 at full rate)\n", egt8_asked);
	CHECK(egt8_asked >= EPIC_MISS_LIMIT && egt8_asked <= EPIC_MISS_LIMIT + 5);
	CHECK(epic_answered_count(&p) == epic_var_count() - 1);
	CHECK(epic_missing_name(&p, 0) && strcmp(epic_missing_name(&p, 0), "egt8") == 0 && epic_missing_name(&p, 1) == NULL);

	printf("epic_can: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}

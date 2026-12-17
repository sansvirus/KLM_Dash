/*
 * Host tests for components/klm_protocol. Build and run:
 *   make -C test
 * Byte vectors are written by hand from klm_can_prot.md, independently of the decoder.
 */

#include "klm_protocol.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;
static int checks = 0;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(fabsf((float)(a) - (float)(b)) <= (eps))

static const uint32_t B = KLM_DEFAULT_BASE_ID;

static void with_crc(uint32_t id, uint8_t d[8]) {
	d[7] = klm_crc8(id, d);
}

static void test_crc_check_value(void) {
	/* SAE J1850 check value: CRC8("123456789") = 0x4B. Id supplies '1' (lo) and '2' (hi). */
	const uint8_t payload[7] = { '3', '4', '5', '6', '7', '8', '9' };
	CHECK(klm_crc8(0x3231, payload) == 0x4B);
}

static void test_fast_frame(void) {
	klm_ecu_state_t s;
	klm_state_init(&s);

	/* RPM 3000 (0x0BB8), MAP 101.3 kPa (1013 = 0x03F5), TPS 50 % (100), pedal 25.5 % (51),
	   counter 0, cut + shift light flags (bits 4 and 7). */
	uint8_t d[8] = { 0xB8, 0x0B, 0xF5, 0x03, 100, 51, 0x90, 0 };
	with_crc(B + KLM_FAST, d);

	CHECK(klm_decode(&s, B, B + KLM_FAST, d, 8, 1000));
	CHECK_NEAR(s.rpm, 3000, 0.01f);
	CHECK_NEAR(s.map_kpa, 101.3f, 0.01f);
	CHECK_NEAR(s.tps_pct, 50, 0.01f);
	CHECK_NEAR(s.pedal_pct, 25.5f, 0.01f);
	CHECK(s.cut_active);
	CHECK(!s.launch_active);
	CHECK(!s.als_active);
	CHECK(s.shift_light);
	CHECK(klm_ecu_link_ok(&s, 1100, 300));
	CHECK(!klm_ecu_link_ok(&s, 1400, 300));

	/* Same counter again: frozen sender, rejected. */
	CHECK(!klm_decode(&s, B, B + KLM_FAST, d, 8, 1010));
	CHECK(s.rx_counter_errors == 1);

	/* Bad CRC: rejected. */
	d[6] = 0x01;
	d[7] ^= 0x55;
	CHECK(!klm_decode(&s, B, B + KLM_FAST, d, 8, 1020));
	CHECK(s.rx_crc_errors == 1);

	/* Next counter with good CRC: accepted. */
	with_crc(B + KLM_FAST, d);
	CHECK(klm_decode(&s, B, B + KLM_FAST, d, 8, 1030));

	/* Reserved counter 15. */
	d[6] = 0x0F;
	with_crc(B + KLM_FAST, d);
	CHECK(!klm_decode(&s, B, B + KLM_FAST, d, 8, 1040));
}

static void test_mixture_and_sentinels(void) {
	klm_ecu_state_t s;
	klm_state_init(&s);

	/* lambda1 0.85 (8500 = 0x2134), lambda2 absent (0xFFFF), target 1.0 (10000 = 0x2710),
	   timing -5.0 deg (-250 = 0xFF06). */
	uint8_t d[8] = { 0x34, 0x21, 0xFF, 0xFF, 0x10, 0x27, 0x06, 0xFF };
	CHECK(klm_decode(&s, B, B + KLM_MIXTURE, d, 8, 0));
	CHECK_NEAR(s.lambda1, 0.85f, 0.0001f);
	CHECK(isnan(s.lambda2));
	CHECK_NEAR(s.lambda_target, 1.0f, 0.0001f);
	CHECK_NEAR(s.ign_timing_deg, -5.0f, 0.001f);
}

static void test_temps_and_egt(void) {
	klm_ecu_state_t s;
	klm_state_init(&s);

	/* CLT 90.4 (904 = 0x0388), IAT -12.5 (-125 = 0xFF83), oil absent, fuel 30.0 (300). */
	uint8_t a[8] = { 0x88, 0x03, 0x83, 0xFF, 0x00, 0x80, 0x2C, 0x01 };
	CHECK(klm_decode(&s, B, B + KLM_TEMP_A, a, 8, 0));
	CHECK_NEAR(s.temp_c[KLM_T_CLT], 90.4f, 0.01f);
	CHECK_NEAR(s.temp_c[KLM_T_IAT], -12.5f, 0.01f);
	CHECK(isnan(s.temp_c[KLM_T_OIL]));
	CHECK_NEAR(s.temp_c[KLM_T_FUEL], 30.0f, 0.01f);

	/* EGT5 1050.0 (10500 = 0x2904), EGT8 absent. */
	uint8_t e[8] = { 0x04, 0x29, 0x00, 0x80, 0x00, 0x80, 0x00, 0x80 };
	CHECK(klm_decode(&s, B, B + KLM_EGT_5_8, e, 8, 0));
	CHECK_NEAR(s.egt_c[4], 1050.0f, 0.01f);
	CHECK(isnan(s.egt_c[7]));
	CHECK(isnan(s.egt_c[0])); /* EGT 1-4 not received yet */
}

static void test_status(void) {
	klm_ecu_state_t s;
	klm_state_init(&s);

	/* b0: launch armed + TC enabled + CEL = 0x15; b1: pit + dash link = 0x09;
	   b2: pit level 2, cruise engaged (2) = 0x22; trim -10; fuel cut 7; spark cut 0; gear 3. */
	uint8_t d[8] = { 0x15, 0x09, 0x22, (uint8_t)-10, 7, 0, 3, 0 };
	CHECK(klm_decode(&s, B, B + KLM_STATUS, d, 8, 0));
	CHECK(s.launch_armed && s.tc_enabled && s.check_engine);
	CHECK(!s.flat_shift && !s.tc_active);
	CHECK(s.pit_limiter && s.dash_link_ok && !s.table_switch);
	CHECK(s.pit_level == 2);
	CHECK(s.cruise_state == 2);
	CHECK(s.tc_trim == -10);
	CHECK(s.fuel_cut_code == 7);
	CHECK(s.gear == 3);

	d[6] = (uint8_t)-1;
	CHECK(klm_decode(&s, B, B + KLM_STATUS, d, 8, 0));
	CHECK(s.gear == -1);
}

static void test_als(void) {
	klm_ecu_state_t s;
	klm_state_init(&s);

	/* enabled + switch + armed idle = 0x0B; 2.50 s (250); cut 35.00 % (3500 = 0x0DAC);
	   timing -20.00 deg (-2000 = 0xF830). Note the odd offsets 1, 3, 5. */
	uint8_t d[8] = { 0x0B, 0xFA, 0x00, 0xAC, 0x0D, 0x30, 0xF8, 0 };
	CHECK(klm_decode(&s, B, B + KLM_ALS, d, 8, 0));
	CHECK(s.als_enabled && s.als_switch && s.als_armed_idle && !s.als_timed_out);
	CHECK_NEAR(s.als_time_left_s, 2.5f, 0.001f);
	CHECK_NEAR(s.als_cut_pct, 35.0f, 0.001f);
	CHECK_NEAR(s.als_timing_deg, -20.0f, 0.001f);
}

/* v1.2 B+0x0E, bytes as the ECU's sendInjection() packs them (can_klm_prot.cpp, test InjectionFrame) */
static void test_injection(void) {
	klm_ecu_state_t s;
	klm_state_init(&s);
	CHECK(isnan(s.inj_pw_ms) && isnan(s.inj_duty_pct) && isnan(s.inj_timing_deg)); /* "--" until seen */

	/* 4.256 ms (4256 = 0x10A0), 1.5 ms (1500 = 0x05DC), duty 42.5 % (85), 7 % (14), -36.0 deg (-360 = 0xFE98) */
	uint8_t d[8] = { 0xA0, 0x10, 0xDC, 0x05, 85, 14, 0x98, 0xFE };
	CHECK(klm_decode(&s, B, B + KLM_INJECTION, d, 8, 0));
	CHECK_NEAR(s.inj_pw_ms, 4.256f, 0.0005f);
	CHECK_NEAR(s.inj_pw2_ms, 1.5f, 0.0005f);
	CHECK_NEAR(s.inj_duty_pct, 42.5f, 0.001f);
	CHECK_NEAR(s.inj_duty2_pct, 7.0f, 0.001f);
	CHECK_NEAR(s.inj_timing_deg, -36.0f, 0.001f);

	/* engine stopped: 0 ms / 0 % are values, not "absent" */
	uint8_t z[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
	CHECK(klm_decode(&s, B, B + KLM_INJECTION, z, 8, 0));
	CHECK(s.inj_pw_ms == 0.0f && s.inj_duty_pct == 0.0f && !isnan(s.inj_pw_ms));

	/* B+0x10 (our own command) and B+0x11 (the button box) are not ECU frames */
	CHECK(!klm_decode(&s, B, B + KLM_COMMAND, d, 8, 0));
	CHECK(!klm_decode(&s, B, B + KLM_BOX_COMMAND, d, 8, 0));
}

/* v1.3 B+0x0F, written from klm_can_prot.md: 2 bits per input, then links, then the box echo */
static void test_functions(void) {
	klm_ecu_state_t s;
	klm_state_init(&s);
	CHECK(!s.seen[KLM_FUNCTIONS]);
	/* in0 engaged (3), in1 off (1), in2 unused (0), in3 on (2): 0b10'00'01'11 = 0x87;
	   in4..7 off (0x55), in8..11 unused, in12 off, in13..15 unused;
	   byte 4: dash link, box link, shift light (0x07); byte 5: box echo counter 9, refused (0x19) */
	uint8_t d[8] = { 0x87, 0x55, 0x00, 0x01, 0x07, 0x19, 0, 0 };
	CHECK(klm_decode(&s, B, B + KLM_FUNCTIONS, d, 8, 0));
	CHECK(s.seen[KLM_FUNCTIONS]);
	CHECK(s.fn_state[0] == KLM_FN_ENGAGED);
	CHECK(s.fn_state[1] == KLM_FN_OFF);
	CHECK(s.fn_state[2] == KLM_FN_UNUSED);
	CHECK(s.fn_state[3] == KLM_FN_ON);
	for (int n = 4; n < 8; n++) CHECK(s.fn_state[n] == KLM_FN_OFF);
	for (int n = 8; n < 12; n++) CHECK(s.fn_state[n] == KLM_FN_UNUSED);
	CHECK(s.fn_state[12] == KLM_FN_OFF);
	for (int n = 13; n < 16; n++) CHECK(s.fn_state[n] == KLM_FN_UNUSED);
	CHECK(s.box_link_ok && s.fn_shift_light && !s.fn_cut_active);
	CHECK(s.box_bbox_echo == 0x19);
	CHECK(!klm_decode(&s, B, B + KLM_FUNCTIONS, d, 7, 0)); /* DLC 8 only */
}

static void test_dtc_pages(void) {
	klm_ecu_state_t s;
	klm_state_init(&s);

	uint8_t p0[8] = { 0, 4, 0x01, 0x01, 0x02, 0x02, 0x03, 0x03 };
	uint8_t p1[8] = { 1, 4, 0x04, 0x04, 0, 0, 0, 0 };
	uint8_t bad[8] = { 3, 4, 0, 0, 0, 0, 0, 0 };
	CHECK(klm_decode(&s, B, B + KLM_DTC, p0, 8, 0));
	CHECK(klm_decode(&s, B, B + KLM_DTC, p1, 8, 0));
	CHECK(!klm_decode(&s, B, B + KLM_DTC, bad, 8, 0));
	CHECK(s.dtc_count == 4);
	CHECK(s.dtc[0] == 0x0101 && s.dtc[2] == 0x0303 && s.dtc[3] == 0x0404 && s.dtc[4] == 0);
}

static void test_foreign_frames_ignored(void) {
	klm_ecu_state_t s;
	klm_state_init(&s);
	uint8_t d[8] = { 0 };

	CHECK(!klm_decode(&s, B, 0x360, d, 8, 0));
	CHECK(!klm_decode(&s, B, B + KLM_COMMAND, d, 8, 0)); /* our own command frame */
	CHECK(!klm_decode(&s, B, B + KLM_MIXTURE, d, 6, 0)); /* short */
	CHECK(s.rx_good == 0);

	/* Moved base ID. */
	CHECK(klm_decode(&s, 0x680, 0x680 + KLM_MIXTURE, d, 8, 0));
}

/* Independent re-implementation of the ECU acceptance rules
   (processKlmCanCommand in can_klm_prot.cpp). */
static bool ecu_accepts(uint32_t base, uint32_t id, const uint8_t d[8], uint8_t* last_counter, uint16_t* buttons) {
	if (id != base + 0x10) return false;
	if (klm_crc8(id, d) != d[7]) return false;
	uint8_t c = d[6] & 0x0F;
	if (c == 0x0F || c == *last_counter) return false;
	*last_counter = c;
	*buttons = (uint16_t)(d[0] | (d[1] << 8));
	return true;
}

static void test_command_frame(void) {
	klm_command_t cmd = { .buttons = (1u << KLM_BTN_LAUNCH) | (1u << KLM_BTN_CRUISE_OFF), .tc_preset = 3 };
	uint8_t last = 0xFF;
	uint16_t buttons = 0;

	for (int i = 0; i < 40; i++) {
		uint8_t out[8];
		uint32_t id = klm_encode_command(&cmd, B, out);
		CHECK(id == B + KLM_COMMAND);
		CHECK((out[6] & 0x0F) == i % 15);
		CHECK(out[2] == 3);
		CHECK(out[3] == KLM_PROTOCOL_MAJOR);
		CHECK(ecu_accepts(B, id, out, &last, &buttons));
		CHECK(buttons == 0x1001);
	}

	cmd.tc_preset = 9; /* out of range becomes "no request" */
	uint8_t out[8];
	klm_encode_command(&cmd, B, out);
	CHECK(out[2] == 0);
}

static void test_button_box_v12(void) {
	/* command: AFR_TRIM_UP (7) sent as 8, counter 5 in byte 2 high nibble, TC preset kept low */
	klm_command_t cmd = { .buttons = 0, .tc_preset = 2, .counter = 0, .bbox_cmd = 7, .bbox_valid = true, .bbox_counter = 5 };
	uint8_t out[8];
	const uint32_t id = klm_encode_command(&cmd, B, out);
	CHECK(out[2] == 0x52);
	CHECK(out[4] == 8 && out[5] == 0);
	CHECK(out[7] == klm_crc8(id, out));
	cmd.bbox_valid = false;
	klm_encode_command(&cmd, B, out);
	CHECK(out[4] == 0 && out[5] == 0);

	/* B+0x03 byte 7 echo */
	klm_ecu_state_t s;
	klm_state_init(&s);
	CHECK(isnan(s.afr_trim));
	uint8_t st[8] = { 0, 0, 0, 0, 0, 0, 2, 0x15 };
	CHECK(klm_decode(&s, B, B + KLM_STATUS, st, 8, 1));
	CHECK(s.bbox_echo == 5 && s.bbox_refused);

	/* B+0x0F: trim -0.025 lambda (-25 = 0xFFE7), map 3, IGN1 blend, toggles 1+16, keyboard bit 2 */
	uint8_t bb[8] = { 0xE7, 0xFF, 3, 0x04, 0x01, 0x80, 0x04, 0x00 };
	CHECK(klm_decode(&s, B, B + KLM_BUTTON_BOX, bb, 8, 2));
	CHECK_NEAR(s.afr_trim, -0.025f, 1e-6f);
	CHECK(s.etb_map == 3 && s.blend_bits == 0x04);
	CHECK(s.can_toggles == 0x8001 && s.can_keyboard == 0x0004);
}

int main(void) {
	test_injection();
	test_crc_check_value();
	test_fast_frame();
	test_mixture_and_sentinels();
	test_temps_and_egt();
	test_status();
	test_als();
	test_dtc_pages();
	test_foreign_frames_ignored();
	test_command_frame();
	test_button_box_v12();
	test_functions();

	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

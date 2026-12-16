/* Host tests for the KLM gateway radio format (components/klm_protocol/radio_format.c). */
#include <stdio.h>
#include <string.h>

#include "radio_format.h"

static int fails, checks;
#define CHECK(c)                                                            \
	do {                                                                    \
		checks++;                                                           \
		if (!(c)) {                                                         \
			fails++;                                                        \
			printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);              \
		}                                                                   \
	} while (0)

static size_t ecu_packet(uint8_t* out, uint16_t seq, const radio_frame_t* f, int n) {
	return radio_build(out, RADIO_MAX_LEN, RADIO_ROLE_ECU, 0x12, seq, f, n);
}

static void test_build_layout(void) {
	radio_frame_t f = {.id = 0x640, .dlc = 3, .data = {0xAA, 0xBB, 0xCC}};
	uint8_t p[RADIO_MAX_LEN];
	const size_t n = radio_build(p, sizeof(p), RADIO_ROLE_DASH, 0x05, 0x1234, &f, 1);
	CHECK(n == 6 + 2 + 3);
	CHECK(p[0] == 0x4B && p[1] == 2);
	CHECK(p[2] == (1 | (0x05 << 1)));
	CHECK(p[3] == 1);
	CHECK(p[4] == 0x34 && p[5] == 0x12); /* sequence, little endian assumed */
	const uint16_t w = (uint16_t)(p[6] | (p[7] << 8));
	CHECK((w & 0x7FF) == 0x640 && ((w >> 11) & 0xF) == 3 && !(w & 0x8000));
	CHECK(p[8] == 0xAA && p[10] == 0xCC);
}

static void test_roundtrip_and_limits(void) {
	radio_frame_t f[RADIO_MAX_FRAMES], g[RADIO_MAX_FRAMES];
	for (int i = 0; i < RADIO_MAX_FRAMES; i++) {
		f[i].id = (uint16_t)(0x700 + i);
		f[i].dlc = 8;
		for (int b = 0; b < 8; b++) {
			f[i].data[b] = (uint8_t)(i * 8 + b);
		}
	}
	uint8_t p[RADIO_MAX_LEN];
	const size_t n = ecu_packet(p, 7, f, RADIO_MAX_FRAMES);
	CHECK(n == 6 + 24 * 10); /* 246, under the 250 limit */
	radio_hdr_t h;
	CHECK(radio_parse(p, n, &h, g, RADIO_MAX_FRAMES) == 24);
	CHECK(h.role == RADIO_ROLE_ECU && h.fingerprint == 0x12 && h.seq == 7);
	CHECK(memcmp(&g[23].data, &f[23].data, 8) == 0 && g[23].id == 0x717);
	/* 25 frames: refused */
	radio_frame_t many[25] = {{0}};
	CHECK(radio_build(p, sizeof(p), 0, 0, 0, many, 25) == 0);
	/* 29-bit ID: refused */
	radio_frame_t ext = {.id = 0x800, .dlc = 0};
	CHECK(radio_build(p, sizeof(p), 0, 0, 0, &ext, 1) == 0);
	/* keepalive */
	CHECK(ecu_packet(p, 1, NULL, 0) == 6);
	CHECK(radio_parse(p, 6, &h, g, 24) == 0);
}

static void test_parse_rejects(void) {
	radio_frame_t f = {.id = 0x123, .dlc = 2, .data = {1, 2}}, g[4];
	uint8_t p[RADIO_MAX_LEN];
	radio_hdr_t h;
	size_t n = ecu_packet(p, 1, &f, 1);
	CHECK(radio_parse(p, n - 1, &h, g, 4) == -1); /* truncated */
	CHECK(radio_parse(p, 5, &h, g, 4) == -1);     /* header too short */
	p[n] = 0;
	CHECK(radio_parse(p, n + 1, &h, g, 4) == -1); /* trailing byte */
	p[0] = 0x4C;
	CHECK(radio_parse(p, n, &h, g, 4) == -1); /* magic */
	n = ecu_packet(p, 1, &f, 1);
	p[1] = 1;
	CHECK(radio_parse(p, n, &h, g, 4) == -1); /* version */
	n = ecu_packet(p, 1, &f, 1);
	p[7] |= 0x80;
	CHECK(radio_parse(p, n, &h, g, 4) == -1); /* bit 15 set */
	n = ecu_packet(p, 1, &f, 1);
	p[7] = (uint8_t)((p[7] & 0x87) | (9 << 3));
	CHECK(radio_parse(p, n, &h, g, 4) == -1); /* DLC 9 */
	n = ecu_packet(p, 1, &f, 1);
	p[3] = 25;
	CHECK(radio_parse(p, n, &h, g, 24) == -1); /* count over 24 */
}

static void test_rx_sequence(void) {
	radio_rx_t r;
	radio_rx_init(&r);
	radio_frame_t f = {.id = 0x640, .dlc = 8}, g[24];
	uint8_t p[RADIO_MAX_LEN];
	size_t n = ecu_packet(p, 100, &f, 1);
	CHECK(radio_rx_packet(&r, p, n, -50, 1000, g, 24) == 1);
	CHECK(r.link && r.rssi == -50 && r.peer_fingerprint == 0x12);
	CHECK(radio_rx_packet(&r, p, n, -50, 1005, g, 24) == 0); /* repeated */
	n = ecu_packet(p, 99, &f, 1);
	CHECK(radio_rx_packet(&r, p, n, -50, 1006, g, 24) == 0); /* old */
	n = ecu_packet(p, 104, &f, 1);
	CHECK(radio_rx_packet(&r, p, n, -50, 1010, g, 24) == 1);
	CHECK(r.lost == 3);
	/* wrap 0xFFFF -> 0 is a step forward */
	radio_rx_init(&r);
	n = ecu_packet(p, 0xFFFF, &f, 1);
	CHECK(radio_rx_packet(&r, p, n, 0, 10, g, 24) == 1);
	n = ecu_packet(p, 0, &f, 1);
	CHECK(radio_rx_packet(&r, p, n, 0, 20, g, 24) == 1 && r.lost == 0);
	/* the dash's own role: rejected */
	n = radio_build(p, sizeof(p), RADIO_ROLE_DASH, 0, 1, &f, 1);
	CHECK(radio_rx_packet(&r, p, n, 0, 30, g, 24) == 0);
}

static void test_rx_resync(void) {
	radio_rx_t r;
	radio_rx_init(&r);
	radio_frame_t f = {.id = 0x640, .dlc = 1}, g[24];
	uint8_t p[RADIO_MAX_LEN];
	size_t n = ecu_packet(p, 5000, &f, 1);
	CHECK(radio_rx_packet(&r, p, n, 0, 100, g, 24) == 1);
	/* the ECU gateway restarted and numbers from 0: 7 rejects, the 8th is taken */
	int taken = 0;
	for (uint16_t s = 0; s < 8; s++) {
		n = ecu_packet(p, s, &f, 1);
		taken += radio_rx_packet(&r, p, n, 0, (uint32_t)(110 + s), g, 24);
	}
	CHECK(taken == 1 && r.last_seq == 7);
	n = ecu_packet(p, 8, &f, 1);
	CHECK(radio_rx_packet(&r, p, n, 0, 120, g, 24) == 1);
}

static void test_rx_link_and_quality(void) {
	radio_rx_t r;
	radio_rx_init(&r);
	radio_frame_t g[24];
	uint8_t p[RADIO_MAX_LEN];
	CHECK(!radio_rx_link_ok(&r, 0));
	CHECK(r.quality_pct == 0xFF);
	/* 1 s at 100 packets/s with every other one lost: 50 % */
	uint32_t t = 1000;
	for (uint16_t s = 0; s < 200; s += 2) {
		size_t n = ecu_packet(p, s, NULL, 0);
		radio_rx_packet(&r, p, n, -60, t, g, 24);
		t += 10;
	}
	size_t n = ecu_packet(p, 200, NULL, 0);
	radio_rx_packet(&r, p, n, -60, t, g, 24);
	CHECK(r.quality_pct == 50);
	CHECK(radio_rx_link_ok(&r, t + 300));
	CHECK(!radio_rx_link_ok(&r, t + 301));
	CHECK(r.quality_pct == 0xFF && !r.have_seq);
	/* after a loss any sequence is taken again */
	n = ecu_packet(p, 3, NULL, 0);
	radio_rx_packet(&r, p, n, -60, t + 400, g, 24);
	CHECK(r.link && r.last_seq == 3);
}

static void test_tx(void) {
	radio_tx_t t;
	radio_tx_init(&t);
	uint8_t p[RADIO_MAX_LEN];
	radio_hdr_t h;
	radio_frame_t g[24];
	const uint8_t d[8] = {1, 2, 3, 4, 5, 6, 7, 8};
	/* first poll: a keepalive so the ECU side sees the link */
	size_t n = radio_tx_poll(&t, 0, p, sizeof(p));
	CHECK(n == 6 && radio_parse(p, n, &h, g, 24) == 0 && h.role == RADIO_ROLE_DASH && h.seq == 0);
	CHECK(radio_tx_poll(&t, 50, p, sizeof(p)) == 0);
	/* normal frame waits for the 10 ms window */
	radio_tx_push(&t, 0x651, d, 8, false, 60);
	CHECK(radio_tx_poll(&t, 65, p, sizeof(p)) == 0);
	n = radio_tx_poll(&t, 70, p, sizeof(p));
	CHECK(radio_parse(p, n, &h, g, 24) == 1 && g[0].id == 0x651 && h.seq == 1);
	/* urgent frame goes at once */
	radio_tx_push(&t, 0x650, d, 8, true, 80);
	n = radio_tx_poll(&t, 80, p, sizeof(p));
	CHECK(radio_parse(p, n, &h, g, 24) == 1 && g[0].id == 0x650 && h.seq == 2);
	/* keepalive 100 ms after the last packet */
	CHECK(radio_tx_poll(&t, 179, p, sizeof(p)) == 0);
	CHECK(radio_tx_poll(&t, 180, p, sizeof(p)) == 6);
	/* 30 frames: 24 then 6 */
	for (int i = 0; i < 30; i++) {
		radio_tx_push(&t, (uint16_t)(0x700 + i), d, 8, false, 200);
	}
	n = radio_tx_poll(&t, 210, p, sizeof(p));
	CHECK(radio_parse(p, n, &h, g, 24) == 24 && n <= RADIO_MAX_LEN);
	CHECK(radio_tx_poll(&t, 215, p, sizeof(p)) == 0);
	n = radio_tx_poll(&t, 220, p, sizeof(p));
	CHECK(radio_parse(p, n, &h, g, 24) == 6 && g[5].id == 0x71D);
	/* queue of 64: the oldest is thrown away */
	for (int i = 0; i < 70; i++) {
		radio_tx_push(&t, (uint16_t)i, d, 1, false, 300);
	}
	CHECK(t.dropped == 6 && t.count == 64);
	n = radio_tx_poll(&t, 310, p, sizeof(p));
	CHECK(radio_parse(p, n, &h, g, 24) == 24 && g[0].id == 6);
}

static void test_cfg(void) {
	radio_cfg_t c;
	char err[64];
	radio_cfg_default(&c);
	CHECK(!radio_cfg_complete(&c));
	CHECK(radio_cfg_set(&c, "source=radio channel=6 peer=aa:BB:cc:00:11:22", err, sizeof(err)));
	CHECK(c.source == 1 && c.channel == 6 && c.peer[0] == 0xAA && c.peer[5] == 0x22);
	CHECK(!radio_cfg_complete(&c)); /* no keys yet */
	CHECK(radio_cfg_set(&c, "pmk=00112233445566778899aabbccddeeff lmk=ffeeddccbbaa99887766554433221100", err, sizeof(err)));
	CHECK(c.have_keys && c.pmk[15] == 0xFF && c.lmk[0] == 0xFF);
	CHECK(radio_cfg_complete(&c));
	/* all or nothing */
	radio_cfg_t before = c;
	CHECK(!radio_cfg_set(&c, "channel=3 source=wifi", err, sizeof(err)));
	CHECK(memcmp(&before, &c, sizeof(c)) == 0 && strcmp(err, "invalid value for source") == 0);
	CHECK(!radio_cfg_set(&c, "channel=14", err, sizeof(err)));
	CHECK(!radio_cfg_set(&c, "channel=0", err, sizeof(err)));
	CHECK(!radio_cfg_set(&c, "channel=", err, sizeof(err)));
	CHECK(!radio_cfg_set(&c, "channel=123", err, sizeof(err)));
	CHECK(!radio_cfg_set(&c, "peer=AA:BB:CC:DD:EE", err, sizeof(err)));
	CHECK(!radio_cfg_set(&c, "peer=AA:BB:CC:DD:EE:FG", err, sizeof(err)));
	CHECK(!radio_cfg_set(&c, "pmk=00112233445566778899aabbccddeeff", err, sizeof(err)));
	CHECK(strcmp(err, "pmk and lmk go together") == 0);
	CHECK(!radio_cfg_set(&c, "pmk=0011 lmk=0011", err, sizeof(err)));
	CHECK(!radio_cfg_set(&c, "bogus=1", err, sizeof(err)));
	CHECK(!radio_cfg_set(&c, "source", err, sizeof(err)));
	CHECK(memcmp(&before, &c, sizeof(c)) == 0);
	CHECK(radio_cfg_set(&c, "peer=AABBCCDDEEFF source=can", err, sizeof(err)));
	CHECK(c.peer[1] == 0xBB && c.source == 0 && !radio_cfg_complete(&c));
	CHECK(radio_cfg_set(&c, "", err, sizeof(err)));
}

int main(void) {
	test_cfg();
	test_build_layout();
	test_roundtrip_and_limits();
	test_parse_rejects();
	test_rx_sequence();
	test_rx_resync();
	test_rx_link_and_quality();
	test_tx();
	printf("radio: %d checks, %d failures\n", checks, fails);
	return fails != 0;
}

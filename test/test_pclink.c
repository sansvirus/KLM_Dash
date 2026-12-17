/* Host tests of the KLM PC link: framing, settings codec, and the dash-side server. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "actions.h"
#include "channels.h"
#include "klm_pclink.h"
#include "pc_link_server.h"
#include "settings.h"

unsigned char g_nvs_blob[65536]; /* NVS stub storage (stubs/nvs.h) */
size_t g_nvs_len;

static int s_fail;
#define CHECK(c)                                                       \
	do {                                                               \
		if (!(c)) {                                                    \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);        \
			s_fail++;                                                  \
		}                                                              \
	} while (0)

/* ---- fake platform ---- */
static dash_settings_t s_live;
static int s_applied, s_busy;
static void pf_snapshot(dash_settings_t* o) { *o = s_live; }
static pcl_status_t pf_apply(const dash_settings_t* s) {
	if (s_busy) return PCL_ERR_BUSY;
	s_live = *s;
	s_applied++;
	return PCL_OK;
}
static void pf_reboot(int m) { (void)m; }
static const pcs_platform_t PF = {pf_snapshot, pf_apply, pf_reboot, "test_board", "v9.9.9", 800, 480};

/* Sends a request through text lines both ways, as on the UART. */
static uint16_t s_seq;
static pcl_status_t call(uint8_t cmd, const uint8_t* arg, size_t n, pcl_packet_t* rep) {
	pcl_packet_t req = {0};
	req.cmd = cmd;
	req.seq = ++s_seq;
	req.len = (uint16_t)n;
	if (n) memcpy(req.payload, arg, n);
	char line[PCL_MAX_LINE];
	CHECK(pcl_encode_line(&req, line, sizeof(line)) > 0);
	pcl_packet_t got;
	CHECK(pcl_decode_line(line, &got));
	pcl_packet_t out;
	int rb;
	CHECK(pcs_handle(&got, &out, &rb));
	CHECK(pcl_encode_line(&out, line, sizeof(line)) > 0);
	CHECK(pcl_decode_line(line, rep));
	CHECK(rep->cmd == (cmd | PCL_CMD_REPLY) && rep->seq == s_seq && rep->len >= 1);
	return (pcl_status_t)rep->payload[0];
}

static void test_crc_and_framing(void) {
	CHECK(pcl_crc32((const uint8_t*)"123456789", 9) == 0xCBF43926u); /* IEEE check value */
	pcl_packet_t p = {0}, q;
	p.cmd = 0x42;
	p.seq = 0xBEEF;
	p.len = PCL_MAX_PAYLOAD;
	for (int i = 0; i < p.len; i++) p.payload[i] = (uint8_t)(i * 7);
	char line[PCL_MAX_LINE];
	size_t n = pcl_encode_line(&p, line, sizeof(line));
	CHECK(n > 0 && n < sizeof(line) && line[n - 1] == '\n');
	CHECK(pcl_decode_line(line, &q) && q.cmd == 0x42 && q.seq == 0xBEEF && q.len == p.len);
	CHECK(memcmp(q.payload, p.payload, p.len) == 0);
	line[n - 1] = '\r'; /* CR LF from a terminal */
	CHECK(pcl_decode_line(line, &q));
	line[10] ^= 1; /* one flipped bit: CRC or base64 must reject it */
	CHECK(!pcl_decode_line(line, &q));
	CHECK(!pcl_decode_line("I (1234) klm_dash: hello", &q)); /* ESP log line */
	CHECK(!pcl_decode_line("@KLM:####", &q));
	CHECK(!pcl_decode_line("@KLM:", &q));
	p.len = PCL_MAX_PAYLOAD + 1;
	CHECK(pcl_encode_line(&p, line, sizeof(line)) == 0);
	p.len = 4;
	CHECK(pcl_encode_line(&p, line, 20) == 0); /* too small buffer */
}

static void test_settings_codec(void) {
	settings_defaults(&s_live);
	pcl_settings_t w, back;
	pcs_to_wire(&s_live, &w);
	uint8_t buf[PCL_SETTINGS_MAX_BYTES];
	size_t n = pcl_settings_encode(&w, buf, sizeof(buf));
	CHECK(n > 0);
	CHECK(pcl_settings_decode(buf, n, &back));
	CHECK(memcmp(&w, &back, sizeof(w)) == 0);
	CHECK(!pcl_settings_decode(buf, n - 1, &back)); /* truncated */
	uint8_t big[PCL_SETTINGS_MAX_BYTES + 1];
	memcpy(big, buf, n);
	big[n] = 0;
	CHECK(!pcl_settings_decode(big, n + 1, &back)); /* trailing byte */
	buf[0] = 5;
	CHECK(!pcl_settings_decode(buf, n, &back)); /* wrong version */

	/* full pages: worst case still fits the buffer */
	pcl_settings_t full;
	memset(&full, 0, sizeof(full));
	full.version = PCL_SETTINGS_VERSION;
	for (int p = 0; p < PCL_USER_PAGES; p++) full.pages[p].count = PCL_LAYOUT_MAX;
	CHECK(pcl_settings_encode(&full, buf, sizeof(buf)) == PCL_SETTINGS_MAX_BYTES);

	/* v6 (older dash / older .klmdash): no option bytes, still read and written */
	pcl_settings_t v6 = w;
	v6.version = 6;
	for (int p = 0; p < PCL_USER_PAGES; p++)
		for (int i = 0; i < v6.pages[p].count; i++) v6.pages[p].items[i].led = 0;
	size_t n6 = pcl_settings_encode(&v6, buf, sizeof(buf));
	int items = 0;
	for (int p = 0; p < PCL_USER_PAGES; p++) items += v6.pages[p].count;
	CHECK(n6 > 0 && n6 + (size_t)items == n); /* one byte less per item */
	CHECK(pcl_settings_decode(buf, n6, &back) && back.version == 6 && memcmp(&v6, &back, sizeof(v6)) == 0);
	v6.version = 8;
	CHECK(pcl_settings_encode(&v6, buf, sizeof(buf)) == 0); /* unknown version: nothing written */

	/* round trip through dash_settings_t keeps everything the user set */
	dash_settings_t again;
	pcs_from_wire(&w, &s_live, &again);
	pcl_settings_t w2;
	pcs_to_wire(&again, &w2);
	CHECK(memcmp(&w, &w2, sizeof(w)) == 0);
}

static void test_from_wire_sanitizes(void) {
	settings_defaults(&s_live);
	pcl_settings_t w;
	pcs_to_wire(&s_live, &w);
	pcl_layout_t* l = &w.pages[0];
	l->count = 2;
	l->items[0] = (pcl_item_t){ITEM_VALUE, 0, 0, 2, 1, CH_RPM, NAN, 7000, "REGIME", 0};
	l->items[1] = (pcl_item_t){ITEM_VALUE, 1, 0, 2, 1, CH_MAP, NAN, NAN, "", 0}; /* overlaps item 0 */
	w.bar[0] = 0x7FFF;          /* unknown action */
	w.pressure_unit = 9;        /* out of range */
	w.stoich = NAN;
	dash_settings_t out;
	pcs_from_wire(&w, &s_live, &out);
	CHECK(out.pages[0].count == 1 && out.pages[0].items[0].id == CH_RPM);
	CHECK(out.bar[0] == ACTION_NONE);
	CHECK(out.pressure_unit == PRESSURE_KPA);
	CHECK(fabsf(out.stoich - 14.7f) < 1e-6f);

	/* round gauges and the dark style come through; an unknown style falls back to relief */
	l->count = 2;
	l->items[0] = (pcl_item_t){ITEM_TACH, 2, 0, 2, 4, 0, NAN, NAN, "", 0};
	l->items[1] = (pcl_item_t){ITEM_DIAL, 0, 0, 1, 2, CH_OIL_PRESS, 100, NAN, "", 0};
	w.flat_style = STYLE_DARK;
	pcs_from_wire(&w, &s_live, &out);
	CHECK(out.pages[0].count == 2 && out.pages[0].items[0].type == ITEM_TACH && out.pages[0].items[1].type == ITEM_DIAL);
	CHECK(out.pages[0].items[1].id == CH_OIL_PRESS && out.pages[0].items[1].alarm_lo == 100);
	CHECK(out.flat_style == STYLE_DARK);
	w.flat_style = STYLE_LAST + 3; /* unknown style */
	pcs_from_wire(&w, &s_live, &out);
	CHECK(out.flat_style == STYLE_RELIEF);

	/* option byte: kept through the wire (shift lights off, corner light), checked by settings_validate */
	l->count = 3;
	l->items[0] = (pcl_item_t){ITEM_TACH, 2, 0, 2, 4, 0, NAN, NAN, "", TACH_NO_LEDS};
	l->items[1] = (pcl_item_t){ITEM_VALUE, 0, 0, 1, 1, CH_T_OIL, NAN, NAN, "", IND_FAN1};
	l->items[2] = (pcl_item_t){ITEM_VALUE, 0, 1, 1, 1, CH_MAP, NAN, NAN, "", 200};
	pcs_from_wire(&w, &s_live, &out);
	settings_validate(&out);
	CHECK(out.pages[0].items[0].led == TACH_NO_LEDS);
	CHECK(out.pages[0].items[1].led == IND_FAN1);
	CHECK(out.pages[0].items[2].led == 0); /* unknown indicator */
	pcl_settings_t w3;
	pcs_to_wire(&out, &w3);
	CHECK(w3.pages[0].items[0].led == TACH_NO_LEDS && w3.pages[0].items[1].led == IND_FAN1);
}

static void test_server(void) {
	settings_defaults(&s_live);
	pcs_init(&PF);
	pcl_packet_t rep;

	CHECK(call(PCL_CMD_HELLO, NULL, 0, &rep) == PCL_OK);
	pcl_reader_t r;
	pcl_r_init(&r, rep.payload + 1, rep.len - 1u);
	pcl_hello_t h;
	CHECK(pcl_hello_decode(&r, &h));
	CHECK(h.proto == PCL_PROTO_VERSION && h.settings_version == PCL_SETTINGS_VERSION && h.grid_cols == 6 &&
	      h.layout_max == 16 && h.lcd_w == 800 && strcmp(h.board, "test_board") == 0 &&
	      strcmp(h.fw_version, "v9.9.9") == 0);

	/* catalogs, paged until complete */
	const int totals[5] = {CH_COUNT, action_count(), indicator_count(), ITEM_TYPE_LAST, STYLE_LAST + 1};
	for (int kind = 0; kind < 5; kind++) {
		int got = 0, total = -1, pages = 0;
		while (total < 0 || got < total) {
			uint8_t arg[3] = {(uint8_t)kind, (uint8_t)got, (uint8_t)(got >> 8)};
			CHECK(call(PCL_CMD_CATALOG, arg, 3, &rep) == PCL_OK);
			pcl_r_init(&r, rep.payload + 1, rep.len - 1u);
			total = pcl_r_u16(&r);
			int n = pcl_r_u8(&r);
			CHECK(n > 0);
			for (int i = 0; i < n; i++) {
				pcl_entry_t e;
				CHECK(pcl_entry_decode(&r, (pcl_catalog_t)kind, &e));
				CHECK(e.name[0] != 0);
				if (kind == PCL_CAT_CHANNELS && got + i == CH_RPM) CHECK(e.max > e.min);
				if (kind == PCL_CAT_STYLES) { /* every style the dash draws, by its number, with its name */
					CHECK(e.id == got + i && strcmp(e.name, settings_style_name(e.id)) == 0);
				}
				if (kind == PCL_CAT_ITEM_TYPES) {
					/* every type the dash draws, with its real minimum size and options */
					uint8_t mw, mh;
					layout_min_size((uint8_t)e.id, &mw, &mh);
					CHECK(e.id >= 1 && e.id <= ITEM_TYPE_LAST && e.min == mw && e.max == mh);
					if (e.id == ITEM_TACH) CHECK(e.group == PCL_TYPE_OPT_HIDE && strcmp(e.extra, "LED de shift") == 0);
					if (e.id == ITEM_VALUE) CHECK((e.group & PCL_TYPE_OPT_LIGHT) && (e.group & PCL_TYPE_CHANNEL));
				}
			}
			CHECK(r.pos == r.len);
			got += n;
			if (++pages > 50 || n == 0) break;
		}
		CHECK(total == totals[kind] && got == total);
	}
	uint8_t bad[3] = {9, 0, 0};
	CHECK(call(PCL_CMD_CATALOG, bad, 3, &rep) == PCL_ERR_BAD_ARG);

	/* read settings by chunks */
	uint8_t buf[PCL_SETTINGS_MAX_BYTES];
	size_t total = 0, off = 0;
	uint32_t crc = 0;
	do {
		uint8_t arg[2] = {(uint8_t)off, (uint8_t)(off >> 8)};
		CHECK(call(PCL_CMD_GET_SETTINGS, arg, 2, &rep) == PCL_OK);
		pcl_r_init(&r, rep.payload + 1, rep.len - 1u);
		total = pcl_r_u16(&r);
		crc = pcl_r_u32(&r);
		size_t n = r.len - r.pos;
		CHECK(n > 0 && off + n <= total);
		pcl_r_bytes(&r, buf + off, n);
		off += n;
	} while (off < total);
	CHECK(pcl_crc32(buf, total) == crc);
	pcl_settings_t ws;
	CHECK(pcl_settings_decode(buf, total, &ws));

	/* change a page name and a tile, write it back */
	strcpy(ws.page_name[1], "PISTE");
	ws.pages[0].count = 1;
	ws.pages[0].items[0] = (pcl_item_t){ITEM_VALUE, 2, 1, 2, 2, CH_T_OIL, NAN, 130, "HUILE", 0};
	size_t n = pcl_settings_encode(&ws, buf, sizeof(buf));
	uint32_t c = pcl_crc32(buf, n);
	uint8_t begin[6] = {(uint8_t)n, (uint8_t)(n >> 8), (uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16),
	                    (uint8_t)(c >> 24)};
	CHECK(call(PCL_CMD_PUT_BEGIN, begin, 6, &rep) == PCL_OK);
	uint8_t chunk[PCL_MAX_PAYLOAD];
	uint8_t skip[2] = {10, 0};
	CHECK(call(PCL_CMD_PUT_DATA, skip, 2, &rep) == PCL_ERR_SEQUENCE); /* out of order */
	for (size_t o = 0; o < n; o += 200) {
		size_t k = n - o < 200 ? n - o : 200;
		chunk[0] = (uint8_t)o;
		chunk[1] = (uint8_t)(o >> 8);
		memcpy(chunk + 2, buf + o, k);
		CHECK(call(PCL_CMD_PUT_DATA, chunk, k + 2, &rep) == PCL_OK);
	}
	int before = s_applied;
	CHECK(call(PCL_CMD_PUT_COMMIT, NULL, 0, &rep) == PCL_OK);
	CHECK(s_applied == before + 1);
	CHECK(strcmp(s_live.page_name[1], "PISTE") == 0);
	CHECK(s_live.pages[0].count == 1 && s_live.pages[0].items[0].id == CH_T_OIL);
	CHECK(strcmp(s_live.pages[0].items[0].label, "HUILE") == 0);

	/* commit without data, bad CRC, editor busy */
	CHECK(call(PCL_CMD_PUT_COMMIT, NULL, 0, &rep) == PCL_ERR_CRC);
	begin[2] ^= 0xFF;
	CHECK(call(PCL_CMD_PUT_BEGIN, begin, 6, &rep) == PCL_OK);
	for (size_t o = 0; o < n; o += 200) {
		size_t k = n - o < 200 ? n - o : 200;
		chunk[0] = (uint8_t)o;
		chunk[1] = (uint8_t)(o >> 8);
		memcpy(chunk + 2, buf + o, k);
		call(PCL_CMD_PUT_DATA, chunk, k + 2, &rep);
	}
	CHECK(call(PCL_CMD_PUT_COMMIT, NULL, 0, &rep) == PCL_ERR_CRC);
	begin[2] ^= 0xFF;
	s_busy = 1;
	CHECK(call(PCL_CMD_PUT_BEGIN, begin, 6, &rep) == PCL_OK);
	for (size_t o = 0; o < n; o += 200) {
		size_t k = n - o < 200 ? n - o : 200;
		chunk[0] = (uint8_t)o;
		chunk[1] = (uint8_t)(o >> 8);
		memcpy(chunk + 2, buf + o, k);
		call(PCL_CMD_PUT_DATA, chunk, k + 2, &rep);
	}
	CHECK(call(PCL_CMD_PUT_COMMIT, NULL, 0, &rep) == PCL_ERR_BUSY);
	s_busy = 0;

	uint8_t mode = 1;
	CHECK(call(PCL_CMD_REBOOT, &mode, 1, &rep) == PCL_OK);
	mode = 5;
	CHECK(call(PCL_CMD_REBOOT, &mode, 1, &rep) == PCL_ERR_BAD_ARG);
	CHECK(call(0x33, NULL, 0, &rep) == PCL_ERR_UNKNOWN_CMD);

	/* replies are never answered (echo safety) */
	pcl_packet_t echo = {0}, out;
	int rb;
	echo.cmd = PCL_CMD_HELLO | PCL_CMD_REPLY;
	CHECK(!pcs_handle(&echo, &out, &rb));
}

int main(void) {
	test_crc_and_framing();
	test_settings_codec();
	test_from_wire_sanitizes();
	test_server();
	if (s_fail) {
		printf("test_pclink: %d failure(s)\n", s_fail);
		return 1;
	}
	printf("test_pclink: OK\n");
	return 0;
}

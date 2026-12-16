#include "radio_format.h"

#include <string.h>

/* byte order of the u16 fields: see the header, not confirmed against the gateway source */
#define RADIO_LE 1

static void put16(uint8_t* p, uint16_t v) {
#if RADIO_LE
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
#else
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
#endif
}

static uint16_t get16(const uint8_t* p) {
#if RADIO_LE
	return (uint16_t)(p[0] | (p[1] << 8));
#else
	return (uint16_t)((p[0] << 8) | p[1]);
#endif
}

size_t radio_build(uint8_t* out, size_t cap, uint8_t role, uint8_t fingerprint, uint16_t seq,
	const radio_frame_t* f, int n) {
	if (n < 0 || n > RADIO_MAX_FRAMES || cap < RADIO_HDR_LEN) {
		return 0;
	}
	out[0] = RADIO_MAGIC;
	out[1] = RADIO_VERSION;
	out[2] = (uint8_t)((role & 1u) | (uint8_t)(fingerprint << 1));
	out[3] = (uint8_t)n;
	put16(out + 4, seq);
	size_t len = RADIO_HDR_LEN;
	for (int i = 0; i < n; i++) {
		const uint8_t dlc = f[i].dlc > 8 ? 8 : f[i].dlc;
		if (len + 2 + dlc > cap || len + 2 + dlc > RADIO_MAX_LEN || f[i].id > 0x7FF) {
			return 0;
		}
		put16(out + len, (uint16_t)((f[i].id & 0x7FF) | ((dlc & 0x0F) << 11)));
		memcpy(out + len + 2, f[i].data, dlc);
		len += 2 + dlc;
	}
	return len;
}

int radio_parse(const uint8_t* in, size_t len, radio_hdr_t* h, radio_frame_t* f, int max) {
	if (len < RADIO_HDR_LEN || len > RADIO_MAX_LEN || in[0] != RADIO_MAGIC || in[1] != RADIO_VERSION) {
		return -1;
	}
	h->role = in[2] & 1u;
	h->fingerprint = (uint8_t)(in[2] >> 1);
	h->count = in[3];
	h->seq = get16(in + 4);
	if (h->count > RADIO_MAX_FRAMES || h->count > max) {
		return -1;
	}
	size_t pos = RADIO_HDR_LEN;
	for (int i = 0; i < h->count; i++) {
		if (pos + 2 > len) {
			return -1;
		}
		const uint16_t w = get16(in + pos);
		const uint8_t dlc = (uint8_t)((w >> 11) & 0x0F);
		if ((w & 0x8000u) || dlc > 8 || pos + 2 + dlc > len) {
			return -1;
		}
		f[i].id = w & 0x7FF;
		f[i].dlc = dlc;
		memset(f[i].data, 0, sizeof(f[i].data));
		memcpy(f[i].data, in + pos + 2, dlc);
		pos += 2 + dlc;
	}
	return pos == len ? h->count : -1; /* trailing bytes: not ours */
}

/* ---------------------------------------------------------------- receive */

void radio_rx_init(radio_rx_t* r) {
	memset(r, 0, sizeof(*r));
	r->quality_pct = 0xFF;
}

static void quality_tick(radio_rx_t* r, uint32_t now_ms) {
	if (r->win_start_ms == 0) {
		r->win_start_ms = now_ms ? now_ms : 1;
		return;
	}
	if (now_ms - r->win_start_ms >= 1000) {
		const uint32_t total = (uint32_t)r->win_ok + r->win_lost;
		r->quality_pct = total ? (uint8_t)((r->win_ok * 100u) / total) : 0;
		r->win_ok = r->win_lost = 0;
		r->win_start_ms = now_ms ? now_ms : 1;
	}
}

int radio_rx_packet(radio_rx_t* r, const uint8_t* in, size_t len, int8_t rssi, uint32_t now_ms,
	radio_frame_t* f, int max) {
	radio_rx_link_ok(r, now_ms);
	radio_hdr_t h;
	const int n = radio_parse(in, len, &h, f, max);
	if (n < 0 || h.role != RADIO_ROLE_ECU) {
		r->rejected++; /* bad format, or another dash (same role) */
		return 0;
	}
	if (r->have_seq) {
		const int16_t d = (int16_t)(uint16_t)(h.seq - r->last_seq);
		if (d <= 0) {
			r->rejected++;
			if (++r->rejects_in_row < RADIO_RESYNC_REJECTS) {
				return 0; /* old or repeated */
			}
			r->have_seq = false; /* 8 in a row: the sender restarted, take its numbering */
		} else if (d > 1) {
			r->lost += (uint32_t)(d - 1);
			r->win_lost = (uint16_t)(r->win_lost + (d - 1));
		}
	}
	r->have_seq = true;
	r->last_seq = h.seq;
	r->rejects_in_row = 0;
	r->link = true;
	r->last_rx_ms = now_ms;
	r->rssi = rssi;
	r->peer_fingerprint = h.fingerprint;
	r->packets++;
	r->win_ok++;
	quality_tick(r, now_ms);
	return n;
}

bool radio_rx_link_ok(radio_rx_t* r, uint32_t now_ms) {
	if (r->link && now_ms - r->last_rx_ms > RADIO_LINK_LOST_MS) {
		r->link = false;
		r->have_seq = false; /* the sender resets too */
		r->quality_pct = 0xFF;
		r->win_ok = r->win_lost = 0;
		r->win_start_ms = 0;
	}
	return r->link;
}

/* ---------------------------------------------------------------- send */

void radio_tx_init(radio_tx_t* t) {
	memset(t, 0, sizeof(*t));
}

void radio_tx_push(radio_tx_t* t, uint16_t id, const uint8_t* data, uint8_t dlc, bool urgent, uint32_t now_ms) {
	if (t->count == RADIO_TX_QUEUE) {
		t->head = (t->head + 1) % RADIO_TX_QUEUE; /* full: the oldest goes */
		t->count--;
		t->dropped++;
	}
	if (t->count == 0) {
		t->first_ms = now_ms;
	}
	radio_frame_t* f = &t->q[(t->head + t->count) % RADIO_TX_QUEUE];
	f->id = id & 0x7FF;
	f->dlc = dlc > 8 ? 8 : dlc;
	memset(f->data, 0, sizeof(f->data));
	memcpy(f->data, data, f->dlc);
	t->count++;
	t->urgent = t->urgent || urgent;
}

size_t radio_tx_poll(radio_tx_t* t, uint32_t now_ms, uint8_t* out, size_t cap) {
	const bool window = t->count && now_ms - t->first_ms >= RADIO_WINDOW_MS;
	const bool keepalive = !t->sent_once || now_ms - t->last_send_ms >= RADIO_KEEPALIVE_MS;
	if (!t->urgent && !window && !(t->count == 0 && keepalive)) {
		return 0;
	}
	radio_frame_t batch[RADIO_MAX_FRAMES];
	int n = 0;
	size_t len = RADIO_HDR_LEN;
	while (n < t->count && n < RADIO_MAX_FRAMES) {
		const radio_frame_t* f = &t->q[(t->head + n) % RADIO_TX_QUEUE];
		if (len + 2 + f->dlc > RADIO_MAX_LEN) {
			break;
		}
		len += 2 + f->dlc;
		batch[n++] = *f;
	}
	const size_t out_len = radio_build(out, cap, RADIO_ROLE_DASH, 0, t->seq, batch, n);
	if (!out_len) {
		return 0;
	}
	t->seq++;
	t->head = (t->head + n) % RADIO_TX_QUEUE;
	t->count -= n;
	t->urgent = false;
	if (t->count) {
		t->first_ms = now_ms; /* the rest goes in the next window */
	}
	t->last_send_ms = now_ms;
	t->sent_once = true;
	return out_len;
}

/* ---------------------------------------------------------------- configuration */

#include <stdio.h>

void radio_cfg_default(radio_cfg_t* c) {
	memset(c, 0, sizeof(*c));
	c->version = RADIO_CFG_VERSION;
	c->channel = 1;
}

bool radio_cfg_complete(const radio_cfg_t* c) {
	static const uint8_t zero[6];
	return c->source == 1 && c->have_keys && c->channel >= 1 && c->channel <= 13 &&
		memcmp(c->peer, zero, 6) != 0;
}

static int hexval(char ch) {
	if (ch >= '0' && ch <= '9') return ch - '0';
	if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
	if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
	return -1;
}

/* exactly n bytes of hex, optional ':' between bytes when colons is true */
static bool parse_hex(const char* v, size_t vlen, uint8_t* out, size_t n, bool colons) {
	size_t pos = 0;
	for (size_t i = 0; i < n; i++) {
		if (colons && i > 0 && pos < vlen && v[pos] == ':') {
			pos++;
		}
		if (pos + 2 > vlen) return false;
		const int hi = hexval(v[pos]), lo = hexval(v[pos + 1]);
		if (hi < 0 || lo < 0) return false;
		out[i] = (uint8_t)(hi << 4 | lo);
		pos += 2;
	}
	return pos == vlen;
}

static bool fail(char* err, size_t cap, const char* what) {
	snprintf(err, cap, "%s", what);
	return false;
}

bool radio_cfg_set(radio_cfg_t* c, const char* args, char* err, size_t err_cap) {
	radio_cfg_t n = *c;
	bool pmk = false, lmk = false;
	const char* p = args;
	for (;;) {
		while (*p == ' ') p++;
		if (!*p) break;
		const char* end = p;
		while (*end && *end != ' ') end++;
		const char* eq = memchr(p, '=', (size_t)(end - p));
		if (!eq) return fail(err, err_cap, "expected key=value");
		const size_t klen = (size_t)(eq - p), vlen = (size_t)(end - eq - 1);
		const char* v = eq + 1;
#define KEY(s) (klen == sizeof(s) - 1 && memcmp(p, s, klen) == 0)
#define VAL(s) (vlen == sizeof(s) - 1 && memcmp(v, s, vlen) == 0)
		if (KEY("source")) {
			if (VAL("radio")) n.source = 1;
			else if (VAL("can")) n.source = 0;
			else return fail(err, err_cap, "invalid value for source");
		} else if (KEY("channel")) {
			int ch = 0;
			for (size_t i = 0; i < vlen; i++) {
				if (v[i] < '0' || v[i] > '9' || i > 1) return fail(err, err_cap, "invalid value for channel");
				ch = ch * 10 + (v[i] - '0');
			}
			if (vlen == 0 || ch < 1 || ch > 13) return fail(err, err_cap, "invalid value for channel");
			n.channel = (uint8_t)ch;
		} else if (KEY("peer")) {
			if (!parse_hex(v, vlen, n.peer, 6, true)) return fail(err, err_cap, "invalid value for peer");
		} else if (KEY("pmk")) {
			if (!parse_hex(v, vlen, n.pmk, 16, false)) return fail(err, err_cap, "invalid value for pmk");
			pmk = true;
		} else if (KEY("lmk")) {
			if (!parse_hex(v, vlen, n.lmk, 16, false)) return fail(err, err_cap, "invalid value for lmk");
			lmk = true;
		} else {
			return fail(err, err_cap, "unknown key");
		}
#undef KEY
#undef VAL
		p = end;
	}
	if (pmk != lmk) return fail(err, err_cap, "pmk and lmk go together");
	if (pmk) n.have_keys = 1;
	*c = n;
	return true;
}

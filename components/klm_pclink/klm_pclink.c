#include "klm_pclink.h"

#include <string.h>

/* ---------------------------------------------------------------- CRC-32 (IEEE, reflected) */
uint32_t pcl_crc32(const uint8_t* data, size_t n) {
	uint32_t c = 0xFFFFFFFFu;
	for (size_t i = 0; i < n; i++) {
		c ^= data[i];
		for (int k = 0; k < 8; k++) {
			c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
		}
	}
	return ~c;
}

/* ---------------------------------------------------------------- base64 */
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64_val(char c) {
	if (c >= 'A' && c <= 'Z') return c - 'A';
	if (c >= 'a' && c <= 'z') return c - 'a' + 26;
	if (c >= '0' && c <= '9') return c - '0' + 52;
	if (c == '+') return 62;
	if (c == '/') return 63;
	return -1;
}

static size_t b64_encode(const uint8_t* in, size_t n, char* out) {
	size_t o = 0;
	for (size_t i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)in[i] << 16;
		if (i + 1 < n) v |= (uint32_t)in[i + 1] << 8;
		if (i + 2 < n) v |= in[i + 2];
		out[o++] = B64[(v >> 18) & 63];
		out[o++] = B64[(v >> 12) & 63];
		out[o++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
		out[o++] = i + 2 < n ? B64[v & 63] : '=';
	}
	return o;
}

/* returns decoded length or -1 */
static long b64_decode(const char* in, size_t n, uint8_t* out, size_t cap) {
	if (n % 4) return -1;
	size_t o = 0;
	for (size_t i = 0; i < n; i += 4) {
		int a = b64_val(in[i]), b = b64_val(in[i + 1]);
		int c = in[i + 2] == '=' ? 0 : b64_val(in[i + 2]);
		int d = in[i + 3] == '=' ? 0 : b64_val(in[i + 3]);
		if (a < 0 || b < 0 || c < 0 || d < 0) return -1;
		if (in[i + 2] == '=' && in[i + 3] != '=') return -1;
		if ((in[i + 2] == '=' || in[i + 3] == '=') && i + 4 != n) return -1;
		uint32_t v = ((uint32_t)a << 18) | ((uint32_t)b << 12) | ((uint32_t)c << 6) | (uint32_t)d;
		size_t k = in[i + 2] == '=' ? 1 : in[i + 3] == '=' ? 2 : 3;
		if (o + k > cap) return -1;
		out[o++] = (uint8_t)(v >> 16);
		if (k > 1) out[o++] = (uint8_t)(v >> 8);
		if (k > 2) out[o++] = (uint8_t)v;
	}
	return (long)o;
}

/* ---------------------------------------------------------------- writer / reader */
void pcl_w_init(pcl_writer_t* w, uint8_t* buf, size_t cap) {
	w->buf = buf;
	w->cap = cap;
	w->pos = 0;
	w->ok = true;
}

void pcl_w_bytes(pcl_writer_t* w, const void* data, size_t n) {
	if (!w->ok || w->pos + n > w->cap) {
		w->ok = false;
		return;
	}
	memcpy(w->buf + w->pos, data, n);
	w->pos += n;
}

void pcl_w_u8(pcl_writer_t* w, uint8_t v) {
	pcl_w_bytes(w, &v, 1);
}

void pcl_w_u16(pcl_writer_t* w, uint16_t v) {
	uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
	pcl_w_bytes(w, b, 2);
}

void pcl_w_u32(pcl_writer_t* w, uint32_t v) {
	uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
	pcl_w_bytes(w, b, 4);
}

void pcl_w_f32(pcl_writer_t* w, float v) {
	uint32_t u;
	memcpy(&u, &v, 4);
	pcl_w_u32(w, u);
}

void pcl_w_fixstr(pcl_writer_t* w, const char* s, size_t n) {
	uint8_t tmp[64] = {0};
	if (n > sizeof(tmp)) {
		w->ok = false;
		return;
	}
	size_t l = 0;
	while (s && l < n && s[l]) l++; /* strnlen is not C99 */
	memcpy(tmp, s, l);
	pcl_w_bytes(w, tmp, n);
}

void pcl_w_str(pcl_writer_t* w, const char* s) {
	size_t l = s ? strlen(s) : 0;
	if (l > 255) l = 255;
	pcl_w_u8(w, (uint8_t)l);
	pcl_w_bytes(w, s, l);
}

void pcl_r_init(pcl_reader_t* r, const uint8_t* buf, size_t len) {
	r->buf = buf;
	r->len = len;
	r->pos = 0;
	r->ok = true;
}

void pcl_r_bytes(pcl_reader_t* r, void* out, size_t n) {
	if (!r->ok || r->pos + n > r->len) {
		r->ok = false;
		memset(out, 0, n);
		return;
	}
	memcpy(out, r->buf + r->pos, n);
	r->pos += n;
}

uint8_t pcl_r_u8(pcl_reader_t* r) {
	uint8_t v;
	pcl_r_bytes(r, &v, 1);
	return v;
}

uint16_t pcl_r_u16(pcl_reader_t* r) {
	uint8_t b[2];
	pcl_r_bytes(r, b, 2);
	return (uint16_t)(b[0] | (b[1] << 8));
}

uint32_t pcl_r_u32(pcl_reader_t* r) {
	uint8_t b[4];
	pcl_r_bytes(r, b, 4);
	return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

float pcl_r_f32(pcl_reader_t* r) {
	uint32_t u = pcl_r_u32(r);
	float v;
	memcpy(&v, &u, 4);
	return v;
}

void pcl_r_fixstr(pcl_reader_t* r, char* out, size_t n) {
	pcl_r_bytes(r, out, n);
	if (n) out[n - 1] = 0;
}

void pcl_r_str(pcl_reader_t* r, char* out, size_t cap) {
	uint8_t l = pcl_r_u8(r);
	char tmp[256];
	pcl_r_bytes(r, tmp, l);
	size_t k = l < cap - 1 ? l : cap - 1;
	memcpy(out, tmp, k);
	out[k] = 0;
}

/* ---------------------------------------------------------------- framing */
size_t pcl_encode_line(const pcl_packet_t* p, char* out, size_t cap) {
	if (p->len > PCL_MAX_PAYLOAD) return 0;
	uint8_t raw[PCL_MAX_PACKET];
	pcl_writer_t w;
	pcl_w_init(&w, raw, sizeof(raw));
	pcl_w_u8(&w, PCL_PROTO_VERSION);
	pcl_w_u8(&w, p->cmd);
	pcl_w_u16(&w, p->seq);
	pcl_w_u16(&w, p->len);
	pcl_w_bytes(&w, p->payload, p->len);
	pcl_w_u32(&w, pcl_crc32(raw, w.pos));
	size_t need = 5 + ((w.pos + 2) / 3) * 4 + 2;
	if (!w.ok || need > cap) return 0;
	memcpy(out, PCL_PREFIX, 5);
	size_t n = 5 + b64_encode(raw, w.pos, out + 5);
	out[n++] = '\n';
	out[n] = 0;
	return n;
}

bool pcl_decode_line(const char* line, pcl_packet_t* p) {
	if (strncmp(line, PCL_PREFIX, 5) != 0) return false;
	const char* b = line + 5;
	size_t n = strlen(b);
	while (n && (b[n - 1] == '\n' || b[n - 1] == '\r' || b[n - 1] == ' ')) n--;
	uint8_t raw[PCL_MAX_PACKET];
	long got = b64_decode(b, n, raw, sizeof(raw));
	if (got < PCL_HEADER_LEN + 4) return false;
	pcl_reader_t r;
	pcl_r_init(&r, raw, (size_t)got);
	if (pcl_r_u8(&r) != PCL_PROTO_VERSION) return false;
	p->cmd = pcl_r_u8(&r);
	p->seq = pcl_r_u16(&r);
	p->len = pcl_r_u16(&r);
	if (p->len > PCL_MAX_PAYLOAD || (size_t)got != PCL_HEADER_LEN + p->len + 4u) return false;
	pcl_r_bytes(&r, p->payload, p->len);
	uint32_t crc = pcl_r_u32(&r);
	return r.ok && crc == pcl_crc32(raw, PCL_HEADER_LEN + p->len);
}

/* ---------------------------------------------------------------- settings */
size_t pcl_settings_encode(const pcl_settings_t* s, uint8_t* out, size_t cap) {
	if (s->version < PCL_SETTINGS_VERSION_MIN || s->version > PCL_SETTINGS_VERSION) {
		return 0;
	}
	const bool opt = s->version >= 7;
	pcl_writer_t w;
	pcl_w_init(&w, out, cap);
	pcl_w_u32(&w, s->version);
	for (int p = 0; p < PCL_USER_PAGES; p++) {
		const pcl_layout_t* l = &s->pages[p];
		uint8_t n = l->count > PCL_LAYOUT_MAX ? PCL_LAYOUT_MAX : l->count;
		pcl_w_u8(&w, n);
		for (int i = 0; i < n; i++) {
			const pcl_item_t* it = &l->items[i];
			pcl_w_u8(&w, it->type);
			pcl_w_u8(&w, it->x);
			pcl_w_u8(&w, it->y);
			pcl_w_u8(&w, it->w);
			pcl_w_u8(&w, it->h);
			if (opt) pcl_w_u8(&w, it->led);
			pcl_w_u16(&w, it->id);
			pcl_w_f32(&w, it->alarm_lo);
			pcl_w_f32(&w, it->alarm_hi);
			pcl_w_fixstr(&w, it->label, PCL_LABEL_LEN);
		}
	}
	for (int p = 0; p < PCL_USER_PAGES; p++) {
		pcl_w_fixstr(&w, s->page_name[p], PCL_PAGE_NAME_LEN);
	}
	for (int b = 0; b < PCL_BAR_SLOTS; b++) {
		pcl_w_u16(&w, s->bar[b]);
		pcl_w_fixstr(&w, s->bar_label[b], PCL_LABEL_LEN);
	}
	pcl_w_u8(&w, s->demo);
	pcl_w_u8(&w, s->pressure_unit);
	pcl_w_u8(&w, s->mixture_unit);
	pcl_w_u8(&w, s->flat_style);
	pcl_w_f32(&w, s->stoich);
	return w.ok ? w.pos : 0;
}

bool pcl_settings_decode(const uint8_t* in, size_t len, pcl_settings_t* s) {
	memset(s, 0, sizeof(*s));
	pcl_reader_t r;
	pcl_r_init(&r, in, len);
	s->version = pcl_r_u32(&r);
	if (s->version < PCL_SETTINGS_VERSION_MIN || s->version > PCL_SETTINGS_VERSION) return false;
	const bool opt = s->version >= 7;
	for (int p = 0; p < PCL_USER_PAGES; p++) {
		pcl_layout_t* l = &s->pages[p];
		l->count = pcl_r_u8(&r);
		if (l->count > PCL_LAYOUT_MAX) return false;
		for (int i = 0; i < l->count; i++) {
			pcl_item_t* it = &l->items[i];
			it->type = pcl_r_u8(&r);
			it->x = pcl_r_u8(&r);
			it->y = pcl_r_u8(&r);
			it->w = pcl_r_u8(&r);
			it->h = pcl_r_u8(&r);
			it->led = opt ? pcl_r_u8(&r) : 0;
			it->id = pcl_r_u16(&r);
			it->alarm_lo = pcl_r_f32(&r);
			it->alarm_hi = pcl_r_f32(&r);
			pcl_r_fixstr(&r, it->label, PCL_LABEL_LEN);
		}
	}
	for (int p = 0; p < PCL_USER_PAGES; p++) {
		pcl_r_fixstr(&r, s->page_name[p], PCL_PAGE_NAME_LEN);
	}
	for (int b = 0; b < PCL_BAR_SLOTS; b++) {
		s->bar[b] = pcl_r_u16(&r);
		pcl_r_fixstr(&r, s->bar_label[b], PCL_LABEL_LEN);
	}
	s->demo = pcl_r_u8(&r);
	s->pressure_unit = pcl_r_u8(&r);
	s->mixture_unit = pcl_r_u8(&r);
	s->flat_style = pcl_r_u8(&r);
	s->stoich = pcl_r_f32(&r);
	return r.ok && r.pos == len;
}

/* ---------------------------------------------------------------- hello / catalog */
void pcl_hello_encode(pcl_writer_t* w, const pcl_hello_t* h) {
	pcl_w_u8(w, h->proto);
	pcl_w_u32(w, h->settings_version);
	pcl_w_u8(w, h->grid_cols);
	pcl_w_u8(w, h->grid_rows);
	pcl_w_u8(w, h->layout_max);
	pcl_w_u8(w, h->label_len);
	pcl_w_u8(w, h->user_pages);
	pcl_w_u8(w, h->page_name_len);
	pcl_w_u8(w, h->bar_slots);
	pcl_w_u16(w, h->lcd_w);
	pcl_w_u16(w, h->lcd_h);
	pcl_w_str(w, h->board);
	pcl_w_str(w, h->fw_version);
}

bool pcl_hello_decode(pcl_reader_t* r, pcl_hello_t* h) {
	memset(h, 0, sizeof(*h));
	h->proto = pcl_r_u8(r);
	h->settings_version = pcl_r_u32(r);
	h->grid_cols = pcl_r_u8(r);
	h->grid_rows = pcl_r_u8(r);
	h->layout_max = pcl_r_u8(r);
	h->label_len = pcl_r_u8(r);
	h->user_pages = pcl_r_u8(r);
	h->page_name_len = pcl_r_u8(r);
	h->bar_slots = pcl_r_u8(r);
	h->lcd_w = pcl_r_u16(r);
	h->lcd_h = pcl_r_u16(r);
	pcl_r_str(r, h->board, sizeof(h->board));
	pcl_r_str(r, h->fw_version, sizeof(h->fw_version));
	return r->ok;
}

void pcl_entry_encode(pcl_writer_t* w, pcl_catalog_t kind, const pcl_entry_t* e) {
	pcl_w_u16(w, e->id);
	pcl_w_u8(w, e->group);
	pcl_w_str(w, e->name);
	pcl_w_str(w, e->extra);
	if (kind == PCL_CAT_ITEM_TYPES) {
		pcl_w_u8(w, (uint8_t)e->min);
		pcl_w_u8(w, (uint8_t)e->max);
	}
	if (kind == PCL_CAT_CHANNELS) {
		pcl_w_f32(w, e->min);
		pcl_w_f32(w, e->max);
		pcl_w_f32(w, e->alarm_lo);
		pcl_w_f32(w, e->alarm_hi);
	}
}

bool pcl_entry_decode(pcl_reader_t* r, pcl_catalog_t kind, pcl_entry_t* e) {
	memset(e, 0, sizeof(*e));
	e->id = pcl_r_u16(r);
	e->group = pcl_r_u8(r);
	pcl_r_str(r, e->name, sizeof(e->name));
	pcl_r_str(r, e->extra, sizeof(e->extra));
	if (kind == PCL_CAT_ITEM_TYPES) {
		e->min = pcl_r_u8(r);
		e->max = pcl_r_u8(r);
	}
	if (kind == PCL_CAT_CHANNELS) {
		e->min = pcl_r_f32(r);
		e->max = pcl_r_f32(r);
		e->alarm_lo = pcl_r_f32(r);
		e->alarm_hi = pcl_r_f32(r);
	}
	return r->ok;
}

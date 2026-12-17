#include "pc_link_server.h"

#include <math.h>
#include <string.h>

#include "actions.h"
#include "channels.h"
#include "lang.h"
#include "layout.h"

/* The wire limits must match the firmware model. */
_Static_assert(PCL_GRID_COLS == GRID_COLS, "grid");
_Static_assert(PCL_GRID_ROWS == GRID_ROWS, "grid");
_Static_assert(PCL_LAYOUT_MAX == LAYOUT_MAX, "layout");
_Static_assert(PCL_LABEL_LEN == LAYOUT_LABEL_LEN, "label");
_Static_assert(PCL_USER_PAGES == USER_PAGES, "pages");
_Static_assert(PCL_PAGE_NAME_LEN == PAGE_NAME_LEN, "page name");
_Static_assert(PCL_BAR_SLOTS == BAR_SLOTS, "bar");
/* The wire format (PCL_SETTINGS_VERSION) and the flash blob (SETTINGS_VERSION_CURRENT) have their
   own versions: v7 on the wire only adds the option byte that the blob already stored. */
_Static_assert(PCL_SETTINGS_VERSION >= 7, "the wire must carry layout_item_t.led");
_Static_assert(ITEM_TYPE_LAST == 7, "new item type: add it to ITEM_TYPES below");

/* What KLM Studio needs to place and edit each kind of item without knowing it (PCL_CAT_ITEM_TYPES). */
static const struct {
	uint8_t type;
	uint8_t flags;
	const char* name;  /* French, translated with T() */
	const char* extra; /* PCL_TYPE_OPT_HIDE: what the option hides */
} ITEM_TYPES[] = {
	{ ITEM_VALUE, PCL_TYPE_CHANNEL | PCL_TYPE_ALARMS | PCL_TYPE_LABEL | PCL_TYPE_OPT_LIGHT, "Valeur", "" },
	{ ITEM_DIAL, PCL_TYPE_CHANNEL | PCL_TYPE_ALARMS | PCL_TYPE_LABEL, "Cadran rond", "" },
	{ ITEM_TACH, PCL_TYPE_OPT_HIDE, "Compte-tours rond", "LED de shift" },
	{ ITEM_RPM, 0, "Barre RPM", "" },
	{ ITEM_GEAR, 0, "Rapport + vitesse", "" },
	{ ITEM_BUTTON, PCL_TYPE_ACTION | PCL_TYPE_LABEL, "Bouton", "" },
	{ ITEM_STATUS, PCL_TYPE_INDICATOR | PCL_TYPE_LABEL, "Etat (voyant)", "" },
};
#define ITEM_TYPE_COUNT ((int)(sizeof(ITEM_TYPES) / sizeof(ITEM_TYPES[0])))

static const pcs_platform_t* s_pf;

/* GET_SETTINGS: one snapshot, taken at offset 0, served by chunks. */
static uint8_t s_out[PCL_SETTINGS_MAX_BYTES];
static size_t s_out_len;
static uint32_t s_out_crc;

/* PUT: reassembly buffer. */
static uint8_t s_in[PCL_SETTINGS_MAX_BYTES];
static size_t s_in_total, s_in_got;
static uint32_t s_in_crc;
static bool s_in_open;

static dash_settings_t s_tmp, s_tmp2; /* too big for the UART task stack */

void pcs_init(const pcs_platform_t* platform) {
	s_pf = platform;
	s_in_open = false;
	s_out_len = 0;
}

void pcs_to_wire(const dash_settings_t* s, pcl_settings_t* w) {
	memset(w, 0, sizeof(*w));
	w->version = PCL_SETTINGS_VERSION;
	for (int p = 0; p < USER_PAGES; p++) {
		const layout_t* l = &s->pages[p];
		w->pages[p].count = l->count > LAYOUT_MAX ? LAYOUT_MAX : l->count;
		for (int i = 0; i < w->pages[p].count; i++) {
			const layout_item_t* a = &l->items[i];
			pcl_item_t* b = &w->pages[p].items[i];
			b->type = a->type;
			b->x = a->x;
			b->y = a->y;
			b->w = a->w;
			b->h = a->h;
			b->led = a->led;
			b->id = a->id;
			b->alarm_lo = a->alarm_lo;
			b->alarm_hi = a->alarm_hi;
			memcpy(b->label, a->label, LAYOUT_LABEL_LEN);
			b->label[LAYOUT_LABEL_LEN - 1] = 0;
		}
		memcpy(w->page_name[p], s->page_name[p], PAGE_NAME_LEN);
		w->page_name[p][PAGE_NAME_LEN - 1] = 0;
	}
	for (int b = 0; b < BAR_SLOTS; b++) {
		w->bar[b] = s->bar[b];
		memcpy(w->bar_label[b], s->bar_label[b], LAYOUT_LABEL_LEN);
		w->bar_label[b][LAYOUT_LABEL_LEN - 1] = 0;
	}
	w->demo = s->demo ? 1 : 0;
	w->pressure_unit = s->pressure_unit;
	w->mixture_unit = s->mixture_unit;
	w->flat_style = s->flat_style;
	w->stoich = s->stoich;
}

void pcs_from_wire(const pcl_settings_t* w, const dash_settings_t* base, dash_settings_t* out) {
	if (out != base) {
		*out = *base;
	}
	out->version = SETTINGS_VERSION_CURRENT;
	for (int p = 0; p < USER_PAGES; p++) {
		layout_t* l = &out->pages[p];
		memset(l, 0, sizeof(*l));
		l->count = w->pages[p].count > LAYOUT_MAX ? LAYOUT_MAX : w->pages[p].count;
		for (int i = 0; i < l->count; i++) {
			const pcl_item_t* a = &w->pages[p].items[i];
			layout_item_t* b = &l->items[i];
			b->type = a->type;
			b->x = a->x;
			b->y = a->y;
			b->w = a->w;
			b->h = a->h;
			b->led = a->led;
			b->id = a->id;
			b->alarm_lo = a->alarm_lo;
			b->alarm_hi = a->alarm_hi;
			memcpy(b->label, a->label, LAYOUT_LABEL_LEN);
			b->label[LAYOUT_LABEL_LEN - 1] = 0;
		}
		layout_sanitize(l);
		memcpy(out->page_name[p], w->page_name[p], PAGE_NAME_LEN);
		out->page_name[p][PAGE_NAME_LEN - 1] = 0;
	}
	for (int b = 0; b < BAR_SLOTS; b++) {
		out->bar[b] = action_get(w->bar[b]) ? w->bar[b] : ACTION_NONE;
		memcpy(out->bar_label[b], w->bar_label[b], LAYOUT_LABEL_LEN);
		out->bar_label[b][LAYOUT_LABEL_LEN - 1] = 0;
	}
	out->demo = w->demo != 0;
	out->pressure_unit = w->pressure_unit <= PRESSURE_PSI ? w->pressure_unit : PRESSURE_KPA;
	out->mixture_unit = w->mixture_unit <= MIXTURE_AFR ? w->mixture_unit : MIXTURE_LAMBDA;
	out->stoich = (isfinite(w->stoich) && w->stoich > 1.0f && w->stoich < 30.0f) ? w->stoich : 14.7f;
	out->flat_style = w->flat_style <= STYLE_LAST ? w->flat_style : STYLE_RELIEF;
}

static void reply_status(pcl_packet_t* rep, pcl_status_t st, pcl_writer_t* w) {
	pcl_w_init(w, rep->payload, PCL_MAX_PAYLOAD);
	pcl_w_u8(w, (uint8_t)st);
}

static void catalog_reply(pcl_reader_t* r, pcl_packet_t* rep, pcl_writer_t* w) {
	uint8_t kind = pcl_r_u8(r);
	uint16_t first = pcl_r_u16(r);
	int total = kind == PCL_CAT_CHANNELS ? CH_COUNT
	            : kind == PCL_CAT_ACTIONS ? action_count()
	            : kind == PCL_CAT_INDICATORS ? indicator_count()
	            : kind == PCL_CAT_ITEM_TYPES ? ITEM_TYPE_COUNT
	            : kind == PCL_CAT_STYLES ? STYLE_LAST + 1 : -1;
	if (!r->ok || total < 0) {
		reply_status(rep, PCL_ERR_BAD_ARG, w);
		return;
	}
	reply_status(rep, PCL_OK, w);
	pcl_w_u16(w, (uint16_t)total);
	size_t count_pos = w->pos;
	pcl_w_u8(w, 0);
	uint8_t n = 0;
	for (int i = first; i < total; i++) {
		pcl_entry_t e;
		memset(&e, 0, sizeof(e));
		if (kind == PCL_CAT_CHANNELS) {
			const channel_t* c = channel_base((uint8_t)i); /* stored units: kPa, lambda */
			e.id = (uint16_t)i;
			e.group = (uint8_t)c->cat;
			strncpy(e.name, T(c->name), sizeof(e.name) - 1);
			strncpy(e.extra, T(c->unit), sizeof(e.extra) - 1);
			e.min = c->min;
			e.max = c->max;
			e.alarm_lo = c->alarm_lo;
			e.alarm_hi = c->alarm_hi;
		} else if (kind == PCL_CAT_ACTIONS) {
			const action_t* a = action_at(i);
			e.id = a->id;
			e.group = (uint8_t)a->kind;
			strncpy(e.name, T(a->name), sizeof(e.name) - 1);
			strncpy(e.extra, a->group ? T(a->group) : "", sizeof(e.extra) - 1);
		} else if (kind == PCL_CAT_STYLES) {
			e.id = (uint16_t)i;
			strncpy(e.name, T(settings_style_name(i)), sizeof(e.name) - 1);
		} else if (kind == PCL_CAT_ITEM_TYPES) {
			uint8_t mw, mh;
			layout_min_size(ITEM_TYPES[i].type, &mw, &mh);
			e.id = ITEM_TYPES[i].type;
			e.group = ITEM_TYPES[i].flags;
			strncpy(e.name, T(ITEM_TYPES[i].name), sizeof(e.name) - 1);
			strncpy(e.extra, ITEM_TYPES[i].extra[0] ? T(ITEM_TYPES[i].extra) : "", sizeof(e.extra) - 1);
			e.min = mw;
			e.max = mh;
		} else {
			const indicator_t* d = indicator_at(i);
			e.id = d->id;
			strncpy(e.name, T(d->name), sizeof(e.name) - 1);
			strncpy(e.extra, d->group ? T(d->group) : "", sizeof(e.extra) - 1);
		}
		pcl_writer_t probe = *w;
		pcl_entry_encode(&probe, (pcl_catalog_t)kind, &e);
		if (!probe.ok) {
			break; /* page full: the PC asks again from first + n */
		}
		*w = probe;
		n++;
	}
	rep->payload[count_pos] = n;
}

bool pcs_handle(const pcl_packet_t* req, pcl_packet_t* rep, int* reboot_mode) {
	*reboot_mode = -1;
	if (req->cmd & PCL_CMD_REPLY) {
		return false; /* our own echo, or another dash */
	}
	pcl_reader_t r;
	pcl_r_init(&r, req->payload, req->len);
	pcl_writer_t w;
	rep->cmd = req->cmd | PCL_CMD_REPLY;
	rep->seq = req->seq;

	switch (req->cmd) {
	case PCL_CMD_HELLO: {
		pcl_hello_t h;
		memset(&h, 0, sizeof(h));
		h.proto = PCL_PROTO_VERSION;
		h.settings_version = PCL_SETTINGS_VERSION; /* the wire format this dash reads and writes */
		h.grid_cols = GRID_COLS;
		h.grid_rows = GRID_ROWS;
		h.layout_max = LAYOUT_MAX;
		h.label_len = LAYOUT_LABEL_LEN;
		h.user_pages = USER_PAGES;
		h.page_name_len = PAGE_NAME_LEN;
		h.bar_slots = BAR_SLOTS;
		h.lcd_w = s_pf->lcd_w;
		h.lcd_h = s_pf->lcd_h;
		strncpy(h.board, s_pf->board_id, sizeof(h.board) - 1);
		strncpy(h.fw_version, s_pf->fw_version, sizeof(h.fw_version) - 1);
		reply_status(rep, PCL_OK, &w);
		pcl_hello_encode(&w, &h);
		break;
	}
	case PCL_CMD_CATALOG:
		catalog_reply(&r, rep, &w);
		break;
	case PCL_CMD_GET_SETTINGS: {
		uint16_t off = pcl_r_u16(&r);
		if (!r.ok) {
			reply_status(rep, PCL_ERR_BAD_ARG, &w);
			break;
		}
		if (off == 0) {
			pcl_settings_t ws;
			s_pf->snapshot(&s_tmp);
			pcs_to_wire(&s_tmp, &ws);
			s_out_len = pcl_settings_encode(&ws, s_out, sizeof(s_out));
			s_out_crc = pcl_crc32(s_out, s_out_len);
		}
		if (s_out_len == 0 || off > s_out_len) {
			reply_status(rep, PCL_ERR_SEQUENCE, &w);
			break;
		}
		reply_status(rep, PCL_OK, &w);
		pcl_w_u16(&w, (uint16_t)s_out_len);
		pcl_w_u32(&w, s_out_crc);
		size_t n = s_out_len - off;
		size_t room = PCL_MAX_PAYLOAD - w.pos;
		pcl_w_bytes(&w, s_out + off, n < room ? n : room);
		break;
	}
	case PCL_CMD_PUT_BEGIN: {
		uint16_t total = pcl_r_u16(&r);
		uint32_t crc = pcl_r_u32(&r);
		if (!r.ok || total == 0 || total > sizeof(s_in)) {
			reply_status(rep, PCL_ERR_BAD_ARG, &w);
			break;
		}
		s_in_total = total;
		s_in_crc = crc;
		s_in_got = 0;
		s_in_open = true;
		reply_status(rep, PCL_OK, &w);
		break;
	}
	case PCL_CMD_PUT_DATA: {
		uint16_t off = pcl_r_u16(&r);
		size_t n = req->len >= 2 ? req->len - 2u : 0;
		if (!r.ok || !s_in_open || off != s_in_got || s_in_got + n > s_in_total) {
			reply_status(rep, PCL_ERR_SEQUENCE, &w);
			break;
		}
		pcl_r_bytes(&r, s_in + off, n);
		s_in_got += n;
		reply_status(rep, PCL_OK, &w);
		break;
	}
	case PCL_CMD_PUT_COMMIT: {
		pcl_settings_t ws;
		if (!s_in_open || s_in_got != s_in_total || pcl_crc32(s_in, s_in_total) != s_in_crc) {
			s_in_open = false;
			reply_status(rep, PCL_ERR_CRC, &w);
			break;
		}
		s_in_open = false;
		if (!pcl_settings_decode(s_in, s_in_total, &ws)) {
			reply_status(rep, PCL_ERR_INVALID, &w);
			break;
		}
		s_pf->snapshot(&s_tmp);
		pcs_from_wire(&ws, &s_tmp, &s_tmp2);
		settings_validate(&s_tmp2); /* unknown ids and option bytes back to safe values */
		reply_status(rep, s_pf->apply(&s_tmp2), &w);
		break;
	}
	case PCL_CMD_REBOOT: {
		uint8_t mode = pcl_r_u8(&r);
		if (!r.ok || mode > 1) {
			reply_status(rep, PCL_ERR_BAD_ARG, &w);
			break;
		}
		*reboot_mode = mode;
		reply_status(rep, PCL_OK, &w);
		break;
	}
	default:
		reply_status(rep, PCL_ERR_UNKNOWN_CMD, &w);
		break;
	}
	rep->len = (uint16_t)w.pos;
	return true;
}

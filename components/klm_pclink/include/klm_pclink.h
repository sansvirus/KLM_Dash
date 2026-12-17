/*
 * KLM PC link v1: configuration of the dash from a PC (KLM Studio) over the console UART.
 *
 * Pure C99, no ESP-IDF: the same file is compiled into the dash firmware and into KLM Studio, and
 * tested on the host (test/test_pclink.c). Any change here must be copied to KLM Studio
 * (third_party/klm_pclink) with PCL_PROTO_VERSION bumped if the wire format changes.
 *
 * Transport: UART0 (the USB-UART bridge also used for flashing), 115200 8N1, shared with the
 * ESP-IDF log. A frame is one text line so that log lines and frames never mix:
 *
 *     "@KLM:" base64(packet) "\n"
 *
 * packet (little endian):
 *     u8  proto    PCL_PROTO_VERSION
 *     u8  cmd      request command, or cmd | 0x80 in the reply
 *     u16 seq      echoed in the reply
 *     u16 len      payload length (<= PCL_MAX_PAYLOAD)
 *     u8  payload[len]   reply payload starts with a status byte (pcl_status_t)
 *     u32 crc32    IEEE CRC-32 of everything before it
 * Lines that do not start with "@KLM:" or fail the CRC are ignored by both sides.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PCL_PROTO_VERSION 1
#define PCL_PREFIX "@KLM:"
#define PCL_MAX_PAYLOAD 480
#define PCL_HEADER_LEN 6
#define PCL_MAX_PACKET (PCL_HEADER_LEN + PCL_MAX_PAYLOAD + 4)
/* prefix + base64 of the biggest packet + '\n' + NUL */
#define PCL_MAX_LINE (5 + ((PCL_MAX_PACKET + 2) / 3) * 4 + 2)

/* Limits of the settings model. Mirrors settings.h / layout.h (checked by static asserts there). */
#define PCL_GRID_COLS 6
#define PCL_GRID_ROWS 4
#define PCL_LAYOUT_MAX 16
#define PCL_LABEL_LEN 12
#define PCL_USER_PAGES 5
#define PCL_PAGE_NAME_LEN 10
#define PCL_BAR_SLOTS 6
/* Wire settings format. 7 adds the item option byte (pcl_item_t.led). The decoder also reads 6, and
 * the encoder writes the version set in pcl_settings_t.version, so a PC can talk to an older dash
 * (HELLO says which version it speaks) and old .klmdash files still load. */
#define PCL_SETTINGS_VERSION 7
#define PCL_SETTINGS_VERSION_MIN 6

typedef enum {
	PCL_CMD_HELLO = 0x01,        /* -> pcl_hello_t */
	PCL_CMD_CATALOG = 0x02,      /* u8 kind, u16 first index -> u16 total, u8 n, n entries */
	PCL_CMD_GET_SETTINGS = 0x03, /* u16 offset -> u16 total, u32 crc, bytes */
	PCL_CMD_PUT_BEGIN = 0x04,    /* u16 total, u32 crc */
	PCL_CMD_PUT_DATA = 0x05,     /* u16 offset, bytes (in order) */
	PCL_CMD_PUT_COMMIT = 0x06,   /* checks size + CRC, applies, saves to flash */
	PCL_CMD_REBOOT = 0x07,       /* u8 mode: 0 = app, 1 = ROM download mode (for flashing) */
	PCL_CMD_REPLY = 0x80,
} pcl_cmd_t;

typedef enum {
	PCL_OK = 0,
	PCL_ERR_UNKNOWN_CMD = 1,
	PCL_ERR_BAD_ARG = 2,
	PCL_ERR_SEQUENCE = 3, /* PUT_DATA out of order or without PUT_BEGIN */
	PCL_ERR_CRC = 4,      /* PUT_COMMIT: size or CRC mismatch */
	PCL_ERR_INVALID = 5,  /* PUT_COMMIT: settings do not decode */
	PCL_ERR_BUSY = 6,     /* the touch editor is open on the dash */
	PCL_ERR_FLASH = 7,    /* NVS write failed */
} pcl_status_t;

typedef enum {
	PCL_CAT_CHANNELS = 0,   /* values for ITEM_VALUE tiles */
	PCL_CAT_ACTIONS = 1,    /* buttons (tiles and bottom bar) */
	PCL_CAT_INDICATORS = 2, /* ITEM_STATUS tiles */
	PCL_CAT_ITEM_TYPES = 3, /* the kinds of grid items this dash can draw (PCL_TYPE_* flags) */
	PCL_CAT_STYLES = 4,     /* the visual styles (pcl_settings_t.flat_style): id = value, name; older dashes: BAD_ARG */
} pcl_catalog_t;

/*
 * PCL_CAT_ITEM_TYPES entries: id = item type, name = what to call it, group = PCL_TYPE_* flags,
 * extra = for PCL_TYPE_OPT_HIDE the thing hidden when the option byte is 1 (e.g. "LED de shift"),
 * min / max = smallest width / height in cells. A PC that knows nothing about a type can still
 * place, size and configure it from these. A dash older than this catalog answers BAD_ARG: the
 * PC then uses its own built-in list.
 */
enum {
	PCL_TYPE_CHANNEL = 0x01,    /* id = a PCL_CAT_CHANNELS entry */
	PCL_TYPE_ACTION = 0x02,     /* id = a PCL_CAT_ACTIONS entry */
	PCL_TYPE_INDICATOR = 0x04,  /* id = a PCL_CAT_INDICATORS entry */
	PCL_TYPE_ALARMS = 0x08,     /* alarm_lo / alarm_hi are used */
	PCL_TYPE_LABEL = 0x10,      /* custom text replaces the name */
	PCL_TYPE_OPT_LIGHT = 0x20,  /* option byte = an indicator shown as a dot in the corner, 0 = none */
	PCL_TYPE_OPT_HIDE = 0x40,   /* option byte 1 = hide `extra`, 0 = show it */
};

typedef struct {
	uint8_t proto;
	uint32_t settings_version;
	uint8_t grid_cols, grid_rows, layout_max, label_len, user_pages, page_name_len, bar_slots;
	uint16_t lcd_w, lcd_h;
	char board[24];      /* CI board name: "waveshare", "guition", "waveshare_p4", "waveshare_p4_rev1" */
	char fw_version[32]; /* esp_app_desc version */
} pcl_hello_t;

/* One catalog entry. Channels use group = category index, unit, and the range / default alarms. */
typedef struct {
	uint16_t id;
	uint8_t group;
	char name[24];
	char extra[24]; /* channel: unit; action / indicator: group name */
	float min, max, alarm_lo, alarm_hi; /* channels only (NAN = off) */
} pcl_entry_t;

typedef struct {
	uint8_t type, x, y, w, h;
	uint16_t id;
	float alarm_lo, alarm_hi;
	char label[PCL_LABEL_LEN];
	uint8_t led; /* option byte, meaning given by the type's PCL_TYPE_OPT_* flag (settings v7+, wire: after h).
	                Last member so that positional initializers written for v6 stay valid. */
} pcl_item_t;

typedef struct {
	uint8_t count;
	pcl_item_t items[PCL_LAYOUT_MAX];
} pcl_layout_t;

/* Wire copy of the dash settings (everything the user can change). */
typedef struct {
	uint32_t version;
	pcl_layout_t pages[PCL_USER_PAGES];
	char page_name[PCL_USER_PAGES][PCL_PAGE_NAME_LEN];
	uint16_t bar[PCL_BAR_SLOTS];
	char bar_label[PCL_BAR_SLOTS][PCL_LABEL_LEN];
	uint8_t demo, pressure_unit, mixture_unit, flat_style;
	float stoich;
} pcl_settings_t;

/* Worst case serialized size (all pages full). */
#define PCL_SETTINGS_MAX_BYTES                                                                 \
	(4 + PCL_USER_PAGES * (1 + PCL_LAYOUT_MAX * (5 + 1 + 2 + 4 + 4 + PCL_LABEL_LEN)) +             \
	 PCL_USER_PAGES * PCL_PAGE_NAME_LEN + PCL_BAR_SLOTS * (2 + PCL_LABEL_LEN) + 4 + 4)

typedef struct {
	uint8_t cmd;
	uint16_t seq;
	uint16_t len;
	uint8_t payload[PCL_MAX_PAYLOAD];
} pcl_packet_t;

uint32_t pcl_crc32(const uint8_t* data, size_t n);

/* Packet <-> text line. pcl_encode_line writes a NUL-terminated line ending in '\n' and returns its
 * length (0 if it does not fit). pcl_decode_line accepts the line with or without "\r\n" and
 * returns false for a non-frame line, bad base64, bad length or bad CRC. */
size_t pcl_encode_line(const pcl_packet_t* p, char* out, size_t cap);
bool pcl_decode_line(const char* line, pcl_packet_t* p);

/* Payload writer / reader with bounds checks: once `ok` is false every call is a no-op. */
typedef struct {
	uint8_t* buf;
	size_t cap, pos;
	bool ok;
} pcl_writer_t;

typedef struct {
	const uint8_t* buf;
	size_t len, pos;
	bool ok;
} pcl_reader_t;

void pcl_w_init(pcl_writer_t* w, uint8_t* buf, size_t cap);
void pcl_w_u8(pcl_writer_t* w, uint8_t v);
void pcl_w_u16(pcl_writer_t* w, uint16_t v);
void pcl_w_u32(pcl_writer_t* w, uint32_t v);
void pcl_w_f32(pcl_writer_t* w, float v);
void pcl_w_bytes(pcl_writer_t* w, const void* data, size_t n);
void pcl_w_fixstr(pcl_writer_t* w, const char* s, size_t n); /* exactly n bytes, NUL padded */
void pcl_w_str(pcl_writer_t* w, const char* s);              /* u8 length + bytes (<= 255) */

void pcl_r_init(pcl_reader_t* r, const uint8_t* buf, size_t len);
uint8_t pcl_r_u8(pcl_reader_t* r);
uint16_t pcl_r_u16(pcl_reader_t* r);
uint32_t pcl_r_u32(pcl_reader_t* r);
float pcl_r_f32(pcl_reader_t* r);
void pcl_r_bytes(pcl_reader_t* r, void* out, size_t n);
void pcl_r_fixstr(pcl_reader_t* r, char* out, size_t n); /* always NUL-terminates out[n-1] */
void pcl_r_str(pcl_reader_t* r, char* out, size_t cap);  /* truncates, always NUL-terminates */

/* Settings <-> bytes. pcl_settings_encode writes s->version (PCL_SETTINGS_VERSION_MIN ..
 * PCL_SETTINGS_VERSION, else 0 bytes); a v6 blob carries no option bytes. pcl_settings_decode
 * accepts the same range (v6: option bytes read 0) and rejects a page count over the limit and
 * trailing bytes; geometry is checked later by layout_sanitize() on the dash. */
size_t pcl_settings_encode(const pcl_settings_t* s, uint8_t* out, size_t cap);
bool pcl_settings_decode(const uint8_t* in, size_t len, pcl_settings_t* s);

void pcl_hello_encode(pcl_writer_t* w, const pcl_hello_t* h);
bool pcl_hello_decode(pcl_reader_t* r, pcl_hello_t* h);
void pcl_entry_encode(pcl_writer_t* w, pcl_catalog_t kind, const pcl_entry_t* e);
bool pcl_entry_decode(pcl_reader_t* r, pcl_catalog_t kind, pcl_entry_t* e);

#ifdef __cplusplus
}
#endif

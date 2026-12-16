#pragma once
/*
 * KLM wireless gateway radio format (format 2), dash side, pure C (tested on the PC).
 *
 * Source: specs/klm_dash_wireless_gateway_v1.md (v2 draft, 2026-12-06), section 3 and 4:
 *   [0] magic 0x4B  [1] format version 2
 *   [2] bit 0 = sender role (0 ECU, 1 dash), bits 1..7 = routing configuration fingerprint
 *   [3] number of frames (0 = keepalive)  [4..5] sequence number u16
 *   per frame: u16 header (bits 0..10 ID, bits 11..14 DLC, bit 15 = 0), then DLC data bytes
 *   250 bytes at most, 24 frames of 8 bytes.
 * Receive rules: same role on both sides, an old or repeated sequence, a bad format: rejected;
 * after 8 rejects in a row the sequence resynchronises. Link lost after 300 ms without a packet
 * (sequence reset). Send: frames grouped over 10 ms, urgent ones at once, keepalive every 100 ms.
 *
 * NOT CONFIRMED against the gateway firmware source (not reachable when this was written):
 * the byte order of the u16 fields. Little endian is assumed (RADIO_LE below); check it
 * against the gateway before trusting a bench result.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RADIO_MAGIC 0x4B
#define RADIO_VERSION 2
#define RADIO_MAX_LEN 250
#define RADIO_HDR_LEN 6
#define RADIO_MAX_FRAMES 24
#define RADIO_ROLE_ECU 0
#define RADIO_ROLE_DASH 1
#define RADIO_LINK_LOST_MS 300
#define RADIO_KEEPALIVE_MS 100
#define RADIO_WINDOW_MS 10
#define RADIO_RESYNC_REJECTS 8
#define RADIO_TX_QUEUE 64

typedef struct {
	uint16_t id; /* 11 bits */
	uint8_t dlc; /* 0..8 */
	uint8_t data[8];
} radio_frame_t;

typedef struct {
	uint8_t role;
	uint8_t fingerprint;
	uint8_t count;
	uint16_t seq;
} radio_hdr_t;

/* Packet with frames f[0..n-1] into out; returns its length, 0 if it does not fit. */
size_t radio_build(uint8_t* out, size_t cap, uint8_t role, uint8_t fingerprint, uint16_t seq,
	const radio_frame_t* f, int n);

/* Header and frames of a packet; returns the number of frames (0 = keepalive) or -1 if invalid. */
int radio_parse(const uint8_t* in, size_t len, radio_hdr_t* h, radio_frame_t* f, int max);

/* ---- receive side: sequence, link, quality ---- */
typedef struct {
	bool have_seq;
	uint16_t last_seq;
	uint8_t rejects_in_row;
	bool link;
	uint32_t last_rx_ms;
	int8_t rssi;
	uint8_t peer_fingerprint;
	uint32_t packets;   /* accepted */
	uint32_t lost;      /* sequence gaps */
	uint32_t rejected;  /* bad format, wrong role, old or repeated */
	/* quality over the last second: accepted vs accepted + lost */
	uint32_t win_start_ms;
	uint16_t win_ok, win_lost;
	uint8_t quality_pct; /* of the last complete second, 0xFF = no link yet */
} radio_rx_t;

void radio_rx_init(radio_rx_t* r);
/*
 * One packet from the peer (the ESP-NOW layer already checked the MAC and the encryption).
 * Returns the number of frames to hand to the decoder (written to f), 0 for a keepalive or a
 * rejected packet.
 */
int radio_rx_packet(radio_rx_t* r, const uint8_t* in, size_t len, int8_t rssi, uint32_t now_ms,
	radio_frame_t* f, int max);
/* Ages the link: false (and sequence reset) after RADIO_LINK_LOST_MS without a packet. */
bool radio_rx_link_ok(radio_rx_t* r, uint32_t now_ms);

/* ---- send side: grouping window, urgent frames, keepalive ---- */
typedef struct {
	radio_frame_t q[RADIO_TX_QUEUE];
	int head, count;
	bool urgent;
	uint32_t first_ms;  /* when the oldest queued frame arrived */
	uint32_t last_send_ms;
	bool sent_once;
	uint16_t seq;
	uint32_t dropped;   /* oldest frames thrown away, queue full */
} radio_tx_t;

void radio_tx_init(radio_tx_t* t);
void radio_tx_push(radio_tx_t* t, uint16_t id, const uint8_t* data, uint8_t dlc, bool urgent, uint32_t now_ms);
/* A packet to send now (dash role), or 0: urgent frame queued, window elapsed, or keepalive due. */
size_t radio_tx_poll(radio_tx_t* t, uint32_t now_ms, uint8_t* out, size_t cap);

/* ---- dash-side radio configuration (stored in NVS by the firmware) ---- */
#define RADIO_CFG_VERSION 1
typedef struct {
	uint8_t version;     /* RADIO_CFG_VERSION */
	uint8_t source;      /* 0 = CAN wire, 1 = radio */
	uint8_t channel;     /* 1..13 */
	uint8_t have_keys;   /* pmk + lmk set */
	uint8_t peer[6];     /* MAC of the ECU-side gateway, all zero = not set */
	uint8_t pmk[16];
	uint8_t lmk[16];
} radio_cfg_t;

void radio_cfg_default(radio_cfg_t* c);
/* Ready to start the radio: source radio, a peer, the keys, a valid channel. */
bool radio_cfg_complete(const radio_cfg_t* c);
/*
 * "source=radio channel=6 peer=AA:BB:CC:DD:EE:FF pmk=<32 hex> lmk=<32 hex>", any subset, any
 * order, all or nothing: on error c is unchanged and err holds the reason. pmk and lmk go together.
 */
bool radio_cfg_set(radio_cfg_t* c, const char* args, char* err, size_t err_cap);

#ifdef __cplusplus
}
#endif

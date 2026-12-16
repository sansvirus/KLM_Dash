/*
 * KLM Dash phone app: the browser simulator (real main/ui.c, see tools/websim/websim.c) fed with
 * live data from the ECU-side KLM gateway over Bluetooth LE.
 *
 * The page (index.html) receives the gateway's notifications (radio packet format 2, one packet
 * each), copies one into app_in() and calls app_rx(len). Frames go to dash_state_on_frame(), the
 * same decoder as the CAN wire and the C6 radio. Commands (cruise, launch...) leave only if the
 * gateway allows it (ble_write=1) and the user ticked it in the page: app_tx_poll() then returns
 * a packet for the command characteristic.
 */
#include "../websim/websim.c"

#include "radio_format.h"

#define PHONE_COMMAND_PERIOD_MS 50 /* same rate as main/can_link.c */

static radio_rx_t s_rrx;
static radio_tx_t s_rtx;
static uint8_t s_in[RADIO_MAX_LEN];
static uint8_t s_out[RADIO_MAX_LEN];
static radio_frame_t s_frames[RADIO_MAX_FRAMES];
static uint32_t s_base = KLM_DEFAULT_BASE_ID;
static int s_live, s_write;
static uint32_t s_next_cmd;

__attribute__((export_name("app_in"))) uint8_t* app_in(void) { return s_in; }
__attribute__((export_name("app_out"))) uint8_t* app_out(void) { return s_out; }

/* Live data (1) or the animated demo (0). Call after sim_start(). */
__attribute__((export_name("app_live"))) void app_live(int on) {
	s_live = on;
	settings()->demo = !on;
	dash_state_set_demo(!on);
	radio_rx_init(&s_rrx);
	radio_tx_init(&s_rtx);
}

/* KLM Dash base ID, from the gateway's info characteristic (klm_base). */
__attribute__((export_name("app_set_base"))) void app_set_base(int base) {
	if (base > 0 && base <= 0x7E0) s_base = (uint32_t)base;
}

/* Commands to the ECU: only when the gateway says write=true and the user allowed it. */
__attribute__((export_name("app_set_write"))) void app_set_write(int on) {
	s_write = on;
	radio_tx_init(&s_rtx);
}

/* One notification from the gateway in app_in(). Returns frames decoded, 0 if rejected/keepalive. */
__attribute__((export_name("app_rx"))) int app_rx(int len, int rssi) {
	if (!s_live || len <= 0 || len > RADIO_MAX_LEN) return 0;
	const uint32_t now = dash_now_ms();
	const int n = radio_rx_packet(&s_rrx, s_in, (size_t)len, (int8_t)rssi, now, s_frames, RADIO_MAX_FRAMES);
	for (int i = 0; i < n; i++) {
		dash_state_on_frame(s_base, s_frames[i].id, s_frames[i].data, s_frames[i].dlc, now);
	}
	return n;
}

/* Link state for the page: 1 = packets within 300 ms. */
__attribute__((export_name("app_link"))) int app_link(void) { return radio_rx_link_ok(&s_rrx, dash_now_ms()); }
__attribute__((export_name("app_quality"))) int app_quality(void) { return s_rrx.quality_pct; }
__attribute__((export_name("app_packets"))) int app_packets(void) { return (int)s_rrx.packets; }
__attribute__((export_name("app_lost"))) int app_lost(void) { return (int)s_rrx.lost; }
__attribute__((export_name("app_rejected"))) int app_rejected(void) { return (int)s_rrx.rejected; }

/* Packet to write to the command characteristic now (length in bytes), or 0. */
__attribute__((export_name("app_tx_poll"))) int app_tx_poll(void) {
	if (!s_live || !s_write || dash_state_protocol() == ECU_PROTO_SPEEDUINO) return 0;
	const uint32_t now = dash_now_ms();
	if ((int32_t)(now - s_next_cmd) >= 0) {
		s_next_cmd = now + PHONE_COMMAND_PERIOD_MS;
		uint8_t data[8] = {0};
		klm_command_t* cmd = dash_state_command(now);
		const uint32_t id = klm_encode_command(cmd, s_base, data);
		dash_state_on_tx(true);
		radio_tx_push(&s_rtx, (uint16_t)id, data, 8, true, now); /* B+0x10 is urgent for the gateway */
	}
	return (int)radio_tx_poll(&s_rtx, now, s_out, sizeof(s_out));
}

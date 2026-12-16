#pragma once
/*
 * Wireless link to the ECU through the KLM wireless gateway (ESP-NOW), using the ESP32-C6
 * co-processor of the Waveshare ESP32-P4 board (c6_radio firmware). P4 boards only; on the other
 * boards every function is a stub (radio_link_present() == false).
 *
 * The radio carries the same CAN frames as the wire: received frames go to dash_state_on_frame(),
 * the command frame goes out by radio instead of TWAI when the source is "radio".
 * Configured from the console (klr commands, see radio_link_console()), stored in NVS "klm_radio".
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
	bool present;      /* built for a board with the C6 */
	bool source_radio; /* configured source: radio instead of the CAN wire */
	bool c6_ok;        /* the C6 answered with the KLM radio firmware */
	bool started;      /* ESP-NOW running on the C6 with peer and keys */
	bool link;         /* gateway packets within 300 ms */
	int8_t rssi;
	uint8_t quality;   /* % over the last second, 0xFF = no link */
	uint32_t packets, lost, rejected, tx_fail;
	bool cfg_mismatch; /* the gateway's routing fingerprint changed since the link came up */
	int32_t last_err;
	uint8_t c6_mac[6];
} radio_snapshot_t;

/* Starts the radio task if the stored source is "radio" (needs the C6 firmware). */
esp_err_t radio_link_start(uint32_t base_id);
bool radio_link_present(void);
/* True when commands must go by radio (source radio, ESP-NOW up). */
bool radio_link_active(void);
/* Queues one frame for the ECU side; urgent frames leave at once, the others within 10 ms. */
void radio_link_send(uint16_t id, const uint8_t* data, uint8_t dlc, bool urgent);
void radio_link_snapshot(radio_snapshot_t* out);
/*
 * Console line "klr ..." (one line in, one "KLR {json}" line out, like the gateway's "kls"):
 *   klr info
 *   klr set source=radio|can channel=1..13 peer=AA:BB:CC:DD:EE:FF pmk=<32 hex> lmk=<32 hex>
 *   klr reboot
 * Returns false if the line is not a klr command. Keys are never sent back.
 */
bool radio_link_console(const char* line, char* out, size_t cap, bool* reboot);

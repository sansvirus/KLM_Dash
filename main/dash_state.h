/*
 * State shared between the CAN task and the UI. All access goes through these functions,
 * which take one mutex; the UI works on snapshots.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "klm_protocol.h"

#define DASH_ECU_TIMEOUT_MS 300
#define DASH_PULSE_MS 150

typedef struct {
	klm_ecu_state_t ecu;
	bool ecu_link_ok;     /* fast frame within DASH_ECU_TIMEOUT_MS */
	uint16_t buttons;     /* what we are sending right now */
	uint8_t tc_preset;    /* 0 = none, 1..4 */
	bool bus_off;
	bool demo;
	uint32_t tx_count;
	uint32_t tx_errors;
} dash_snapshot_t;

void dash_state_init(void);

/* CAN task side */
void dash_state_on_frame(uint32_t base_id, uint32_t id, const uint8_t* data, uint8_t dlc, uint32_t now_ms);
/* Returns the command to send now: latched bits + live pulses + held bits. */
klm_command_t* dash_state_command(uint32_t now_ms);
void dash_state_on_tx(bool ok);
void dash_state_set_bus_off(bool bus_off);

/* UI side */
void dash_state_snapshot(dash_snapshot_t* out, uint32_t now_ms);
void dash_state_set_latched(uint8_t bit, bool on);   /* toggles: launch, ALS, TC, map 2 */
bool dash_state_get_latched(uint8_t bit);
void dash_state_set_held(uint8_t bit, bool on);      /* hold-to-activate: pit limiter */
void dash_state_pulse(uint8_t bit, uint32_t now_ms); /* momentary: cruise buttons */
void dash_state_set_tc_preset(uint8_t preset);
/* v1.1: queue one ECU button-box command (ts_buttonbox_e); sent one per command frame. */
void dash_state_bbox(uint16_t cmd);

/* Demo mode: the snapshot carries synthetic, animated ECU data instead of CAN data. */
void dash_state_set_demo(bool on);
/* ECU_PROTO_* (settings.h). Changing it clears the received state. */
void dash_state_set_protocol(uint8_t proto);
uint8_t dash_state_protocol(void);

/* EPIC CAN (ECU_PROTO_EPIC): read requests due now (can_link sends them), ECU id, and DIAG figures. */
int dash_state_epic_requests(uint32_t now_ms, uint32_t* ids, uint8_t (*data)[8], int max);
void dash_state_set_epic_id(uint8_t ecu_id);
typedef struct {
	uint8_t ecu_id;
	uint32_t requests, answers;
	int answered, total;
	const char* missing[4]; /* names that never answered, NULL-terminated */
} epic_info_t;
void dash_state_epic_info(epic_info_t* out);
bool dash_state_get_demo(void);

uint32_t dash_now_ms(void);

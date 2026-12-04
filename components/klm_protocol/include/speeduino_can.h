#pragma once
/*
 * Speeduino ECU, read-only, over CAN with no change to Speeduino: its "Haltech" CAN broadcast
 * (TunerStudio: CANBroadcastProtocol = Haltech, 500 kbit/s, Teensy 3.5 / 4.1 and STM32 boards).
 *
 * Source: speeduino/speeduino comms_CAN.cpp DashMessage() and comms_CAN.h, commit b186186
 * (2026-12-04). Big endian. Fixed IDs 0x360..0x3E0, no base offset.
 *   0x360 50 Hz  RPM, MAP kPa x10, TPS % x10
 *   0x361 50 Hz  fuel / oil pressure kPa x10 ABSOLUTE (gauge + 101.3), fuel load x10
 *   0x362 50 Hz  injector duty %, advance deg x10 (signed)
 *   0x364 50 Hz  pulse widths (not shown)
 *   0x368 20 Hz  lambda 1, lambda 2 x1000 (0 = no sensor)
 *   0x369        ignored: Speeduino sends it with no content of its own (no case in DashMessage)
 *   0x370 20 Hz  speed km/h x10, gear, VVT angles
 *   0x372 10 Hz  battery V x10, boost target kPa x10, baro kPa x10
 *   0x3E0 10 Hz  coolant, intake air, fuel temperature in K x10 (oil temperature sent as 0)
 * Values land in the same klm_ecu_state_t fields and frame slots (last_rx_ms / seen) as the KLM
 * protocol, so the link check and every tile work unchanged. Nothing is ever sent to Speeduino.
 */
#include <stdbool.h>
#include <stdint.h>

#include "klm_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SPD_DATA1 0x360
#define SPD_DATA2 0x361
#define SPD_DATA3 0x362
#define SPD_PW 0x364
#define SPD_LAMBDA 0x368
#define SPD_TRIGGER 0x369
#define SPD_VSS 0x370
#define SPD_DATA4 0x372
#define SPD_DATA5 0x3E0

/* Decodes one Speeduino frame into s. Returns true if the frame was used. */
bool spd_decode(klm_ecu_state_t* s, uint32_t id, const uint8_t* data, uint8_t dlc, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

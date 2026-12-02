/*
 * Table service glue: one klm_tune_t client shared by the CAN task and the UI, behind a mutex.
 * In demo mode the client talks to the built-in ECU simulator (klm_tune_sim) instead of the bus.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "klm_protocol.h"
#include "klm_tune.h"

void tune_link_init(uint32_t base_id);

/* CAN task: a frame from base+KLM_TUNE_REPLY. */
void tune_link_on_reply(const uint8_t* data, uint8_t dlc);
/* CAN task, every 10 ms: send / retry / demo simulation. */
void tune_link_tick(uint32_t now_ms);

/* UI: hold the lock while reading or changing the client, keep it short. */
klm_tune_t* tune_link_lock(void);
void tune_link_unlock(void);

/* UI (lock held): starts a full read of `table` once, unless it is loaded or loading. */
void tune_link_ensure(klm_tune_t* c, uint8_t table);

/*
 * Demo (called with the dash_state lock held, from the snapshot): fills the B+0x0D fields of the
 * synthetic ECU state from the simulator. Does not take the tune lock for long.
 */
void tune_link_demo_status(klm_ecu_state_t* e);

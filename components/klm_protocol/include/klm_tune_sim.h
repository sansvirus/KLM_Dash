/*
 * Simulated ECU side of the v1.1 table service (klm_dash.md section 7), written from the spec.
 * Used by the host tests and by the dash's demo mode, so table editing can be tried with no ECU.
 * Same limits as the firmware: VE 0..65000, ignition -9000..9000, max step 1000 / 500 per write,
 * LTFT read only, LTFT apply/reset only when stopped 10 s.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "klm_tune.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KLM_SIM_DIM 16

typedef struct {
	uint32_t base_id;
	uint16_t ve[KLM_SIM_DIM][KLM_SIM_DIM];
	int16_t ign[KLM_SIM_DIM][KLM_SIM_DIM];
	int16_t ltft[KLM_SIM_DIM][KLM_SIM_DIM];
	uint16_t rpm_bins[KLM_SIM_DIM];
	uint16_t load_bins[KLM_SIM_DIM];
	uint8_t access;   /* 0 full, 1 read only, 2 off */
	bool link_ok;
	bool stopped_10s;
	bool ltft_learn;
	bool ltft_correct;
	bool burn_pending;
	uint32_t writes;
} klm_sim_t;

void klm_sim_init(klm_sim_t* s, uint32_t base_id);

/* Handles one request frame; writes up to max reply frames (8 bytes each) and returns how many. */
int klm_sim_handle(klm_sim_t* s, uint32_t id, const uint8_t req[8], uint8_t out[][8], int max);

/* One B+0x0D status frame for the given live loads; returns its ID. */
uint32_t klm_sim_status(const klm_sim_t* s, float ve_load, float ign_load, uint8_t out[8]);

/* Fake learning for the demo: nudges the LTFT cell nearest to (rpm, load). */
void klm_sim_learn(klm_sim_t* s, float rpm, float load, float error_pct);

#ifdef __cplusplus
}
#endif

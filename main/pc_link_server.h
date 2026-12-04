/*
 * Dash side of the KLM PC link (components/klm_pclink): answers KLM Studio requests.
 * Pure C, no ESP-IDF: tested on the host (test/test_pclink.c). The UART task is pc_link.c.
 */
#pragma once

#include <stdbool.h>

#include "klm_pclink.h"
#include "settings.h"

typedef struct {
	/* Copies the live settings (taking whatever lock the UI needs). */
	void (*snapshot)(dash_settings_t* out);
	/* Replaces the live settings, saves them and redraws. Returns PCL_OK, PCL_ERR_BUSY (touch
	 * editor open) or PCL_ERR_FLASH. */
	pcl_status_t (*apply)(const dash_settings_t* s);
	/* 0 = restart the app, 1 = restart into the ROM download mode. Called after the reply. */
	void (*reboot)(int mode);
	const char* board_id;
	const char* fw_version;
	uint16_t lcd_w, lcd_h;
} pcs_platform_t;

void pcs_init(const pcs_platform_t* platform);

/* Handles one request; fills `reply` and returns true when a reply must be sent. Sets
 * *reboot_mode (-1 = none) when the platform reboot must run after the reply is on the wire. */
bool pcs_handle(const pcl_packet_t* req, pcl_packet_t* reply, int* reboot_mode);

/* dash_settings_t <-> wire copy. pcs_from_wire keeps the fields the PC does not send (spare)
 * from `base` and runs layout_sanitize() on every page. */
void pcs_to_wire(const dash_settings_t* s, pcl_settings_t* w);
void pcs_from_wire(const pcl_settings_t* w, const dash_settings_t* base, dash_settings_t* out);

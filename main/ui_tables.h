#pragma once

#include <stdint.h>

#include "dash_state.h"
#include "lvgl.h"

/* Builds the TABLES page into `page` (800 x page_h). */
void ui_tables_create(lv_obj_t* page, int page_h);

/* 10 Hz while the page is shown. */
void ui_tables_update(const dash_snapshot_t* snap, uint32_t now_ms);

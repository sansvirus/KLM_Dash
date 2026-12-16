/*
 * COURSE page layout: items snapped on a GRID_COLS x GRID_ROWS grid. Pure C (no LVGL), stored in
 * NVS as part of dash_settings_t, tested on the host (test/test_layout.c).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define GRID_COLS 6
#define GRID_ROWS 4
#define LAYOUT_MAX 16
#define LAYOUT_LABEL_LEN 12 /* 11 characters + NUL */

typedef enum {
	ITEM_VALUE = 1,  /* a channel (channels.h) with alarms */
	ITEM_RPM = 2,    /* rev counter bar */
	ITEM_GEAR = 3,   /* gear + speed */
	ITEM_BUTTON = 4, /* an action (actions.h) */
	ITEM_STATUS = 5, /* an on/off indicator (actions.h, indicator_t) */
	ITEM_DIAL = 6,   /* round needle gauge of a channel, with alarm zones (alarm_lo / alarm_hi) */
	ITEM_TACH = 7,   /* round rev counter with speed and gear in the middle */
} item_type_t;
#define ITEM_TYPE_LAST ITEM_TACH
#define TACH_NO_LEDS 1 /* layout_item_t.led of an ITEM_TACH: no shift lights above the dial */

typedef struct {
	uint8_t type;   /* item_type_t */
	uint8_t x, y;   /* top-left cell */
	uint8_t w, h;   /* size in cells */
	uint8_t led;    /* VALUE: indicator id shown as a dot in the corner (actions.h), 0 = none.
	                   TACH: TACH_NO_LEDS hides the 10 shift lights above the dial, 0 = shown.
	                   Was a spare byte: older layouts read 0 (VALUE: no dot, TACH: lights shown) */
	uint16_t id;    /* channel id (VALUE, DIAL), action id (BUTTON) or indicator id (STATUS) */
	float alarm_lo; /* VALUE: NAN = off */
	float alarm_hi;
	char label[LAYOUT_LABEL_LEN]; /* custom text, "" = the channel / action name */
} layout_item_t;

typedef struct {
	uint8_t count;
	layout_item_t items[LAYOUT_MAX];
} layout_t;

/* Smallest allowed size for a type (the rev counter needs 2 columns to be readable). */
void layout_min_size(uint8_t type, uint8_t* w, uint8_t* h);

/* True if the rectangle is inside the grid and touches no item other than `skip` (-1 = none). */
bool layout_fits(const layout_t* l, int skip, int x, int y, int w, int h);

/* Moves / resizes item i if the result fits; returns false and changes nothing otherwise. */
bool layout_move(layout_t* l, int i, int x, int y);
/* Index of the item covering cell (x, y), or -1. */
int layout_item_at(const layout_t* l, int x, int y);
/* Items i and j trade places (top-left corners), each keeping its size; false if either no longer fits. */
bool layout_swap(layout_t* l, int i, int j);
/* Drag and drop: move item i to (x, y); dropped on another item, the two trade places instead. */
bool layout_move_or_swap(layout_t* l, int i, int x, int y);
bool layout_resize(layout_t* l, int i, int w, int h);

/* First free spot (row by row) for a w x h item. */
bool layout_find_free(const layout_t* l, int w, int h, int* x, int* y);

/* Places `item` at a free spot of its size (shrinking to its minimum if needed); index or -1. */
int layout_add(layout_t* l, layout_item_t item);
void layout_remove(layout_t* l, int i);

/* Drops items with a bad type, size or position, or overlapping an earlier item. */
void layout_sanitize(layout_t* l);

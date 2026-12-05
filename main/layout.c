#include "layout.h"

#include <string.h>

void layout_min_size(uint8_t type, uint8_t* w, uint8_t* h) {
	*w = (type == ITEM_RPM || type == ITEM_TACH) ? 2 : 1;
	*h = type == ITEM_TACH ? 2 : 1; /* a round rev counter needs room for its dial */
}

static bool overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
	return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

bool layout_fits(const layout_t* l, int skip, int x, int y, int w, int h) {
	if (x < 0 || y < 0 || w < 1 || h < 1 || x + w > GRID_COLS || y + h > GRID_ROWS) {
		return false;
	}
	for (int i = 0; i < l->count; i++) {
		if (i == skip) {
			continue;
		}
		const layout_item_t* o = &l->items[i];
		if (overlap(x, y, w, h, o->x, o->y, o->w, o->h)) {
			return false;
		}
	}
	return true;
}

bool layout_move(layout_t* l, int i, int x, int y) {
	if (i < 0 || i >= l->count) {
		return false;
	}
	layout_item_t* it = &l->items[i];
	if (!layout_fits(l, i, x, y, it->w, it->h)) {
		return false;
	}
	it->x = (uint8_t)x;
	it->y = (uint8_t)y;
	return true;
}

bool layout_resize(layout_t* l, int i, int w, int h) {
	if (i < 0 || i >= l->count) {
		return false;
	}
	layout_item_t* it = &l->items[i];
	uint8_t mw, mh;
	layout_min_size(it->type, &mw, &mh);
	if (w < mw || h < mh || !layout_fits(l, i, it->x, it->y, w, h)) {
		return false;
	}
	it->w = (uint8_t)w;
	it->h = (uint8_t)h;
	return true;
}

bool layout_find_free(const layout_t* l, int w, int h, int* x, int* y) {
	for (int yy = 0; yy + h <= GRID_ROWS; yy++) {
		for (int xx = 0; xx + w <= GRID_COLS; xx++) {
			if (layout_fits(l, -1, xx, yy, w, h)) {
				*x = xx;
				*y = yy;
				return true;
			}
		}
	}
	return false;
}

int layout_add(layout_t* l, layout_item_t item) {
	if (l->count >= LAYOUT_MAX) {
		return -1;
	}
	int x, y;
	if (!layout_find_free(l, item.w, item.h, &x, &y)) {
		layout_min_size(item.type, &item.w, &item.h);
		if (!layout_find_free(l, item.w, item.h, &x, &y)) {
			return -1;
		}
	}
	item.x = (uint8_t)x;
	item.y = (uint8_t)y;
	l->items[l->count] = item;
	return l->count++;
}

void layout_remove(layout_t* l, int i) {
	if (i < 0 || i >= l->count) {
		return;
	}
	memmove(&l->items[i], &l->items[i + 1], (size_t)(l->count - i - 1) * sizeof(layout_item_t));
	l->count--;
}

void layout_sanitize(layout_t* l) {
	if (l->count > LAYOUT_MAX) {
		l->count = LAYOUT_MAX;
	}
	layout_t out;
	memset(&out, 0, sizeof(out));
	for (int i = 0; i < l->count; i++) {
		const layout_item_t* it = &l->items[i];
		uint8_t mw, mh;
		if (it->type < ITEM_VALUE || it->type > ITEM_TYPE_LAST) {
			continue;
		}
		layout_min_size(it->type, &mw, &mh);
		if (it->w < mw || it->h < mh || !layout_fits(&out, -1, it->x, it->y, it->w, it->h)) {
			continue;
		}
		out.items[out.count++] = *it;
	}
	*l = out;
}

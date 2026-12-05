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

/* Same as layout_fits(), ignoring two items (the pair being swapped). */
static bool fits_without(const layout_t* l, int a, int b, int x, int y, int w, int h) {
	if (x < 0 || y < 0 || x + w > GRID_COLS || y + h > GRID_ROWS) {
		return false;
	}
	for (int k = 0; k < l->count; k++) {
		const layout_item_t* o = &l->items[k];
		if (k != a && k != b && overlap(x, y, w, h, o->x, o->y, o->w, o->h)) {
			return false;
		}
	}
	return true;
}

int layout_item_at(const layout_t* l, int x, int y) {
	for (int k = 0; k < l->count; k++) {
		const layout_item_t* o = &l->items[k];
		if (x >= o->x && x < o->x + o->w && y >= o->y && y < o->y + o->h) {
			return k;
		}
	}
	return -1;
}

bool layout_swap(layout_t* l, int i, int j) {
	if (i < 0 || j < 0 || i >= l->count || j >= l->count || i == j) {
		return false;
	}
	layout_item_t* a = &l->items[i];
	layout_item_t* b = &l->items[j];
	/* each takes the other's top-left corner and keeps its own size */
	const int ax = b->x, ay = b->y, bx = a->x, by = a->y;
	if (!fits_without(l, i, j, ax, ay, a->w, a->h) || !fits_without(l, i, j, bx, by, b->w, b->h)
		|| overlap(ax, ay, a->w, a->h, bx, by, b->w, b->h)) {
		return false;
	}
	a->x = (uint8_t)ax;
	a->y = (uint8_t)ay;
	b->x = (uint8_t)bx;
	b->y = (uint8_t)by;
	return true;
}

bool layout_move_or_swap(layout_t* l, int i, int x, int y) {
	if (i < 0 || i >= l->count) {
		return false;
	}
	if (layout_move(l, i, x, y)) {
		return true;
	}
	/* dropped on another tile: the one under the drop corner (kept inside the grid) */
	const int cx = x < 0 ? 0 : (x >= GRID_COLS ? GRID_COLS - 1 : x);
	const int cy = y < 0 ? 0 : (y >= GRID_ROWS ? GRID_ROWS - 1 : y);
	const int j = layout_item_at(l, cx, cy);
	return j >= 0 && j != i && layout_swap(l, i, j);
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

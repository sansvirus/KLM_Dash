/* Host tests: COURSE grid layout (main/layout.c) and the button action catalogue (main/actions.c). */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "actions.h"
#include "layout.h"

static int g_checks, g_fail;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static layout_item_t item(uint8_t type, int x, int y, int w, int h) {
	layout_item_t it = { .type = type, .x = (uint8_t)x, .y = (uint8_t)y, .w = (uint8_t)w, .h = (uint8_t)h,
		.alarm_lo = NAN, .alarm_hi = NAN };
	return it;
}

static void test_fits_and_move(void) {
	layout_t l = { 0 };
	l.items[l.count++] = item(ITEM_RPM, 0, 0, 5, 1);
	l.items[l.count++] = item(ITEM_GEAR, 5, 0, 1, 1);
	l.items[l.count++] = item(ITEM_VALUE, 0, 1, 2, 1);

	CHECK(!layout_fits(&l, -1, 4, 0, 1, 1));   /* under the rev counter */
	CHECK(layout_fits(&l, -1, 2, 1, 2, 1));
	CHECK(!layout_fits(&l, -1, 5, 3, 2, 1));   /* off the right edge */
	CHECK(!layout_fits(&l, -1, 0, 3, 1, 2));   /* off the bottom */
	CHECK(layout_fits(&l, 2, 0, 1, 2, 1));     /* its own place, skipped */

	CHECK(!layout_move(&l, 2, 4, 0));          /* onto the rev counter: refused, unchanged */
	CHECK(l.items[2].x == 0 && l.items[2].y == 1);
	CHECK(layout_move(&l, 2, 4, 3));
	CHECK(l.items[2].x == 4 && l.items[2].y == 3);
	CHECK(!layout_move(&l, 9, 0, 0));
}

static void test_resize_add_remove(void) {
	layout_t l = { 0 };
	l.items[l.count++] = item(ITEM_RPM, 0, 0, 6, 1);
	CHECK(!layout_resize(&l, 0, 1, 1));        /* rev counter minimum 2 wide */
	CHECK(layout_resize(&l, 0, 3, 2));
	CHECK(!layout_resize(&l, 0, 7, 1));

	const int a = layout_add(&l, item(ITEM_VALUE, 0, 0, 3, 2));
	CHECK(a == 1 && l.items[a].x == 3 && l.items[a].y == 0);
	const int b = layout_add(&l, item(ITEM_BUTTON, 0, 0, 6, 2));
	CHECK(b == 2 && l.items[b].y == 2 && l.items[b].w == 6);
	/* grid full: a 2x2 no longer fits, the add shrinks to 1x1 and still finds nothing */
	CHECK(layout_add(&l, item(ITEM_VALUE, 0, 0, 2, 2)) == -1);

	layout_remove(&l, 1);
	CHECK(l.count == 2 && l.items[1].type == ITEM_BUTTON);
	const int c = layout_add(&l, item(ITEM_VALUE, 0, 0, 2, 1));
	CHECK(c == 2 && l.items[c].x == 3 && l.items[c].y == 0);
}

static void test_sanitize(void) {
	layout_t l = { 0 };
	l.items[l.count++] = item(ITEM_VALUE, 0, 0, 2, 2);
	l.items[l.count++] = item(ITEM_VALUE, 1, 1, 2, 2);  /* overlaps the first: dropped */
	l.items[l.count++] = item(9, 4, 0, 1, 1);           /* bad type */
	l.items[l.count++] = item(ITEM_RPM, 2, 3, 1, 1);    /* below minimum width */
	l.items[l.count++] = item(ITEM_GEAR, 5, 3, 2, 1);   /* off the edge */
	l.items[l.count++] = item(ITEM_GEAR, 5, 3, 1, 1);
	layout_sanitize(&l);
	CHECK(l.count == 2);
	CHECK(l.items[1].type == ITEM_GEAR);

	/* drag onto another tile: the two trade places, each keeping its size */
	{
		layout_t g = { 0 };
		g.items[g.count++] = item(ITEM_VALUE, 0, 0, 1, 1); /* 0: A */
		g.items[g.count++] = item(ITEM_VALUE, 3, 2, 1, 1); /* 1: B */
		g.items[g.count++] = item(ITEM_RPM, 0, 3, 2, 1);   /* 2: wide */
		g.items[g.count++] = item(ITEM_VALUE, 5, 0, 1, 2); /* 3: tall */
		CHECK(layout_item_at(&g, 3, 2) == 1 && layout_item_at(&g, 1, 3) == 2 && layout_item_at(&g, 4, 0) == -1);
		CHECK(layout_move_or_swap(&g, 0, 4, 0)); /* free cell: a plain move */
		CHECK(g.items[0].x == 4 && g.items[0].y == 0);
		CHECK(layout_move_or_swap(&g, 0, 3, 2)); /* onto B: swap */
		CHECK(g.items[0].x == 3 && g.items[0].y == 2 && g.items[1].x == 4 && g.items[1].y == 0);
		CHECK(layout_move_or_swap(&g, 3, 3, 2)); /* tall onto A: tall to (3,2), A to (5,0) */
		CHECK(g.items[3].x == 3 && g.items[3].y == 2 && g.items[0].x == 5 && g.items[0].y == 0);
		/* the wide one onto a 1x1 at the right edge: it would stick out of the grid, refused */
		layout_t before = g;
		CHECK(!layout_move_or_swap(&g, 2, 5, 0));
		CHECK(memcmp(&before, &g, sizeof(g)) == 0);
		/* a swap that would overlap a third tile is refused too */
		layout_t h3 = { 0 };
		h3.items[h3.count++] = item(ITEM_RPM, 0, 0, 2, 1);   /* 0: wide */
		h3.items[h3.count++] = item(ITEM_VALUE, 3, 0, 1, 1); /* 1: small */
		h3.items[h3.count++] = item(ITEM_VALUE, 4, 0, 1, 1); /* 2: right of it */
		before = h3;
		CHECK(!layout_move_or_swap(&h3, 0, 3, 0));
		CHECK(memcmp(&before, &h3, sizeof(h3)) == 0);
		CHECK(!layout_swap(&h3, 0, 0) && !layout_swap(&h3, 0, 7));
		layout_t copy = g;
		layout_sanitize(&copy);
		CHECK(copy.count == g.count); /* nothing overlaps after the swaps */
	}

	/* round gauges: a dial fits one cell, the round rev counter needs 2 x 2 */
	uint8_t w, h;
	layout_min_size(ITEM_DIAL, &w, &h);
	CHECK(w == 1 && h == 1);
	layout_min_size(ITEM_TACH, &w, &h);
	CHECK(w == 2 && h == 2);
	layout_t r = { 0 };
	r.items[r.count++] = item(ITEM_TACH, 2, 0, 2, 4);
	r.items[r.count++] = item(ITEM_DIAL, 0, 0, 1, 2);
	r.items[r.count++] = item(ITEM_TACH, 4, 0, 2, 1); /* too low: dropped */
	r.items[r.count++] = item(ITEM_TACH + 1, 5, 3, 1, 1); /* unknown type: dropped */
	layout_sanitize(&r);
	CHECK(r.count == 2 && r.items[0].type == ITEM_TACH && r.items[1].type == ITEM_DIAL);
	CHECK(!layout_resize(&r, 0, 2, 1));
	CHECK(layout_resize(&r, 0, 2, 3));
}

/* Firmware whitelist, isKlmCanButtonBoxCommandAllowed() in can_klm_prot.cpp */
static int fw_allowed(int cmd) {
	return cmd <= 70 || (cmd >= 76 && cmd <= 81);
}

static void test_actions(void) {
	int bbox = 0;
	for (int i = 0; i < action_count(); i++) {
		const action_t* a = action_at(i);
		CHECK(action_get(a->id) == a);   /* ids unique and findable */
		CHECK(a->name && strlen(a->name) <= 14);
		if (a->kind == ACT_BBOX) {
			bbox++;
			CHECK(a->id == ACTION_BBOX_BASE + a->arg);
			CHECK(fw_allowed(a->arg));
			CHECK(!(a->arg >= 49 && a->arg <= 54)); /* cruise goes through the built-in pulses */
		} else {
			CHECK(a->id >= 1 && a->id < 64);
		}
	}
	CHECK(bbox > 60);
	CHECK(action_get(ACTION_NONE) == NULL);
	CHECK(action_get(0x100 + 71) == NULL);  /* engine stop never offered */
	CHECK(action_get(0x100 + 72) == NULL);  /* reboot never offered */

	klm_ecu_state_t e;
	klm_state_init(&e);
	const action_t* t16 = action_get(0x100 + 41);
	const action_t* etb3 = action_get(0x100 + 5);
	const action_t* afr_up = action_get(0x100 + 7);
	CHECK(action_ecu_state(t16, &e) == -1);   /* B+0x0F not seen yet */
	e.seen[KLM_BUTTON_BOX] = true;
	e.can_toggles = 0x8000;
	e.etb_map = 3;
	e.afr_trim = 0.02f;
	CHECK(action_ecu_state(t16, &e) == 1);
	CHECK(action_ecu_state(action_get(0x100 + 13), &e) == 0);
	CHECK(action_ecu_state(etb3, &e) == 1);
	CHECK(action_ecu_state(afr_up, &e) == -1);
	char buf[16];
	CHECK(action_value_text(afr_up, &e, buf, sizeof(buf)) && strcmp(buf, "+0.02") == 0);
	e.launch_armed = true;
	CHECK(action_ecu_state(action_get(1), &e) == 1);

	/* v1.3: B+0x0F gives the function state for bit buttons, the box included */
	const action_t* launch = action_get(1);
	CHECK(action_fn_state(launch, &e) == -1); /* ECU before v1.3: no B+0x0F */
	e.seen[KLM_FUNCTIONS] = true;
	e.fn_state[KLM_BTN_LAUNCH] = KLM_FN_ENGAGED;
	e.fn_state[KLM_BTN_PIT1] = KLM_FN_UNUSED;
	CHECK(action_fn_state(launch, &e) == KLM_FN_ENGAGED);
	CHECK(action_fn_state(action_get(5), &e) == KLM_FN_UNUSED); /* PIT, a hold button */
	CHECK(action_fn_state(t16, &e) == -1);                       /* button-box commands: no bit */
	CHECK(action_fn_state(NULL, &e) == -1);
}

int main(void) {
	test_fits_and_move();
	test_resize_add_remove();
	test_sanitize();
	test_actions();
	printf("layout+actions: %d checks, %d failed\n", g_checks, g_fail);
	return g_fail ? 1 : 0;
}

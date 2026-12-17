/*
 * Preset dashboards for KLM Studio ("Dash prédéfinis"): .klmdash files built with the dash's own
 * code (settings.c defaults, layout.c rules, the PC-link encoder), then decoded back the way a dash
 * would and checked. Also writes presets/index.json (name, description, files) for KLM Studio.
 *
 * Build and run from the repository root:
 *   tools/presets/make_presets.sh            (writes the .klmdash files, index.json and the previews in presets)
 *
 * Every item is placed through place(): it must fit the grid, keep the type's minimum size and
 * overlap nothing, or the program stops. Only channels, actions and indicators of main are used.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "channels.h"
#include "klm_pclink.h"
#include "layout.h"
#include "pc_link_server.h"
#include "settings.h"

unsigned char g_nvs_blob[65536];
size_t g_nvs_len;
int64_t g_fake_us;

static const char* s_preset = "";

static void die(const char* why, int page, int x, int y) {
	fprintf(stderr, "preset %s, page %d, cell %d,%d: %s\n", s_preset, page + 1, x, y, why);
	exit(1);
}

/* add one item after checking the dash's own layout rules */
static void place(dash_settings_t* s, int page, layout_item_t it) {
	layout_t* l = &s->pages[page];
	uint8_t mw, mh;
	layout_min_size(it.type, &mw, &mh);
	if (it.w < mw || it.h < mh) die("smaller than the type's minimum size", page, it.x, it.y);
	if (l->count >= LAYOUT_MAX) die("more than 16 items", page, it.x, it.y);
	if (!layout_fits(l, -1, it.x, it.y, it.w, it.h)) die("outside the grid or overlapping", page, it.x, it.y);
	l->items[l->count++] = it;
}

static layout_item_t item(uint8_t type, uint16_t id, int x, int y, int w, int h) {
	return (layout_item_t){ .type = type, .x = (uint8_t)x, .y = (uint8_t)y, .w = (uint8_t)w, .h = (uint8_t)h,
		.id = id, .alarm_lo = NAN, .alarm_hi = NAN };
}

static void value(dash_settings_t* s, int page, uint8_t ch, int x, int y, int w, int h) {
	place(s, page, settings_value_item(ch, x, y, w, h)); /* default alarms of the channel */
}

static void dial(dash_settings_t* s, int page, uint8_t ch, int x, int y, int w, int h) {
	layout_item_t it = settings_value_item(ch, x, y, w, h);
	it.type = ITEM_DIAL;
	place(s, page, it);
}

static void clear_page(dash_settings_t* s, int page, const char* name) {
	memset(&s->pages[page], 0, sizeof(s->pages[page]));
	snprintf(s->page_name[page], PAGE_NAME_LEN, "%s", name);
}

/* ------------------------------------------------------------------ the presets */

/* 1. factory pages, as a new dash */
static void p_origine(dash_settings_t* s) {
	settings_defaults(s);
}

/* the rev counter of page `page` without its shift lights */
static void no_shift_lights(dash_settings_t* s, int page) {
	layout_t* l = &s->pages[page];
	for (int i = 0; i < l->count; i++) {
		if (l->items[i].type == ITEM_TACH) l->items[i].led = TACH_NO_LEDS;
	}
}

/* 2. the round gauges model on page 1, dark style (as examples/KLM_cadrans_sombre.klmdash, tab renamed) */
static void p_cadrans(dash_settings_t* s) {
	settings_defaults(s);
	settings_preset_gauges(s, 0);
	snprintf(s->page_name[0], PAGE_NAME_LEN, "JAUGES"); /* "CADRANS" wraps in its tab */
	s->flat_style = STYLE_DARK;
}

/* 3. track: rev bar and a big gear, the six values that matter on a lap */
/* 2b. the same without the 10 shift lights above the rev counter (the rim still flashes red) */
static void p_cadrans_sans_led(dash_settings_t* s) {
	p_cadrans(s);
	no_shift_lights(s, 0);
}

/* 2c. classic analog look: rev counter between two big dials, silver bezels, no shift lights */
static void p_classique(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "BORD");
	dial(s, 0, CH_T_CLT, 0, 0, 2, 2);
	place(s, 0, item(ITEM_TACH, 0, 2, 0, 2, 4));
	dial(s, 0, CH_OIL_PRESS, 4, 0, 2, 2);
	dial(s, 0, CH_VBATT, 0, 2, 1, 2);
	dial(s, 0, CH_FUEL_PRESS, 1, 2, 1, 2);
	dial(s, 0, CH_T_OIL, 4, 2, 1, 2);
	dial(s, 0, CH_LAMBDA1, 5, 2, 1, 2);
	no_shift_lights(s, 0);
	s->flat_style = STYLE_CLASSIC;
}

/* 2d. night: the cluster as it looks with the lights on, glowing orange on black */
static void p_nuit(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "NUIT");
	dial(s, 0, CH_FUEL_LEVEL, 0, 0, 2, 2);
	snprintf(s->pages[0].items[s->pages[0].count - 1].label, sizeof(s->pages[0].items[0].label), "Essence");
	place(s, 0, item(ITEM_TACH, 0, 2, 0, 2, 4));
	dial(s, 0, CH_T_CLT, 4, 0, 2, 2);
	dial(s, 0, CH_OIL_PRESS, 0, 2, 1, 2);
	dial(s, 0, CH_VBATT, 1, 2, 1, 2);
	dial(s, 0, CH_T_OIL, 4, 2, 1, 2);
	dial(s, 0, CH_T_AMBIENT, 5, 2, 1, 2);
	no_shift_lights(s, 0);
	s->flat_style = STYLE_NIGHT;
}

/* 2e. blue race display: rev counter and boost dial, a block of values under the boost */
static void p_bleu(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "RACE");
	place(s, 0, item(ITEM_TACH, 0, 0, 0, 2, 4));
	dial(s, 0, CH_MAP, 2, 0, 2, 2);
	dial(s, 0, CH_SPEED, 4, 0, 2, 2);
	static const uint8_t ch[8] = {
		CH_T_CLT, CH_OIL_PRESS, CH_LAMBDA1, CH_VBATT,
		CH_T_IAT, CH_FUEL_PRESS, CH_TIMING, CH_EGT_MAX,
	};
	for (int i = 0; i < 8; i++) value(s, 0, ch[i], 2 + i % 4, 2 + i / 4, 1, 1);
	s->flat_style = STYLE_BLUE;
}

/* 2f. yellow: four values down each side, rev counter and boost in the middle */
static void p_jaune(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "JAUNE");
	static const uint8_t left[4] = { CH_MAP, CH_T_CLT, CH_T_IAT, CH_INJ_DUTY };
	static const uint8_t right[4] = { CH_TIMING, CH_TPS, CH_VBATT, CH_OIL_PRESS };
	for (int i = 0; i < 4; i++) {
		value(s, 0, left[i], 0, i, 1, 1);
		value(s, 0, right[i], 5, i, 1, 1);
	}
	place(s, 0, item(ITEM_TACH, 0, 1, 0, 2, 4));
	dial(s, 0, CH_SPEED, 3, 0, 2, 2);
	dial(s, 0, CH_LAMBDA1, 3, 2, 1, 2);
	dial(s, 0, CH_FUEL_PRESS, 4, 2, 1, 2);
	no_shift_lights(s, 0);
	s->flat_style = STYLE_YELLOW;
}

/* 2g. cup: a coupé cluster, rev counter left, speed right, water and fuel small at the top in the
   middle, the red LCD values under them */
static void p_cup(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "CUP");
	place(s, 0, item(ITEM_TACH, 0, 0, 0, 2, 4));
	dial(s, 0, CH_T_CLT, 2, 0, 1, 2);
	dial(s, 0, CH_FUEL_LEVEL, 3, 0, 1, 2);
	snprintf(s->pages[0].items[s->pages[0].count - 1].label, sizeof(s->pages[0].items[0].label), "Essence");
	dial(s, 0, CH_SPEED, 4, 0, 2, 4);
	static const uint8_t ch[4] = { CH_OIL_PRESS, CH_T_OIL, CH_LAMBDA1, CH_VBATT };
	for (int i = 0; i < 4; i++) value(s, 0, ch[i], 2 + i % 2, 2 + i / 2, 1, 1);
	no_shift_lights(s, 0);
	s->flat_style = STYLE_CUP;
}

/* 2h. racing: segment rev bar across the top, big gear in the middle, four boxes each side */
static void p_racing(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "RACING");
	place(s, 0, item(ITEM_RPM, 0, 0, 0, 6, 2));
	place(s, 0, item(ITEM_GEAR, 0, 2, 2, 2, 2));
	static const uint8_t left[4] = { CH_T_CLT, CH_T_IAT, CH_LAMBDA1, CH_TPS };
	static const uint8_t right[4] = { CH_MAP, CH_OIL_PRESS, CH_FUEL_LEVEL, CH_VBATT };
	for (int i = 0; i < 4; i++) {
		value(s, 0, left[i], i % 2, 2 + i / 2, 1, 1);
		value(s, 0, right[i], 4 + i % 2, 2 + i / 2, 1, 1);
	}
	s->flat_style = STYLE_RACE;
}

static void p_piste(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "PISTE");
	place(s, 0, item(ITEM_RPM, 0, 0, 0, 4, 1));
	place(s, 0, item(ITEM_GEAR, 0, 4, 0, 2, 2));
	value(s, 0, CH_OIL_PRESS, 0, 1, 2, 1);
	value(s, 0, CH_T_CLT, 2, 1, 2, 1);
	value(s, 0, CH_LAMBDA1, 0, 2, 2, 1);
	value(s, 0, CH_T_OIL, 2, 2, 2, 1);
	value(s, 0, CH_FUEL_PRESS, 4, 2, 2, 1);
	value(s, 0, CH_VBATT, 0, 3, 2, 1);
	value(s, 0, CH_EGT_MAX, 2, 3, 2, 1);
	value(s, 0, CH_T_IAT, 4, 3, 2, 1);
	/* page 5: pit lane */
	clear_page(s, 4, "PIT");
	place(s, 4, item(ITEM_STATUS, IND_PIT, 0, 0, 2, 1));
	value(s, 4, CH_SPEED, 2, 0, 2, 1);
	value(s, 4, CH_REV_LIMIT, 4, 0, 2, 1);
	place(s, 4, item(ITEM_BUTTON, 5, 0, 1, 2, 3)); /* PIT, PIT 2, PIT 3 (actions.c ids 5-7), held */
	place(s, 4, item(ITEM_BUTTON, 6, 2, 1, 2, 3));
	place(s, 4, item(ITEM_BUTTON, 7, 4, 1, 2, 3));
}

/* 4. turbo / boost: round rev counter, boost and mixture dials, dark style */
static void p_turbo(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "BOOST");
	place(s, 0, item(ITEM_TACH, 0, 2, 0, 2, 4));
	dial(s, 0, CH_MAP, 0, 0, 1, 2);
	dial(s, 0, CH_BOOST_TARGET, 1, 0, 1, 2);
	dial(s, 0, CH_LAMBDA1, 4, 0, 1, 2);
	dial(s, 0, CH_EGT_MAX, 5, 0, 1, 2);
	static const uint8_t ch[8] = {
		CH_T_IAT, CH_T_COMPRESSOR, CH_LAMBDA_TARGET, CH_TIMING,
		CH_FUEL_PRESS, CH_OIL_PRESS, CH_ETHANOL, CH_T_CLT,
	};
	static const uint8_t tx[4] = { 0, 1, 4, 5 };
	for (int i = 0; i < 8; i++) value(s, 0, ch[i], tx[i % 4], 2 + i / 4, 1, 1);
	s->flat_style = STYLE_DARK;
}

/* 5. road: big speed, fuel level, cruise on page 1, flat style */
static void p_route(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "ROUTE");
	value(s, 0, CH_SPEED, 0, 0, 3, 2);
	place(s, 0, item(ITEM_RPM, 0, 3, 0, 3, 1));
	place(s, 0, item(ITEM_GEAR, 0, 3, 1, 1, 1));
	value(s, 0, CH_FUEL_LEVEL, 4, 1, 2, 1);
	value(s, 0, CH_T_CLT, 0, 2, 2, 1);
	value(s, 0, CH_T_OIL, 2, 2, 2, 1);
	value(s, 0, CH_VBATT, 4, 2, 2, 1);
	place(s, 0, item(ITEM_STATUS, IND_CRUISE, 0, 3, 2, 1));
	value(s, 0, CH_CRUISE_TARGET, 2, 3, 2, 1);
	value(s, 0, CH_ETHANOL, 4, 3, 2, 1);
	s->flat_style = STYLE_FLAT;
}

/* 6. engine diagnosis: rev bar + 11 values on page 1, 16 indicators on page 2, flat style.
   2 x 1 tiles: in 1 x 1 tiles the long names ("Pression essence") run into the unit. */
static void p_diag(dash_settings_t* s) {
	settings_defaults(s);
	clear_page(s, 0, "MOTEUR");
	place(s, 0, item(ITEM_RPM, 0, 0, 0, 2, 1));
	static const uint8_t ch[11] = {
		CH_MAP, CH_TPS,
		CH_LAMBDA1, CH_LAMBDA2, CH_LAMBDA_TARGET,
		CH_AFR_TRIM, CH_TIMING, CH_T_IAT,
		CH_T_CLT, CH_FUEL_PRESS, CH_OIL_PRESS,
	};
	for (int i = 0; i < 11; i++) {
		const int slot = 1 + i; /* 3 slots of 2 x 1 per row, slot 0 is the rev bar */
		value(s, 0, ch[i], (slot % 3) * 2, slot / 3, 2, 1);
	}
	clear_page(s, 1, "ETATS");
	static const uint16_t ind[16] = {
		IND_CUT, IND_CEL, IND_LINK, IND_PUMP, IND_FAN1, IND_FAN2,
		IND_DFCO, IND_MAP2, IND_PIT, IND_LAUNCH_ARMED, IND_LAUNCH_ACTIVE, IND_FLAT_SHIFT,
		IND_ALS_ACTIVE, IND_TC_ON, IND_TC_ACTIVE, IND_SHIFT,
	};
	for (int i = 0; i < 16; i++) place(s, 1, item(ITEM_STATUS, ind[i], i % 6, i / 6, 1, 1));
	s->flat_style = STYLE_FLAT;
}

typedef struct {
	const char* id;
	const char* name;
	const char* desc;
	void (*build)(dash_settings_t* s);
} preset_t;

static const preset_t PRESETS[] = {
	{ "origine", "Origine KLM",
	  "Les pages d'usine du dash : COURSE (compte-tours + 9 valeurs), MODES (ALS / launch / TC), TEMP, EGT et CRUISE. Style relief.",
	  p_origine },
	{ "cadrans", "Cadrans sombre",
	  "Page 1 « JAUGES » en cadrans ronds façon epicEFI : compte-tours rond au centre, batterie, essence, huile et MAP en aiguilles, 8 petites valeurs. Style sombre. Pages 2 à 5 d'usine.",
	  p_cadrans },
	{ "classique", "Classique",
	  "Look de compteur analogique : cadrans noirs à chiffres blancs, cerclages argent, aiguilles orange. Compte-tours au centre (vitesse et rapport en bas à droite), température d'eau et pression d'huile en grand, batterie, essence, huile et lambda autour. Avec un firmware du dash plus ancien, le style Relief s'affiche à la place.",
	  p_classique },
	{ "nuit", "Nuit",
	  "Le tableau de bord la nuit : graduations et chiffres orange qui brillent sur fond noir, aiguilles orange. Essence et eau en grand autour du compte-tours, pression d'huile, batterie, huile et température extérieure en dessous. Avec un firmware du dash plus ancien, le style Relief s'affiche à la place.",
	  p_nuit },
	{ "bleu", "Bleu course",
	  "Écran de course bleu : cadrans bleu nuit à graduations blanches, aiguilles rouges, cadres bleu clair. Compte-tours à gauche avec les LED de shift, boost et vitesse en cadrans, huit valeurs en dessous. Avec un firmware du dash plus ancien, le style Relief s'affiche à la place.",
	  p_bleu },
	{ "jaune", "Jaune",
	  "Couronnes jaunes à graduations noires, centre noir, zone rouge pleine, aiguilles rouges, cadres jaunes. Quatre valeurs de chaque côté, compte-tours et vitesse au milieu, lambda et pression d'essence. Avec un firmware du dash plus ancien, le style Relief s'affiche à la place.",
	  p_jaune },
	{ "cup", "Cup",
	  "Combiné de coupé : grands disques clairs satinés à gros chiffres noirs, graduations blanches sur couronne noire, centre carbone, aiguilles blanches, valeurs rouges façon écran LCD. Compte-tours à gauche, vitesse à droite, eau et essence en petit au milieu, pression et température d'huile, lambda et batterie dessous. Avec un firmware du dash plus ancien, le style Relief s'affiche à la place.",
	  p_cup },
	{ "racing", "Racing",
	  "Écran de course numérique : barre de régime en segments qui monte en rampe (orange, rouge près du rupteur), chiffres du régime en grand, 12 LED de shift, vitesse en haut à gauche, grand rapport engagé au milieu. Huit cases avec leur échelle min / max qui se remplissent en orange : eau, air, lambda, papillon, MAP, pression d'huile, essence, batterie. Avec un firmware du dash plus ancien, le style Relief s'affiche à la place.",
	  p_racing },
	{ "cadrans_sans_led", "Cadrans sombre sans LED",
	  "Comme « Cadrans sombre », sans la rangée de LED de shift au-dessus du compte-tours rond : le cercle rouge clignote toujours au régime de passage. Avec un firmware du dash plus ancien, les LED restent affichées.",
	  p_cadrans_sans_led },
	{ "piste", "Piste",
	  "Pour le circuit : barre de régime et grand rapport engagé, pression et température d'huile, eau, lambda, essence, batterie, EGT, air. Page 5 « PIT » avec les trois niveaux du pit limiter.",
	  p_piste },
	{ "turbo", "Turbo",
	  "Pour les moteurs suralimentés : compte-tours rond, MAP et consigne de boost, lambda et EGT max en aiguilles, températures d'admission et de sortie compresseur, avance, pressions. Style sombre.",
	  p_turbo },
	{ "route", "Route",
	  "Pour rouler au quotidien : vitesse en grand, régime, niveau d'essence, eau, huile, batterie, état et consigne du cruise. Style plat.",
	  p_route },
	{ "diag", "Diagnostic moteur",
	  "Pour la mise au point : régime et 11 valeurs moteur sur la page 1 (MAP, papillon, lambdas et cible, trim, avance, températures, pressions), 16 voyants d'état sur la page 2 (coupure, CEL, liaison, pompe, ventilos, DFCO, launch, ALS, TC...). Style plat.",
	  p_diag },
};

static void json_str(FILE* f, const char* s) {
	fputc('"', f);
	for (; *s; s++) {
		if (*s == '"' || *s == '\\') fputc('\\', f);
		fputc(*s, f);
	}
	fputc('"', f);
}

int main(int argc, char** argv) {
	const char* dir = argc > 1 ? argv[1] : "presets";
	char path[512];
	snprintf(path, sizeof(path), "%s/index.json", dir);
	FILE* idx = fopen(path, "w");
	if (!idx) return 1;
	/* format 2 adds per preset the oldest wire version that shows it fully (KLM Studio 1.x reads
	   format 1 and 2 and ignores unknown keys, so new keys can be added without a new Studio) */
	fprintf(idx, "{\n  \"format\": 2,\n  \"settings_version\": %d,\n  \"presets\": [\n", PCL_SETTINGS_VERSION);
	const int n = (int)(sizeof(PRESETS) / sizeof(PRESETS[0]));
	for (int k = 0; k < n; k++) {
		const preset_t* p = &PRESETS[k];
		s_preset = p->id;
		dash_settings_t s;
		p->build(&s);
		s.demo = false;
		pcl_settings_t w;
		pcs_to_wire(&s, &w);
		static uint8_t buf[PCL_SETTINGS_MAX_BYTES];
		const size_t len = pcl_settings_encode(&w, buf, sizeof(buf));
		snprintf(path, sizeof(path), "%s/%s.klmdash", dir, p->id);
		FILE* f = fopen(path, "wb");
		if (!len || !f || fwrite(buf, 1, len, f) != len) return 2;
		fclose(f);

		/* decode back, as KLM Studio then the dash do, and compare item by item */
		pcl_settings_t r;
		if (!pcl_settings_decode(buf, len, &r)) die("does not decode", 0, 0, 0);
		dash_settings_t out;
		pcs_from_wire(&r, &s, &out);
		int items = 0, needs = PCL_SETTINGS_VERSION_MIN;
		settings_validate(&out);
		for (int pg = 0; pg < USER_PAGES; pg++) {
			if (out.pages[pg].count != s.pages[pg].count) die("item lost by the dash", pg, 0, 0);
			for (int i = 0; i < out.pages[pg].count; i++) {
				const layout_item_t* a = &s.pages[pg].items[i];
				const layout_item_t* b = &out.pages[pg].items[i];
				if (a->type != b->type || a->id != b->id || a->x != b->x || a->y != b->y || a->w != b->w || a->h != b->h || a->led != b->led)
					die("item changed by the dash", pg, a->x, a->y);
				if ((a->type == ITEM_VALUE || a->type == ITEM_DIAL) && a->id >= CH_COUNT) die("unknown channel", pg, a->x, a->y);
			}
			items += out.pages[pg].count;
			for (int i = 0; i < out.pages[pg].count; i++) {
				if (out.pages[pg].items[i].led) needs = 7; /* an option byte: v6 dashes drop it */
			}
		}
		if (out.flat_style != s.flat_style) die("style lost", 0, 0, 0);
		printf("%-8s %4zu bytes, style %u, %2d items:", p->id, len, out.flat_style, items);
		for (int pg = 0; pg < USER_PAGES; pg++) printf(" %s(%d)", out.page_name[pg], out.pages[pg].count);
		printf("\n");

		fprintf(idx, "    {\"id\": ");
		json_str(idx, p->id);
		fprintf(idx, ", \"name\": ");
		json_str(idx, p->name);
		fprintf(idx, ", \"file\": \"%s.klmdash\", \"preview\": \"%s.png\", \"min_settings_version\": %d,\n     \"description\": ", p->id, p->id, needs);
		json_str(idx, p->desc);
		fprintf(idx, "}%s\n", k + 1 < n ? "," : "");
	}
	fprintf(idx, "  ]\n}\n");
	fclose(idx);
	return 0;
}

/* Screen language table: unique keys, same printf conversions, names that fit, lookups. */
#include <stdio.h>
#include <string.h>

#include "actions.h"
#include "channels.h"
#include "lang.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* The printf conversions of a format, in order ("%s%u%.1f" -> "sufs"... as letters). */
static void conversions(const char* f, char* out, size_t n) {
	size_t k = 0;
	for (; *f && k + 1 < n; f++) {
		if (*f != '%') continue;
		f++;
		if (*f == '%') continue;
		while (*f && strchr("+-#0 .0123456789l", *f)) {
			if (*f == 'l') out[k++] = 'l';
			f++;
		}
		if (*f) out[k++] = *f;
	}
	out[k] = 0;
}

int main(void) {
	const int n = lang_entry_count();
	CHECK(n > 100);
	for (int i = 0; i < n; i++) {
		const char *fr, *en;
		lang_entry(i, &fr, &en);
		CHECK(fr && en && fr[0] && en[0]);
		for (int j = 0; j < i; j++) {
			const char *f2, *e2;
			lang_entry(j, &f2, &e2);
			if (strcmp(fr, f2) == 0) { printf("duplicate key: %s\n", fr); CHECK(0); }
		}
		char a[32], b[32];
		conversions(fr, a, sizeof(a));
		conversions(en, b, sizeof(b));
		if (strcmp(a, b) != 0) { printf("format differs: %s\n", fr); CHECK(0); }
		for (const char* p = en; *p; p++) CHECK((unsigned char)*p < 0x80); /* built-in fonts: ASCII only */
	}

	/* French: the key itself, no lookup */
	lang_set(LANG_FR);
	CHECK(strcmp(T("Batterie"), "Batterie") == 0);
	lang_set(LANG_EN);
	CHECK(lang_get() == LANG_EN);
	CHECK(strcmp(T("Batterie"), "Battery") == 0);
	CHECK(strcmp(T("COURSE"), "RACE") == 0);
	CHECK(strcmp(T("texte inconnu"), "texte inconnu") == 0); /* no entry: shown as is */
	CHECK(T(NULL) == NULL && strcmp(T(""), "") == 0);

	/* every channel, action and indicator name fits once translated */
	for (uint8_t id = 0; id < CH_COUNT; id++) CHECK(strlen(T(channel_base(id)->name)) <= 15);
	for (int i = 0; i < action_count(); i++) {
		/* no longer than the French name, or 13 characters (about a 1-cell button) */
		const char* fr = action_at(i)->name;
		const char* t = T(fr);
		const size_t max = strlen(fr) > 13 ? strlen(fr) : 13;
		if (strlen(t) > max) printf("long action: %s\n", t);
		CHECK(strlen(t) <= max);
	}
	for (int i = 0; i < indicator_count(); i++) CHECK(strlen(T(indicator_at(i)->name)) <= 15);

	/* indicator text follows the language */
	klm_ecu_state_t e;
	memset(&e, 0, sizeof(e));
	char text[24];
	e.tc_active = true;
	CHECK(indicator_state(indicator_get(IND_TC_ACTIVE), &e, text, sizeof(text)) == 1 && strcmp(text, "TC acting") == 0);
	e.cruise_state = 3;
	indicator_state(indicator_get(IND_CRUISE), &e, text, sizeof(text));
	CHECK(strcmp(text, "Cruise paused") == 0);
	lang_set(9); /* unknown: French */
	CHECK(lang_get() == LANG_FR && strcmp(T("Batterie"), "Batterie") == 0);

	printf("lang: %d entries, %d checks, %d failed\n", n, checks, failures);
	return failures != 0;
}

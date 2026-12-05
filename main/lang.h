/*
 * Screen language. The French text is the key: T("Batterie") gives "Battery" in English and the
 * text itself in French or when no translation exists, so untranslated text still shows (in French).
 * Pure C, tested on the host (test/test_lang.c).
 */

#pragma once

#include <stdint.h>

#define LANG_FR 0
#define LANG_EN 1
#define LANG_COUNT 2

void lang_set(uint8_t lang); /* unknown values fall back to French */
uint8_t lang_get(void);
const char* T(const char* fr);

/* For the tests: number of entries and entry i (French, English). */
int lang_entry_count(void);
void lang_entry(int i, const char** fr, const char** en);

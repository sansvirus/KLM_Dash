#include "lang.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

/*
 * French -> English. Only text that differs; no accents (the built-in LVGL fonts have none).
 * Names stay short: action and indicator names fit a 120 px button, channel names a 1-cell tile.
 * A printf format keeps the same conversions in the same order (checked by test/test_lang.c).
 */
typedef struct {
	const char* fr;
	const char* en;
} tr_t;

static const tr_t TABLE[] = {
	/* channels (channels.c) */
	{ "Regime", "RPM" },
	{ "tr/min", "rpm" },
	{ "Papillon", "Throttle" },
	{ "Pedale", "Pedal" },
	{ "Lambda cible", "Lambda target" },
	{ "AFR cible", "AFR target" },
	{ "Avance", "Timing" },
	{ "Pression huile", "Oil pressure" },
	{ "Pression essence", "Fuel pressure" },
	{ "Batterie", "Battery" },
	{ "Consigne boost", "Boost target" },
	{ "Vitesse", "Speed" },
	{ "Consigne cruise", "Cruise target" },
	{ "Limiteur", "Rev limit" },
	{ "Niveau essence", "Fuel level" },
	{ "ALS restant", "ALS left" },
	{ "ALS coupure", "ALS cut" },
	{ "ALS avance", "ALS timing" },
	{ "Eau", "Coolant" },
	{ "Air admission", "Intake air" },
	{ "Temp huile", "Oil temp" },
	{ "Temp essence", "Fuel temp" },
	{ "Ambiante", "Ambient" },
	{ "Sortie turbo", "Turbo outlet" },
	{ "Temp boite", "Gearbox temp" },
	{ "Temp ECU", "ECU temp" },
	{ "Map ETB", "ETB map" },
	/* channel categories (ui_course_part.inc) and action / indicator groups (actions.c) */
	{ "Moteur", "Engine" },
	{ "Melange", "Mixture" },
	{ "Pression", "Pressure" },
	{ "Essence", "Fuel" },
	{ "Course", "Race" },
	{ "Compteurs", "Counters" },
	{ "Commandes Lua", "Lua commands" },
	{ "Clavier CAN", "CAN keypad" },
	{ "Toggles CAN", "CAN toggles" },
	/* actions and indicators (actions.c) */
	{ "ALS actif", "ALS active" },
	{ "ALS temps max", "ALS max time" },
	{ "Clavier 0", "Keypad 0" },
	{ "Clavier 1", "Keypad 1" },
	{ "Clavier 2", "Keypad 2" },
	{ "Clavier 3", "Keypad 3" },
	{ "Clavier 4", "Keypad 4" },
	{ "Clavier 5", "Keypad 5" },
	{ "Clavier 6", "Keypad 6" },
	{ "Clavier 7", "Keypad 7" },
	{ "Clavier 8", "Keypad 8" },
	{ "Clavier 9", "Keypad 9" },
	{ "Clavier 10", "Keypad 10" },
	{ "Clavier 11", "Keypad 11" },
	{ "Clavier 12", "Keypad 12" },
	{ "Clavier 13", "Keypad 13" },
	{ "Clavier 14", "Keypad 14" },
	{ "Clavier 15", "Keypad 15" },
	{ "Coupure", "Cut" },
	{ "Cruise arme", "Cruise armed" },
	{ "Cruise engage", "Cruise on" },
	{ "Cruise suspendu", "Cruise paused" },
	{ "Launch actif", "Launch active" },
	{ "Launch arme", "Launch armed" },
	{ "Liaison dash", "Dash link" },
	{ "Pompe", "Pump" },
	{ "RAZ conso A", "Reset fuel A" },
	{ "RAZ conso B", "Reset fuel B" },
	{ "RAZ conso C", "Reset fuel C" },
	{ "RAZ trims", "Reset trims" },
	{ "RAZ trip A", "Reset trip A" },
	{ "RAZ trip B", "Reset trip B" },
	{ "RAZ trip C", "Reset trip C" },
	{ "TC actif", "TC active" },
	{ "TC intervient", "TC acting" },
	{ "Ventilo 1", "Fan 1" },
	{ "Ventilo 2", "Fan 2" },
	/* default page names (settings.c) */
	{ "COURSE", "RACE" },
	/* status bar, DIAG (ui.c) */
	{ "LIEN", "LINK" },
	{ "Sombre", "Dark" },
	{ "Plat", "Flat" },
	{ "Pression %s", "Pressure %s" },
	{ "Melange AFR", "Mixture AFR" },
	{ "Melange lambda", "Mixture lambda" },
	{ "Stoech %.1f", "Stoich %.1f" },
	{ "Unites d'affichage (touche pour changer)", "Display units (tap to change)" },
	{ "Mode demo", "Demo mode" },
	{ "Valeurs simulees, sans ECU", "Simulated values, no ECU" },
	{ "Ou appui long sur une page\n(tuile ou fond vide)", "Or long press a page\n(tile or empty spot)" },
	{ "Modifier les pages", "Edit pages" },
	{ "Langue", "Language" },
	{ "aucune trame 0x360", "no 0x360 frame" },
	{ "(attente)", "(waiting)" },
	{ "aucun", "none" },
	{ "Carte : %s\n"
	  "ECU : Speeduino, broadcast CAN Haltech\n"
	  "Lecture seule : les boutons n'envoient rien\n"
	  "Liaison : %s\n"
	  "Trames recues %lu  %s",
	  "Board: %s\n"
	  "ECU: Speeduino, Haltech CAN broadcast\n"
	  "Read only: the buttons send nothing\n"
	  "Link: %s\n"
	  "Frames received %lu  %s" },
	{ "Carte : %s\n"
	  "Protocole ECU %u.%u  %s\n"
	  "Firmware ECU %lu   uptime %u s\n"
	  "Codes defaut (%u) : %s\n"
	  "Coupure essence %u   allumage %u\n"
	  "RX %lu   CRC %lu   compteur %lu\n"
	  "TX %lu   erreurs %lu  %s\n"
	  "Ventilos %s/%s  pompe %s  DFCO %s",
	  "Board: %s\n"
	  "ECU protocol %u.%u  %s\n"
	  "ECU firmware %lu   uptime %u s\n"
	  "Fault codes (%u): %s\n"
	  "Fuel cut %u   spark cut %u\n"
	  "RX %lu   CRC %lu   counter %lu\n"
	  "TX %lu   errors %lu  %s\n"
	  "Fans %s/%s  pump %s  DFCO %s" },
	/* DIAG, wireless link (radio_link.c) */
	{ "\nRadio : liaison OK  RSSI %d dBm  qualite %u %%\nPaquets %lu  perdus %lu  rejetes %lu  TX echecs %lu%s",
	  "\nRadio: link OK  RSSI %d dBm  quality %u %%\nPackets %lu  lost %lu  rejected %lu  TX failures %lu%s" },
	{ "\nRadio : %s", "\nRadio: %s" },
	{ "C6 sans firmware radio KLM", "C6 without the KLM radio firmware" },
	{ "peer ou cles manquants (klr set)", "peer or keys missing (klr set)" },
	{ "aucun paquet de la passerelle", "no packet from the gateway" },
	{ "  CONFIG PASSERELLE CHANGEE", "  GATEWAY CONFIG CHANGED" },
	{ "demarrage...", "starting..." },
	/* pages, tiles, edit mode (ui_course_part.inc) */
	{ "-- aucun --", "-- none --" },
	{ "-- vide --", "-- empty --" },
	{ "tr/min   limite %d", "rpm   limit %d" },
	{ "RPM\nx1000", "RPM\nx1000" },
	{ "Compte-tours rond", "Round rev counter" },
	{ "Compte-tours", "Rev counter" },
	{ "Rapport + vitesse", "Gear + speed" },
	{ "Texte : %s", "Text: %s" },
	{ "Voyant : %s", "Light: %s" },
	{ "Valeur", "Value" },
	{ "Voyant", "Light" },
	{ "Taille minimale", "Minimum size" },
	{ "Pas de place : deplace d'abord la tuile", "No room: move the tile first" },
	{ "Texte affiche (11 caracteres max, vide = automatique)", "Shown text (11 characters max, empty = automatic)" },
	{ "Texte", "Text" },
	{ "Largeur", "Width" },
	{ "Hauteur", "Height" },
	{ "Al. basse", "Lo alarm" },
	{ "Al. haute", "Hi alarm" },
	{ "Vider", "Clear" },
	{ "Suppr.", "Delete" },
	{ "Annuler", "Cancel" },
	{ "Valider", "OK" },
	{ "Bouton", "Button" },
	{ "Cadran rond (zones rouges = alarmes)", "Round dial (red zones = alarms)" },
	{ "Etat (voyant)", "State (light)" },
	{ "Tuile", "Tile" },
	{ "Bouton %d de la barre du bas", "Bottom bar button %d" },
	{ "Plus de place sur la page : supprime ou reduis une tuile.", "The page is full: delete or shrink a tile." },
	{ "Ajouter une jauge", "Add a gauge" },
	{ "Cadran rond", "Round dial" },
	{ "Barre RPM", "RPM bar" },
	{ "Nom de l'onglet (9 caracteres max, vide = nom d'origine)", "Tab name (9 characters max, empty = original name)" },
	{ "Defaut", "Default" },
	{ "Page %d : %s", "Page %d: %s" },
	{ "Renommer l'onglet", "Rename the tab" },
	{ "Page d'origine", "Original page" },
	{ "Page vide", "Empty page" },
	{ "Modele cadrans", "Gauges model" },
	{ "Barre d'origine", "Original bar" },
	{ "Fermer", "Close" },
	{ "+ Valeur", "+ Value" },
	{ "+ Bouton", "+ Button" },
	{ "+ Etat", "+ Light" },
	{ "+ Jauge", "+ Gauge" },
	{ "Fini", "Done" },
};

#define N ((int)(sizeof(TABLE) / sizeof(TABLE[0])))

static uint8_t s_lang = LANG_FR;
static tr_t s_sorted[N];
static bool s_ready;

static int cmp(const void* a, const void* b) {
	return strcmp(((const tr_t*)a)->fr, ((const tr_t*)b)->fr);
}

void lang_set(uint8_t lang) {
	s_lang = lang < LANG_COUNT ? lang : LANG_FR;
}

uint8_t lang_get(void) {
	return s_lang;
}

const char* T(const char* fr) {
	if (s_lang == LANG_FR || !fr || !fr[0]) {
		return fr;
	}
	if (!s_ready) {
		memcpy(s_sorted, TABLE, sizeof(TABLE));
		qsort(s_sorted, N, sizeof(tr_t), cmp);
		s_ready = true;
	}
	const tr_t key = { fr, NULL };
	const tr_t* hit = bsearch(&key, s_sorted, N, sizeof(tr_t), cmp);
	return hit ? hit->en : fr;
}

int lang_entry_count(void) {
	return N;
}

void lang_entry(int i, const char** fr, const char** en) {
	*fr = i >= 0 && i < N ? TABLE[i].fr : NULL;
	*en = i >= 0 && i < N ? TABLE[i].en : NULL;
}

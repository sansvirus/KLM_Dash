# KLM Dash

Firmware du tableau de bord KL Motorsport pour ECU epicEFI. Trois cartes sont supportées, choisies à la compilation (`menuconfig` → KLM Dash → Display board) :

| Carte | Écran | CAN | Fichier de config |
|---|---|---|---|
| **Waveshare ESP32-S3-Touch-LCD-7** | 7", 800×480, tactile | Transceiver TJA1051 intégré (GPIO19/20) | `sdkconfig.board.waveshare` |
| **Waveshare ESP32-P4-WIFI6-Touch-LCD-7B** | 7", 1024×600 MIPI-DSI 60 Hz, tactile | Transceiver TJA1051 intégré, connecteur CAN PH2.0 (GPIO22 TX / GPIO21 RX) | `sdkconfig.board.waveshare_p4` (puce rev 3.x) ou `sdkconfig.board.waveshare_p4_rev1` (puce rev 1.3) |
| **Guition JC8048W550** | 5", 800×480, tactile | **Transceiver externe 3,3 V** (SN65HVD230 ou équivalent) sur le connecteur P4 : broche 3 = GPIO17 (TX vers CTX), broche 4 = GPIO18 (RX vers CRX) | `sdkconfig.board.guition` |

Protocole CAN : **KLM_CAN_PROT** v1.3 (appelé « KLM Dash » jusqu'à la v1.2), défini dans le fork `sansvirus/epicefi_fw`, branche `feature/klm-dash-upstream`, fichiers `firmware/controllers/can/klm_can_prot.md` et `klm_can_prot.dbc`. Il sert au dash et à la boîte à boutons KLM : les boutons du dash prennent la couleur de l'état renvoyé par l'ECU (trame B+0x0F), boîte comprise.

## Structure

| Dossier | Contenu |
|---|---|
| `components/klm_protocol` | Décodage des 13 trames ECU → dash, encodage de la trame de commande, CRC8. En C portable, sans dépendance ESP-IDF |
| `test/` | Tests du protocole sur PC (`make -C test`) |
| `main/board_common.c` | Écran RGB et tactile GT911, communs aux deux cartes |
| `main/board_waveshare_lcd7.c` | Waveshare : expandeur CH422G (rétroéclairage, resets, sélection USB/CAN) |
| `main/board_guition_5in.c` | Guition : rétroéclairage GPIO2, tactile sur GPIO19/20 |
| `main/board_waveshare_p4_7b.c` | Waveshare P4 7B : écran EK79007 en MIPI-DSI, tactile GT911, rétroéclairage PWM GPIO32 (repris du BSP Waveshare 3.0.2) |
| `main/can_link.c` | TWAI à 500 kbit/s, réception, trame de commande à 20 Hz, récupération après bus-off |
| `main/dash_state.c` | État partagé entre la tâche CAN et l'interface (mutex) |
| `main/ui.c` | Interface LVGL 9 : 5 pages-grilles personnalisables, page DIAG et barre de boutons |
| `main/channels.c` | Catalogue des 40 valeurs affichables (nom, unité, couleur, plage, seuils par défaut) |
| `main/settings.c` | Réglages enregistrés en flash (NVS) : choix des 9 tuiles, seuils, mode démo |

## Build

La CI GitLab (`.gitlab-ci.yml`, runner Docker Linux, image `espressif/idf`) lance les tests du protocole, puis compile les cartes ESP32-S3 avec ESP-IDF v5.3.2 et la carte ESP32-P4 avec ESP-IDF v5.5.5 (version demandée par Waveshare), en deux variantes selon la révision de la puce. Elle vérifie aussi que la configuration propre à chaque puce est bien appliquée. Artefacts : `klm-dash-<carte>.bin` (image fusionnée). Un tag `vX.Y.Z` publie les images et `SHA256SUMS.txt` dans le projet public `kl-motorsport/KLM_Dash-releases`, lu par KLM Studio ; chaque modification de `presets/` sur `main` y publie aussi les « Dash prédéfinis » (`ci/gitlab_release.py`). Mise en place : `docs/gitlab.md` de KLM_Studio. L'ancien workflow GitHub (`.github/workflows/build.yml`) reste pour la transition.

Configuration : `sdkconfig.defaults` (commun) + `sdkconfig.defaults.esp32s3` ou `.esp32p4` (chargé automatiquement selon la puce) + `sdkconfig.board.*` (la carte).

En local :

```bash
make -C test                       # tests du protocole
idf.py -B build_waveshare -D SDKCONFIG=build_waveshare/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.board.waveshare" build
idf.py -B build_guition   -D SDKCONFIG=build_guition/sdkconfig   -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.board.guition" build
# ESP32-P4 (ESP-IDF 5.5.5) :
IDF_TARGET=esp32p4 idf.py -B build_p4 -D SDKCONFIG=build_p4/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.board.waveshare_p4" build
```
Les cartes S3 se compilent avec `IDF_TARGET=esp32s3` (ou `idf.py set-target esp32s3`) : la cible n'est plus écrite dans `sdkconfig.defaults`.

## Flash

Guition : port USB de la carte (pont CH340 sur UART0).

Waveshare P4 7B : port USB-C « USB TO UART ». Avant de flasher, vérifier la révision de la puce : `esptool.py --chip esp32p4 -p PORT chip_id` (ou la ligne `chip revision` au démarrage). v3.x → artefact `klm-dash-waveshare_p4`, v1.x → `klm-dash-waveshare_p4_rev1`. Les deux images ne sont pas interchangeables : la mauvaise ne démarre pas (sans rien abîmer).

Waveshare : le CAN et l'USB natif de l'ESP32-S3 partagent GPIO19/20. Au démarrage, le firmware passe la sortie EXIO5 du CH422G en mode CAN : l'USB natif n'est alors plus utilisable. Pour flasher, passer donc par le port USB-UART de la carte (UART0). Si la carte ne répond pas, maintenir BOOT pendant un reset.

## Utilisation

- **Navigation** : onglets en haut à gauche (5 pages personnalisables + DIAG), réagissent dès l'appui ; ou glisse latéralement. En haut à droite : état ECU (ECU OK / LIEN / ECU -- / DEMO), CEL, CUT.
- **Pages** : les 5 premières pages sont des grilles de 6 × 4 cases, toutes modifiables de la même façon. Par défaut elles reprennent les anciennes pages : COURSE (barre de régime, rapport, 9 tuiles), MODES (10 voyants ALS / launch / TC + 5 valeurs), TEMP (10 températures), EGT (8 EGT + max), CRUISE (état, consigne, vitesse, boutons cruise et PIT 2 / 3). DIAG reste fixe.
- **Modifier une page** : appui long sur une tuile (pas sur un bouton) ou sur un endroit vide de la page, ou page DIAG > « Modifier les pages ». En mode édition :
  - **glisser** une tuile la déplace ; elle se cale sur la grille, et revient à sa place si elle chevauche une autre ;
  - **toucher** une tuile ouvre ses réglages : choix par catégorie (pastilles en haut, grille de choix dessous), **Texte** (11 caractères, clavier à l'écran, « Auto » = nom d'origine), largeur et hauteur en cases, alarmes (valeurs), puis **Valider**, Annuler ou Suppr. ;
  - barre du haut : **<** / **>** changent de page sans quitter l'édition ; le **nom de la page** ouvre : **Renommer l'onglet** (9 caractères, « Defaut » = nom d'origine), **Page d'origine**, **Page vide**, **Barre du bas d'origine** ; puis **+ Valeur**, **+ Bouton**, **+ Etat** (voyant : ALS, launch, flat shift, TC, pit, map 2, DFCO, ventilos, pompe, coupure, CEL, shift light, liaison dash, état cruise), **+ RPM**, **+ Rapport**, **Fini** ;
  - **toucher un bouton de la barre du bas** ouvre le même écran : action, texte, puis **Valider** (ou Vider).
  Tout est gardé en flash. Les réglages des versions précédentes sont repris (la page COURSE déjà modifiée est conservée, les autres pages prennent leur disposition d'origine).
- **Actions des boutons** (barre du bas et boutons-tuiles) :
  - fonctions du dash : LAUNCH, ALS, TC, MAP 2, TC P- (presets 1 à 4), PIT 1 à 3 (maintenir), cruise ;
  - commandes **button box** de l'ECU (protocole v1.1) : trim TC + / − / 0 / presets, trim lambda, maps ETB 1–4, toggles CAN 1–16, blends VE / IGN / AFR / boost, commandes Lua 1–4, clavier CAN, RAZ des trips.
  Le bouton s'allume selon l'état renvoyé par l'ECU (toggles, blends, map ETB) et affiche la valeur concernée (trim lambda, map ETB, trim TC). Arrêt moteur, reboot et RAZ des compteurs totaux ne sont jamais proposés, et l'ECU les refuse de toute façon.
- **Alarme** : la tuile clignote en rouge.
- **Unités** (page DIAG, en bas à gauche) : **Pression** kPa / bar / psi (MAP, huile, essence, consigne boost ; la MAP reste une pression absolue), **Mélange** lambda / AFR, **Stoech** 14,7 (essence), 14,1 (E10), 9,8 (E85), 6,4 (méthanol) pour le calcul AFR. Les seuils d'alarme sont gardés en kPa et en lambda : changer d'unité ne les décale pas.
- **Simulateur dans le navigateur** : `tools/websim/build.sh` compile la vraie interface en WebAssembly (pip `ziglang`, LVGL 9.2.2) ; ouvrir `build_websim/index.html` via un petit serveur web (`python3 -m http.server -d build_websim`). Clic = toucher, appui long = mode édition, écrans 800 × 480 et 1024 × 600.
- **Aperçu sans écran** : `tools/preview/preview.sh` compile la vraie interface sur PC (LVGL 9.2.2, mode démo) et enregistre des captures 800 × 480 dans `build_preview/`.
- **ECU Speeduino (CAN, lecture seule)** : page DIAG > **ECU** = « Speeduino (CAN) ». Côté Speeduino, rien à modifier dans son code : dans TunerStudio, régler le broadcast CAN sur **Haltech** (500 kbit/s, cartes à CAN intégré : Teensy 3.5 / 4.1, STM32). Affiché : régime, MAP, papillon, pressions essence et huile, avance, lambda 1 et 2, vitesse, rapport, batterie, consigne de boost, températures eau / air / essence. Absent du broadcast Speeduino, donc « -- » : EGT, temp huile, limiteur, voyants d'état. Le dash n'envoie **rien** sur ce bus : les boutons n'ont pas d'effet. Décodage : `components/klm_protocol/speeduino_can.c` (encodage repris de `comms_CAN.cpp` de Speeduino, commit b186186), test `test/test_speeduino.c`. La trame 0x369 est ignorée : Speeduino l'émet sans contenu propre.
- **Logo au démarrage** : logo KL Motorsport sur fond noir avec une barre jaune-rouge, puis fondu vers les pages dès que l'ECU répond (au moins 1,2 s, au plus 2 s). Source : `assets/kl_motorsport_logo_source.png` ; pour changer de logo, remplacer ce fichier puis lancer `python3 tools/logo/make_logo.py` (Pillow + numpy) qui régénère `main/boot_logo.c` pour les deux tailles d'écran. Par défaut la plaque blanche du logo est retirée ; `--keep-plate` la garde.
- **Voyant sur une tuile** : dans les réglages d'une tuile de valeur, **Voyant** fait passer la liste de gauche sur les états (ventilos, pompe, ALS, TC, cruise...) ; le voyant choisi s'allume en couleur dans le coin haut-droit de la tuile. « -- aucun -- » le retire.
- **Style** (page DIAG) : **Relief** (reflet en dégradé et arête lumineuse sur tuiles et boutons, par défaut) ou **Plat** si tu veux gagner un peu de FPS.
- **Mode démo** (page DIAG) : anime toutes les valeurs sans ECU, pour tester le design. La pastille ECU affiche DEMO tant qu'il est actif.


## Réglages côté ECU (TunerStudio)

- `CAN dash type` = **KL Motorsport Dash**, base ID 0 (= 0x640), bus CAN 1.
- Affecter les entrées `KLM CAN …` (`KLM_CAN_IN_x`) aux fonctions :

| Bit | Bouton du dash | Champ TunerStudio | Réglage conseillé |
|---|---|---|---|
| 0 | LAUNCH | `launchActivatePin` | mode d'activation Switch Input |
| 1 | ALS | `ALSActivatePin` | mode d'activation Switch Input |
| 2 | TC | `tractionControlSwitchPin` | **Enabled while held**, car le dash envoie un niveau, pas un appui |
| 3, 4, 5 | PIT, PIT 2, PIT 3 | `pitLimiter1Pin` à `pitLimiter3Pin` | |
| 6 | MAP 2 | `tableSwitch` des blends VE et avance | |
| 7 à 12 | Cruise ON, SET, RES, +, −, OFF | `cruiseControl*Pin` | |

- Les presets du bouton TC P1 à P4 utilisent `canBoxTracTrim1` à `canBoxTracTrim4`.
- Les commandes button box (protocole v1.1) demandent le firmware ECU à partir du commit `2f10be8`. Les toggles CAN 1–16 et les bits du clavier ne font quelque chose que si le tune ou un script Lua les utilise.

Le contour de chaque bouton indique l'état côté ECU :
- vert : l'ECU confirme ;
- orange : le dash commande, mais l'ECU ne le montre pas (entrée non affectée ou liaison coupée) ;
- gris : bouton inactif.

## Points à valider sur la carte

Waveshare P4 7B : compilé en CI, pas encore testé sur la carte. Tout vient du BSP officiel Waveshare 3.0.2 et de leur exemple TWAI : contrôleur EK79007, 2 voies DSI à 1 Gbit/s, alimentation DPHY par LDO 3 à 2,5 V, reset écran GPIO33, rétroéclairage GPIO32 (PWM inversé), tactile GT911 en 0x5D ou 0x14 sur SDA 7 / SCL 8 avec axes X et Y inversés, CAN TX GPIO22 / RX GPIO21.

Guition : brochage et timings repris de la discussion Arduino_GFX n°532 et du fichier ESPHome `guition-esp32-jc8048w550.yaml`, concordants ; non vérifiés sur la carte. Le connecteur P4 pour le CAN vient d'un tableau de brochage publié sur le forum ESP32.

Waveshare : ces points viennent de la doc Waveshare et de la page NuttX de la carte, mais n'ont pas encore été vérifiés sur le matériel :
- les timings de l'écran (16 MHz, 4/8/8, 4/8/8, PCLK sur front descendant) ;
- les adresses du CH422G (0x24 / 0x38) et la séquence de reset du GT911 (adresse 0x5D) ;
- la polarité de EXIO5 (doc Waveshare : niveau haut = CAN).

Les seuils d'alarme par défaut sont dans `channels.c` (eau > 105 °C, huile < 100 kPa au-dessus de 1500 tr/min, batterie < 12 V, EGT > 950 °C…). Ils se règlent tuile par tuile sur le dash.

# KLM Dash

Firmware du tableau de bord KL Motorsport pour ECU epicEFI. Deux cartes sont supportées, choisies à la compilation (`menuconfig` → KLM Dash → Display board) :

| Carte | Écran | CAN | Fichier de config |
|---|---|---|---|
| **Waveshare ESP32-S3-Touch-LCD-7** | 7", 800×480, tactile | Transceiver TJA1051 intégré (GPIO19/20) | `sdkconfig.board.waveshare` |
| **Guition JC8048W550** | 5", 800×480, tactile | **Transceiver externe 3,3 V** (SN65HVD230 ou équivalent) sur le connecteur P4 : broche 3 = GPIO17 (TX vers CTX), broche 4 = GPIO18 (RX vers CRX) | `sdkconfig.board.guition` |

Protocole CAN : « KLM Dash » v1.0, défini dans le fork `sansvirus/epicefi_fw`, branche `feature/klm-dash-can`, fichiers `firmware/controllers/can/klm_dash.md` et `klm_dash.dbc`.

## Structure

| Dossier | Contenu |
|---|---|
| `components/klm_protocol` | Décodage des 13 trames ECU → dash, encodage de la trame de commande, CRC8. En C portable, sans dépendance ESP-IDF |
| `test/` | Tests du protocole sur PC (`make -C test`) |
| `main/board_common.c` | Écran RGB et tactile GT911, communs aux deux cartes |
| `main/board_waveshare_lcd7.c` | Waveshare : expandeur CH422G (rétroéclairage, resets, sélection USB/CAN) |
| `main/board_guition_5in.c` | Guition : rétroéclairage GPIO2, tactile sur GPIO19/20 |
| `main/can_link.c` | TWAI à 500 kbit/s, réception, trame de commande à 20 Hz, récupération après bus-off |
| `main/dash_state.c` | État partagé entre la tâche CAN et l'interface (mutex) |
| `main/ui.c` | Interface LVGL 9 : pages COURSE, MODES, TEMP, EGT, CRUISE, DIAG et barre de boutons |
| `main/channels.c` | Catalogue des 40 valeurs affichables (nom, unité, couleur, plage, seuils par défaut) |
| `main/settings.c` | Réglages enregistrés en flash (NVS) : choix des 9 tuiles, seuils, mode démo |

## Build

La CI GitHub Actions (`.github/workflows/build.yml`) lance les tests du protocole, puis compile les deux cartes avec ESP-IDF v5.3.2. Les binaires sont publiés en artefacts `klm-dash-waveshare` et `klm-dash-guition`.

En local :

```bash
make -C test                       # tests du protocole
idf.py -B build_waveshare -D SDKCONFIG=build_waveshare/sdkconfig -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.board.waveshare" build
idf.py -B build_guition   -D SDKCONFIG=build_guition/sdkconfig   -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.board.guition" build
```

## Flash

Guition : port USB de la carte (pont CH340 sur UART0).

Waveshare : le CAN et l'USB natif de l'ESP32-S3 partagent GPIO19/20. Au démarrage, le firmware passe la sortie EXIO5 du CH422G en mode CAN : l'USB natif n'est alors plus utilisable. Pour flasher, passer donc par le port USB-UART de la carte (UART0). Si la carte ne répond pas, maintenir BOOT pendant un reset.

## Utilisation

- **Navigation** : onglets en haut à gauche (COURSE, MODES, TEMP, EGT, CRUISE, TABLES, DIAG), réagissent dès l'appui ; ou glisse latéralement. En haut à droite : état ECU (ECU OK / LIEN / ECU -- / DEMO), CEL, CUT.
- **Page COURSE** : grille de 6 × 4 cases. Par défaut : barre de régime (vert, orange à 1500 tr/min du limiteur, rouge clignotant au shift light), rapport et vitesse, puis 9 tuiles.
- **Modifier la page COURSE** : appui long sur une tuile (pas sur un bouton), ou page DIAG > « Modifier COURSE ». En mode édition :
  - **glisser** une tuile la déplace ; elle se cale sur la grille, et revient à sa place si elle chevauche une autre ;
  - **toucher** une tuile ouvre ses réglages : choix par catégorie (pastilles en haut, grille de choix dessous), **Texte** (11 caractères, clavier à l'écran, « Auto » = nom d'origine), largeur et hauteur en cases, alarmes (valeurs), puis **Valider**, Annuler ou Suppr. ;
  - barre du haut : **+ Valeur**, **+ Bouton**, **+ RPM**, **+ Rapport**, **Defaut** (disposition d'origine), **Fini** ;
  - **toucher un bouton de la barre du bas** ouvre le même écran : action, texte, puis **Valider** (ou Vider).
  Tout est gardé en flash. Une disposition de l'ancienne version (9 tuiles) est reprise automatiquement.
- **Actions des boutons** (barre du bas et boutons-tuiles) :
  - fonctions du dash : LAUNCH, ALS, TC, MAP 2, TC P- (presets 1 à 4), PIT 1 à 3 (maintenir), cruise ;
  - commandes **button box** de l'ECU (protocole v1.2) : trim TC + / − / 0 / presets, trim lambda, maps ETB 1–4, toggles CAN 1–16, blends VE / IGN / AFR / boost, commandes Lua 1–4, clavier CAN, RAZ des trips.
  Le bouton s'allume selon l'état renvoyé par l'ECU (toggles, blends, map ETB) et affiche la valeur concernée (trim lambda, map ETB, trim TC). Arrêt moteur, reboot et RAZ des compteurs totaux ne sont jamais proposés, et l'ECU les refuse de toute façon.
- **Alarme** : la tuile clignote en rouge.
- **Mode démo** (page DIAG) : anime toutes les valeurs sans ECU, pour tester le design. La pastille ECU affiche DEMO tant qu'il est actif.

### Page TABLES : édition VE / avance et autotune LTFT (protocole v1.1)

- **VE / AVANCE / LTFT** : choix de la table. La première ouverture lit la table dans l'ECU (« Lecture de la table x/32 lignes », environ 1,5 s pour une 32×32).
- La grille montre 10 colonnes × 8 lignes (charge haute en haut). Flèches : déplacer la fenêtre. **Suivre** : la fenêtre suit le moteur.
- Contour blanc = case où tourne le moteur. Contour cyan = case choisie (touche-la). Chiffres orange = écriture envoyée, pas encore confirmée par l'ECU.
- **+ / −** : modifie la case du **pas** affiché (VE 0,1 / 0,5 / 1 / 2 %, avance 0,25 / 0,5 / 1 / 2 °). **Zone 3x3** : applique le pas à la case et à ses 8 voisines.
  L'effet est immédiat, en RAM. L'ECU refuse plus de 10 % (VE) ou 5 ° (avance) d'écart par écriture, et toute valeur hors limites ; la case revient alors à la valeur de l'ECU.
- **Sauver** (avec confirmation) : demande à l'ECU d'écrire la tune en flash ; il le fait dès que c'est possible (moteur arrêté sur la plupart des MCU). Sans Sauver, tout est perdu à la coupure.
- **LTFT** (autotune VE) : corrections apprises par l'ECU (rouge = il ajoute de l'essence, bleu = il en retire), relues toutes les 2 s.
  - **Apprendre** : l'ECU apprend les corrections. Il faut une sonde large bande et la boucle fermée active dans l'ECU.
  - **Corriger** : l'ECU applique les corrections apprises par-dessus la VE.
  - **Appliquer à la VE** (moteur arrêté depuis 10 s, avec confirmation) : reporte les corrections dans la VE et les remet à zéro. Penser à **Sauver** ensuite.
  - **Remettre à 0** : efface les corrections apprises.
- Si TunerStudio écrit dans la tune pendant ce temps, le dash relit automatiquement ses tables.
- En **mode démo**, la page parle à une ECU simulée (tables 16×16, apprentissage LTFT factice) : tout se teste sans ECU.

Couleurs des catégories : moteur bleu, mélange violet, pressions vert-bleu, températures ambre, électrique gris, ALS corail, carburant vert.

## Réglages côté ECU (TunerStudio)

- `CAN dash type` = **KL Motorsport Dash**, base ID 0 (= 0x640), bus CAN 1.
- Affecter les entrées `KLM_DASH_IN_x` aux fonctions :

| Bit | Bouton du dash | Champ TunerStudio | Réglage conseillé |
|---|---|---|---|
| 0 | LAUNCH | `launchActivatePin` | mode d'activation Switch Input |
| 1 | ALS | `ALSActivatePin` | mode d'activation Switch Input |
| 2 | TC | `tractionControlSwitchPin` | **Enabled while held**, car le dash envoie un niveau, pas un appui |
| 3, 4, 5 | PIT, PIT 2, PIT 3 | `pitLimiter1Pin` à `pitLimiter3Pin` | |
| 6 | MAP 2 | `tableSwitch` des blends VE et avance | |
| 7 à 12 | Cruise ON, SET, RES, +, −, OFF | `cruiseControl*Pin` | |

- Les presets du bouton TC P1 à P4 utilisent `canBoxTracTrim1` à `canBoxTracTrim4`.
- `KLM Dash tune access` : **Full** (édition, sauvegarde, LTFT), **Read only** (consultation) ou **Off**. Il faut le firmware ECU de la branche `feature/klm-dash-can` à partir du commit `a488f15` (protocole v1.1).
- Les commandes button box (protocole v1.2) demandent le firmware ECU à partir du commit `1afbc90`. Les toggles CAN 1–16 et les bits du clavier ne font quelque chose que si le tune ou un script Lua les utilise.

Le contour de chaque bouton indique l'état côté ECU :
- vert : l'ECU confirme ;
- orange : le dash commande, mais l'ECU ne le montre pas (entrée non affectée ou liaison coupée) ;
- gris : bouton inactif.

## Points à valider sur la carte

Guition : brochage et timings repris de la discussion Arduino_GFX n°532 et du fichier ESPHome `guition-esp32-jc8048w550.yaml`, concordants ; non vérifiés sur la carte. Le connecteur P4 pour le CAN vient d'un tableau de brochage publié sur le forum ESP32.

Waveshare : ces points viennent de la doc Waveshare et de la page NuttX de la carte, mais n'ont pas encore été vérifiés sur le matériel :
- les timings de l'écran (16 MHz, 4/8/8, 4/8/8, PCLK sur front descendant) ;
- les adresses du CH422G (0x24 / 0x38) et la séquence de reset du GT911 (adresse 0x5D) ;
- la polarité de EXIO5 (doc Waveshare : niveau haut = CAN).

Les seuils d'alarme par défaut sont dans `channels.c` (eau > 105 °C, huile < 100 kPa au-dessus de 1500 tr/min, batterie < 12 V, EGT > 950 °C…). Ils se règlent tuile par tuile sur le dash.

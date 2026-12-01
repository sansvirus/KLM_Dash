# KLM Dash

Firmware du tableau de bord KL Motorsport pour ECU epicEFI, sur **Waveshare ESP32-S3-Touch-LCD-7** (écran tactile 800×480, CAN TJA1051 intégré).

Protocole CAN : « KLM Dash » v1.0, défini dans le fork `sansvirus/epicefi_fw`, branche `feature/klm-dash-can`, fichiers `firmware/controllers/can/klm_dash.md` et `klm_dash.dbc`.

## Structure

| Dossier | Contenu |
|---|---|
| `components/klm_protocol` | Décodage des 13 trames ECU → dash, encodage de la trame de commande, CRC8. En C portable, sans dépendance ESP-IDF |
| `test/` | Tests du protocole sur PC (`make -C test`) |
| `main/board.c` | Carte Waveshare : I2C, expandeur CH422G, écran RGB, tactile GT911 |
| `main/can_link.c` | TWAI à 500 kbit/s, réception, trame de commande à 20 Hz, récupération après bus-off |
| `main/dash_state.c` | État partagé entre la tâche CAN et l'interface (mutex) |
| `main/ui.c` | Interface LVGL 9 : pages COURSE, ALS / LAUNCH, TEMP, EGT, CRUISE, DIAG et barre de boutons |

## Build

La CI GitHub Actions (`.github/workflows/build.yml`) lance les tests du protocole, puis compile avec ESP-IDF v5.3.2. Les binaires sont publiés en artefact.

En local :

```bash
make -C test                       # tests du protocole
idf.py set-target esp32s3 build    # firmware
```

## Flash

Le CAN et l'USB natif de l'ESP32-S3 partagent GPIO19/20. Au démarrage, le firmware passe la sortie EXIO5 du CH422G en mode CAN : l'USB natif n'est alors plus utilisable. Pour flasher, passer par le port USB-UART de la carte (UART0). Si la carte ne répond pas, maintenir BOOT pendant un reset.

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

Le contour de chaque bouton indique l'état côté ECU :
- vert : l'ECU confirme ;
- orange : le dash commande, mais l'ECU ne le montre pas (entrée non affectée ou liaison coupée) ;
- gris : bouton inactif.

## Points à valider sur la carte

Ces points viennent de la doc Waveshare et de la page NuttX de la carte, mais n'ont pas encore été vérifiés sur le matériel :
- les timings de l'écran (16 MHz, 4/8/8, 4/8/8, PCLK sur front descendant) ;
- les adresses du CH422G (0x24 / 0x38) et la séquence de reset du GT911 (adresse 0x5D) ;
- la polarité de EXIO5 (doc Waveshare : niveau haut = CAN).

Les seuils d'alarme (eau > 105 °C, huile < 100 kPa au-dessus de 1500 tr/min, batterie < 12 V, EGT > 950 °C) sont fixés dans `ui.c` pour la V1.

# KLM Dash: wireless link through the ESP32-C6 (test branch `test/radio-c6`)

Status: **builds, tested on the PC, not tested on hardware.**

```
ECU ──CAN── [KLM gateway, role=ecu] ~~ ESP-NOW (encrypted) ~~ [ESP32-C6] ──SDIO── [ESP32-P4: KLM Dash]
```

The ESP32-C6 already fitted to the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B plays the part of the
dash-side gateway: no second gateway, no CAN wiring at the dash. The protocol stays CAN: the radio
carries the ECU's CAN frames (gateway radio format 2, `specs/klm_dash_wireless_gateway_v1.md`), and
KLM Dash decodes them exactly as if they had come from the wire.

| Part | Where | Role |
|---|---|---|
| C6 firmware | `c6_radio/` | ESP-Hosted 3.1.0 co-processor (SDIO) + ESP-NOW modem. Forwards packets from the gateway as they are, sends the P4's packets. Decodes nothing. |
| Radio format | `components/klm_protocol/radio_format.c` | Packet build/parse, sequence, link lost after 300 ms, 1 s quality, 10 ms grouping, 100 ms keepalive. 78 PC checks (`test/test_radio.c`). |
| P4 side | `main/radio_link.c` | ESP-Hosted host (SDIO), feeds `dash_state_on_frame()`, sends the command frame by radio, `klr` console, DIAG block. |
| Messages P4 ↔ C6 | `components/klm_radio_msg/include/klm_radio_msg.h` | CONFIG / TX / HELLO, RX / STATUS over ESP-Hosted's peer data channel. |

Radio off by default: a dash that has not been told `source=radio` behaves as before and never
starts the SDIO link.

## 1. Flash the C6 (once)

Replaces the Waveshare factory firmware of the C6 (ESP-Hosted for Wi-Fi). Keep a copy first if you
want to go back: `esptool --chip esp32c6 -p COMx read-flash 0 0x400000 c6_factory.bin`.

Waveshare procedure (ESP32-P4-WIFI6 FAQ; the 7B has the same "ESP32-C6 UART Terminal" for this
purpose, pin labels to be read on the board):

1. Power off. Short **IO9 to GND** on the C6 programming port.
2. USB-TTL adapter 3.3 V on the C6 port: adapter TX → C6 RXD, adapter RX → C6 TXD, GND → GND.
3. **Hold BOOT** while powering the board, so the P4 does not drive the C6's reset.
4. Flash:
   ```
   esptool --chip esp32c6 -p COMx -b 460800 write-flash 0x0 klm-c6-radio.bin
   ```
   (`write_flash` with esptool v4.) Remove the IO9-GND link and power cycle.

## 2. Pair with the ECU-side gateway

On the dash, console on the USB-UART port (115200), one line per command, answer `KLR {json}`:

```
klr info                       → c6_mac = the MAC to give the gateway as its peer
```

On the ECU-side gateway (`kls`, see the gateway spec §6):

```
kls genkeys                    → pmk, lmk
kls set role=ecu peer=<c6_mac> profiles=klm_dash channel=1
kls reboot
kls info                       → mac (the gateway's)
```

On the dash:

```
klr set source=radio channel=1 peer=<gateway mac> pmk=<pmk> lmk=<lmk>
klr reboot
klr info                       → "c6":true, "radio":true, "link":true
```

`source=can` goes back to the wire. Channel, peer and keys apply at once; changing the source
needs `klr reboot` (the SDIO link starts at boot only). Keys are never sent back.

DIAG page: an extra "Radio" block with RSSI, quality over 1 s, packets, lost, rejected, TX failures,
and "GATEWAY CONFIG CHANGED" if the gateway's routing fingerprint changes while linked.

## 3. To check on the bench (not done)

1. **Byte order of the u16 fields** (sequence, frame header): the spec does not state it, little
   endian is assumed (`RADIO_LE` in `radio_format.c`). If `klr info` shows `rejected` climbing
   and `packets` at 0 with the gateway's `link=true`, it is this: set `RADIO_LE 0`.
2. `klr info` after boot: `"c6":true`. `false` with `err` ≠ 0 = the C6 still runs another firmware,
   or the ESP-Hosted versions differ (C6 and P4 are both built on esp-hosted-mcu 47edd5e).
3. Gateway `kls info` on the ECU side: `link=true`. The dash's packets carry routing fingerprint 0,
   so `peer_cfg_mismatch=true` there is expected (traffic still passes, spec §3).
4. Command frame B+0x10 at 20 Hz reaches the ECU (cruise / launch buttons).
5. An unencrypted packet sent with the gateway's MAC must be dropped (spec §5, untested on both sides).
6. microSD: the C6 and the TF slot share the P4's SDMMC controller; KLM Dash does not use the
   card today.

## Build

```
cd c6_radio && idf.py set-target esp32c6 && idf.py build      # ESP-IDF 5.5.5
cd build && esptool --chip esp32c6 merge-bin -o klm-c6-radio.bin @flash_args
```

CI builds it as `klm-c6-radio.bin` (release asset, separate from the `klm-dash-<board>.bin`
images that KLM Studio flashes).

# KLM Dash on a phone (web app, Bluetooth LE)

Status: **builds, checked on the PC (see "What was checked"), not tested on a phone or a car.**

```
ECU ──CAN── [KLM gateway, role=ecu, ble=1] ~~ Bluetooth LE (paired, 6-digit PIN) ~~ phone: KLM Dash app
```

The app is the dash's real interface (`main/ui.c` and the same decoders, compiled to WebAssembly,
like `tools/websim`) fed by the ECU-side KLM gateway over Bluetooth. Android phones cannot
receive ESP-NOW, hence Bluetooth on the gateway (`gw_ble.c` in KLM_ESP_CAN_Gateway).

- **Android + Chrome only.** Web Bluetooth is not available on iPhone (Safari) nor in Firefox.
- The page must be served over **HTTPS** (GitHub Pages: workflow `phoneapp.yml`, manual run).
- Once opened, Chrome's menu "Add to home screen" installs it; it then also works without network
  (offline copy, `sw.js`).

## Use

1. Gateway, ECU side (console 115200 or KLM Studio):
   `kls set ble=1 ble_pin=123456` then `kls reboot`. Pick your own 6 digits; changing the PIN
   forgets the phones already paired.
2. Phone: open the app, **Connecter**, choose `KLM-GW-xxxx`, enter the PIN when Android asks.
3. Status in the side panel: "En direct" + link quality, "Pas de données" (gateway reached but
   nothing on CAN), "Liaison perdue" (automatic reconnection).

The app starts **without data** ("--"), never with fake values. **Démo** (red when on) shows the
animated demo; the dash then also shows its "DEMO" badge.

**Commands to the ECU** (cruise, launch, pit...): off on both sides by default. They need
`ble_write=1` on the gateway AND the **Commandes ECU** button in the app (with a confirmation). They
go through the gateway's routing table, like the radio: only the dash's command frame B+0x10 for
the `klm_dash` profile, forbidden IDs blocked.

Screen kept on while connected (Wake Lock). **Plein écran** also locks landscape.

## Build

```
tools/phoneapp/build.sh        # needs python3 + pip install ziglang; output in build_phoneapp/
cd build_phoneapp && python3 -m http.server 8000   # http://localhost:8000 (Bluetooth works on localhost too)
```

## What was checked (on the PC)

- Packets built with the **gateway's own** `gw_packet.c`, carrying real KLM Dash fast frames (real
  CRC8, live counter), fed into the app's WebAssembly with the same calls as the page: 300 packets,
  0 lost, 0 rejected, screen shows the last RPM (6880) and MAP 1.01 bar; a replayed packet is
  rejected; link lost after 300 ms of silence.
- Command packets produced by the app, checked with the **gateway's** `gw_pkt_parse` +
  `gw_routes_radio_to_can` (klm_dash profile): 8 in 400 ms (20 Hz), ID 0x650, accepted, urgent.
- Page opened in headless Chrome at 915×412 (landscape) and 412×915 (portrait): no script error,
  layout as intended, the "no Bluetooth" message when Web Bluetooth is missing.

## To check on a phone (not done)

1. Pairing: Android must show the PIN dialog when the app reads the info characteristic. If not,
   pair once from Android's Bluetooth settings, then connect from the app.
2. Bluetooth MTU: the gateway fits its packets in what was negotiated (`kls stats` → `ble_mtu`). At
   the 23-byte minimum, one frame per notification: watch `ble_tx_drop`.
3. Bluetooth + ESP-NOW on the same gateway (a dash-side gateway AND a phone at the same time).
4. Screen kept on and reconnection after the phone locks or the gateway reboots.

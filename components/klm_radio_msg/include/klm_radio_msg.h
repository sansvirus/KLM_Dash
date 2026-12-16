#pragma once
/*
 * Messages between the P4 (KLM Dash) and its ESP32-C6 co-processor (c6_radio firmware), carried
 * by ESP-Hosted's peer data channel (SDIO). The C6 is a thin ESP-NOW modem: it never decodes the
 * gateway radio format; sequence, link and grouping logic run on the P4 (klm_protocol/radio_format.c, tested on
 * the PC). Shared by both firmwares, change both together.
 */
#include <stdint.h>

#define KLM_RADIO_MSG_VERSION 1

/* P4 -> C6 */
#define KLM_MSG_CONFIG 0x4B01u   /* klm_radio_config_t: start or restart the radio */
#define KLM_MSG_TX 0x4B02u       /* one radio packet (gateway format) for the peer */
#define KLM_MSG_HELLO 0x4B03u    /* empty: ask for a status now */
/* C6 -> P4 */
#define KLM_MSG_RX 0x4B11u       /* klm_radio_rx_hdr_t + the packet received from the peer */
#define KLM_MSG_STATUS 0x4B12u   /* klm_radio_status_t, once a second and after HELLO/CONFIG */

typedef struct __attribute__((packed)) {
	uint8_t version;      /* KLM_RADIO_MSG_VERSION */
	uint8_t channel;      /* Wi-Fi channel 1..13, same on both gateways */
	uint8_t peer_mac[6];  /* MAC of the ECU-side gateway */
	uint8_t pmk[16];
	uint8_t lmk[16];
} klm_radio_config_t;

typedef struct __attribute__((packed)) {
	int8_t rssi;          /* dBm */
	uint8_t reserved;
} klm_radio_rx_hdr_t;

#define KLM_RADIO_ST_STARTED 0x01   /* ESP-NOW up with the configured peer and keys */
#define KLM_RADIO_ST_NO_CONFIG 0x02 /* waiting for KLM_MSG_CONFIG */
#define KLM_RADIO_ST_ERROR 0x04     /* the last start failed, see last_err */

typedef struct __attribute__((packed)) {
	uint8_t version;      /* KLM_RADIO_MSG_VERSION */
	uint8_t flags;        /* KLM_RADIO_ST_* */
	uint8_t own_mac[6];   /* STA MAC of the C6: the "peer" to enter on the ECU-side gateway */
	uint8_t channel;
	uint8_t reserved;
	int32_t last_err;     /* esp_err_t of the last failed start, 0 if none */
	uint32_t rx_packets;  /* from the peer, forwarded to the P4 */
	uint32_t rx_other;    /* from another MAC, dropped */
	uint32_t tx_ok;
	uint32_t tx_fail;     /* no MAC-level ack from the peer */
	uint32_t host_drops;  /* RX queue full, packet not forwarded */
	uint32_t fw_build;    /* firmware build number */
} klm_radio_status_t;

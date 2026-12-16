/*
 * KLM Dash radio co-processor (ESP32-C6 of the Waveshare ESP32-P4 boards).
 *
 * ESP-Hosted co-processor (SDIO link to the P4) plus an ESP-NOW modem:
 *  - the P4 sends KLM_MSG_CONFIG (channel, gateway MAC, PMK, LMK): the radio (re)starts with
 *    that single encrypted peer;
 *  - every ESP-NOW packet from that MAC goes to the P4 as KLM_MSG_RX with its RSSI, untouched;
 *  - every KLM_MSG_TX from the P4 goes to the peer as one ESP-NOW packet;
 *  - KLM_MSG_STATUS once a second.
 * The gateway radio format is decoded only on the P4 (components/klm_protocol/radio_format.c).
 * Nothing is stored: the P4 owns the configuration and sends it at each boot.
 */
#include <string.h>

#include "eh_cp.h"
#include "eh_cp_feat_peer_data.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "klm_radio_msg.h"
#include "nvs_flash.h"

#define FW_BUILD 1
#define RX_QUEUE_LEN 32
#define TX_QUEUE_LEN 32
#define PKT_MAX 250 /* gateway format limit, under ESP_NOW_MAX_DATA_LEN */

static const char* TAG = "klm_c6";

typedef struct {
	uint8_t len;
	int8_t rssi;
	uint8_t data[PKT_MAX];
} pkt_t;

static QueueHandle_t s_rx_q, s_tx_q;
static SemaphoreHandle_t s_lock;
static klm_radio_config_t s_cfg, s_pending;
static volatile bool s_cfg_pending;
static klm_radio_status_t s_st;
static bool s_wifi_up;

/* ---------------------------------------------------------------- ESP-NOW callbacks (Wi-Fi task) */

static void on_recv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
	if (!(s_st.flags & KLM_RADIO_ST_STARTED) || memcmp(info->src_addr, s_cfg.peer_mac, 6) != 0) {
		s_st.rx_other++;
		return;
	}
	if (len <= 0 || len > PKT_MAX) {
		return;
	}
	pkt_t p = {.len = (uint8_t)len, .rssi = info->rx_ctrl ? (int8_t)info->rx_ctrl->rssi : 0};
	memcpy(p.data, data, (size_t)len);
	if (xQueueSend(s_rx_q, &p, 0) != pdTRUE) {
		s_st.host_drops++;
	}
}

static void on_sent(const esp_now_send_info_t* info, esp_now_send_status_t status) {
	(void)info;
	if (status == ESP_NOW_SEND_SUCCESS) {
		s_st.tx_ok++;
	} else {
		s_st.tx_fail++;
	}
}

/* ---------------------------------------------------------------- radio start */

static esp_err_t radio_start(const klm_radio_config_t* c) {
	if (c->channel < 1 || c->channel > 13) {
		return ESP_ERR_INVALID_ARG;
	}
	s_st.flags &= (uint8_t)~KLM_RADIO_ST_STARTED;
	esp_now_deinit(); /* harmless when not started */
	esp_err_t e = esp_wifi_set_channel(c->channel, WIFI_SECOND_CHAN_NONE);
	if (e == ESP_OK) e = esp_now_init();
	if (e == ESP_OK) e = esp_now_register_recv_cb(on_recv);
	if (e == ESP_OK) e = esp_now_register_send_cb(on_sent);
	if (e == ESP_OK) e = esp_now_set_pmk(c->pmk);
	if (e == ESP_OK) {
		esp_now_peer_info_t peer = {.channel = c->channel, .ifidx = WIFI_IF_STA, .encrypt = true};
		memcpy(peer.peer_addr, c->peer_mac, 6);
		memcpy(peer.lmk, c->lmk, ESP_NOW_KEY_LEN);
		e = esp_now_add_peer(&peer);
	}
	if (e != ESP_OK) {
		esp_now_deinit();
		return e;
	}
	s_cfg = *c;
	s_st.channel = c->channel;
	s_st.flags |= KLM_RADIO_ST_STARTED;
	return ESP_OK;
}

static void send_status(void) {
	klm_radio_status_t st = s_st;
	st.version = KLM_RADIO_MSG_VERSION;
	st.fw_build = FW_BUILD;
	eh_cp_feat_peer_data_send(KLM_MSG_STATUS, (const uint8_t*)&st, sizeof(st));
}

/* ---------------------------------------------------------------- messages from the P4 (ESP-Hosted task) */

static void on_config(uint32_t id, const uint8_t* d, size_t len, void* ctx) {
	(void)id;
	(void)ctx;
	if (len != sizeof(klm_radio_config_t) || d[0] != KLM_RADIO_MSG_VERSION) {
		ESP_LOGW(TAG, "config refused (len %u, version %u)", (unsigned)len, len ? d[0] : 0);
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	memcpy(&s_pending, d, sizeof(s_pending));
	s_cfg_pending = true; /* applied by the radio task, not in the transport's context */
	xSemaphoreGive(s_lock);
}

static void on_tx(uint32_t id, const uint8_t* d, size_t len, void* ctx) {
	(void)id;
	(void)ctx;
	if (len == 0 || len > PKT_MAX) {
		return;
	}
	pkt_t p = {.len = (uint8_t)len};
	memcpy(p.data, d, len);
	if (xQueueSend(s_tx_q, &p, 0) != pdTRUE) {
		s_st.tx_fail++;
	}
}

static void on_hello(uint32_t id, const uint8_t* d, size_t len, void* ctx) {
	(void)id;
	(void)d;
	(void)len;
	(void)ctx;
	send_status();
}

/* ---------------------------------------------------------------- tasks */

static void radio_task(void* arg) {
	(void)arg;
	static pkt_t p;
	static uint8_t msg[sizeof(klm_radio_rx_hdr_t) + PKT_MAX];
	TickType_t next_status = xTaskGetTickCount();
	for (;;) {
		if (s_cfg_pending) {
			klm_radio_config_t c;
			xSemaphoreTake(s_lock, portMAX_DELAY);
			c = s_pending;
			s_cfg_pending = false;
			xSemaphoreGive(s_lock);
			const esp_err_t e = s_wifi_up ? radio_start(&c) : ESP_ERR_WIFI_NOT_INIT;
			memset(&c, 0, sizeof(c)); /* keys do not linger on the stack */
			s_st.last_err = e;
			s_st.flags &= (uint8_t)~(KLM_RADIO_ST_NO_CONFIG | KLM_RADIO_ST_ERROR);
			if (e != ESP_OK) {
				s_st.flags |= KLM_RADIO_ST_ERROR;
				ESP_LOGE(TAG, "radio start failed: %s", esp_err_to_name(e));
			} else {
				ESP_LOGI(TAG, "radio up, channel %u", s_cfg.channel);
			}
			send_status();
		}
		while (xQueueReceive(s_tx_q, &p, 0) == pdTRUE) {
			if (!(s_st.flags & KLM_RADIO_ST_STARTED) || esp_now_send(s_cfg.peer_mac, p.data, p.len) != ESP_OK) {
				s_st.tx_fail++;
			}
		}
		if (xQueueReceive(s_rx_q, &p, pdMS_TO_TICKS(2)) == pdTRUE) {
			do {
				const klm_radio_rx_hdr_t h = {.rssi = p.rssi};
				memcpy(msg, &h, sizeof(h));
				memcpy(msg + sizeof(h), p.data, p.len);
				if (eh_cp_feat_peer_data_send(KLM_MSG_RX, msg, sizeof(h) + p.len) == ESP_OK) {
					s_st.rx_packets++;
				} else {
					s_st.host_drops++;
				}
			} while (xQueueReceive(s_rx_q, &p, 0) == pdTRUE);
		}
		if ((int32_t)(xTaskGetTickCount() - next_status) >= 0) {
			next_status += pdMS_TO_TICKS(1000);
			send_status();
		}
	}
}

static void wifi_init(void) {
	esp_err_t e = nvs_flash_init();
	if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
		nvs_flash_erase();
		e = nvs_flash_init();
	}
	wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
	if (e == ESP_OK) e = esp_wifi_init(&cfg);
	if (e == ESP_OK) e = esp_wifi_set_storage(WIFI_STORAGE_RAM);
	if (e == ESP_OK) e = esp_wifi_set_mode(WIFI_MODE_STA);
	if (e == ESP_OK) e = esp_wifi_start();
	if (e == ESP_OK) e = esp_wifi_set_ps(WIFI_PS_NONE); /* no modem sleep: latency */
	s_wifi_up = e == ESP_OK;
	s_st.last_err = e;
	if (!s_wifi_up) {
		s_st.flags |= KLM_RADIO_ST_ERROR;
		ESP_LOGE(TAG, "Wi-Fi init failed: %s", esp_err_to_name(e));
	}
	esp_read_mac(s_st.own_mac, ESP_MAC_WIFI_STA);
}

void app_main(void) {
	s_rx_q = xQueueCreate(RX_QUEUE_LEN, sizeof(pkt_t));
	s_tx_q = xQueueCreate(TX_QUEUE_LEN, sizeof(pkt_t));
	s_lock = xSemaphoreCreateMutex();
	s_st.flags = KLM_RADIO_ST_NO_CONFIG;

	esp_event_loop_create_default();
	wifi_init();
	ESP_ERROR_CHECK(eh_cp_init());
	ESP_ERROR_CHECK(eh_cp_feat_peer_data_register_callback(KLM_MSG_CONFIG, on_config, NULL));
	ESP_ERROR_CHECK(eh_cp_feat_peer_data_register_callback(KLM_MSG_TX, on_tx, NULL));
	ESP_ERROR_CHECK(eh_cp_feat_peer_data_register_callback(KLM_MSG_HELLO, on_hello, NULL));
	xTaskCreate(radio_task, "klm_radio", 4096, NULL, 10, NULL);
	ESP_LOGI(TAG, "KLM radio co-processor ready, MAC " MACSTR, MAC2STR(s_st.own_mac));
}

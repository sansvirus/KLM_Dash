#include "radio_link.h"

#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"

#if CONFIG_KLM_RADIO_C6

#include "dash_state.h"
#include "eh_host.h"
#include "eh_host_core.h"
#include "eh_host_feat_peer_data.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "klm_radio_msg.h"
#include "nvs.h"
#include "radio_format.h" /* component: radio format + config, tested on the PC */

static const char* TAG = "radio";

#define NVS_NS "klm_radio"
#define NVS_KEY "cfg"
#define RXQ_LEN 32

typedef struct {
	uint8_t len;
	int8_t rssi;
	uint8_t data[RADIO_MAX_LEN];
} rx_item_t;

static SemaphoreHandle_t s_lock;
static QueueHandle_t s_rxq;
static radio_cfg_t s_cfg;
static radio_rx_t s_rx;
static radio_tx_t s_tx;
static klm_radio_status_t s_c6;
static bool s_c6_ok, s_started, s_task, s_cfg_dirty;
static bool s_fp_known;
static uint8_t s_fp;
static bool s_fp_mismatch;
static uint32_t s_base_id;
static uint32_t s_tx_fail_host;

static void cfg_load(void) {
	radio_cfg_default(&s_cfg);
	nvs_handle_t h;
	if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
		radio_cfg_t c;
		size_t len = sizeof(c);
		if (nvs_get_blob(h, NVS_KEY, &c, &len) == ESP_OK && len == sizeof(c) && c.version == RADIO_CFG_VERSION) {
			s_cfg = c;
		}
		nvs_close(h);
	}
}

static esp_err_t cfg_save(const radio_cfg_t* c) {
	nvs_handle_t h;
	esp_err_t e = nvs_open(NVS_NS, NVS_READWRITE, &h);
	if (e != ESP_OK) return e;
	e = nvs_set_blob(h, NVS_KEY, c, sizeof(*c));
	if (e == ESP_OK) e = nvs_commit(h);
	nvs_close(h);
	return e;
}

/* ---------------------------------------------------------------- from the C6 (ESP-Hosted RX context) */

static void on_rx(uint32_t id, const uint8_t* d, size_t len, void* ctx) {
	(void)id;
	(void)ctx;
	if (len <= sizeof(klm_radio_rx_hdr_t) || len - sizeof(klm_radio_rx_hdr_t) > RADIO_MAX_LEN) {
		return;
	}
	rx_item_t it;
	it.rssi = ((const klm_radio_rx_hdr_t*)d)->rssi;
	it.len = (uint8_t)(len - sizeof(klm_radio_rx_hdr_t));
	memcpy(it.data, d + sizeof(klm_radio_rx_hdr_t), it.len);
	xQueueSend(s_rxq, &it, 0); /* full: lost, shows as a sequence gap */
}

static void on_status(uint32_t id, const uint8_t* d, size_t len, void* ctx) {
	(void)id;
	(void)ctx;
	if (len != sizeof(klm_radio_status_t) || d[0] != KLM_RADIO_MSG_VERSION) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	memcpy(&s_c6, d, sizeof(s_c6));
	s_c6_ok = true;
	s_started = (s_c6.flags & KLM_RADIO_ST_STARTED) != 0;
	if (s_c6.flags & KLM_RADIO_ST_NO_CONFIG) {
		s_cfg_dirty = true; /* the C6 restarted: send the configuration again */
	}
	xSemaphoreGive(s_lock);
}

/* ---------------------------------------------------------------- task */

static void send_config(void) {
	klm_radio_config_t m = {.version = KLM_RADIO_MSG_VERSION};
	xSemaphoreTake(s_lock, portMAX_DELAY);
	m.channel = s_cfg.channel;
	memcpy(m.peer_mac, s_cfg.peer, 6);
	memcpy(m.pmk, s_cfg.pmk, 16);
	memcpy(m.lmk, s_cfg.lmk, 16);
	s_cfg_dirty = false;
	xSemaphoreGive(s_lock);
	if (eh_host_peer_data_send(KLM_MSG_CONFIG, (const uint8_t*)&m, sizeof(m)) != ESP_OK) {
		s_cfg_dirty = true;
	}
	memset(&m, 0, sizeof(m));
}

static void radio_task(void* arg) {
	(void)arg;
	int rc = eh_host_init(NULL);
	if (rc == 0) rc = eh_host_connect_to_slave();
	if (rc == 0) {
		eh_host_peer_data_register(KLM_MSG_RX, on_rx, NULL);
		eh_host_peer_data_register(KLM_MSG_STATUS, on_status, NULL);
		eh_host_peer_data_send(KLM_MSG_HELLO, NULL, 0);
	}
	if (rc != 0) {
		ESP_LOGE(TAG, "C6 not reachable over SDIO (%d): is the KLM radio firmware flashed on the C6?", rc);
		xSemaphoreTake(s_lock, portMAX_DELAY);
		s_c6.last_err = rc;
		xSemaphoreGive(s_lock);
		vTaskDelete(NULL);
		return;
	}
	ESP_LOGI(TAG, "C6 connected");
	s_cfg_dirty = true;
	static rx_item_t it;
	static radio_frame_t frames[RADIO_MAX_FRAMES];
	static uint8_t pkt[RADIO_MAX_LEN];
	for (;;) {
		if (s_cfg_dirty && radio_cfg_complete(&s_cfg)) {
			send_config();
		}
		if (xQueueReceive(s_rxq, &it, pdMS_TO_TICKS(2)) == pdTRUE) {
			do {
				const uint32_t now = dash_now_ms();
				xSemaphoreTake(s_lock, portMAX_DELAY);
				const bool was_link = s_rx.link;
				const int n = radio_rx_packet(&s_rx, it.data, it.len, it.rssi, now, frames, RADIO_MAX_FRAMES);
				if (s_rx.link && !was_link) {
					s_fp_known = false;
				}
				if (s_rx.link) {
					if (!s_fp_known) {
						s_fp = s_rx.peer_fingerprint;
						s_fp_known = true;
						s_fp_mismatch = false;
					} else if (s_rx.peer_fingerprint != s_fp) {
						s_fp_mismatch = true;
					}
				}
				xSemaphoreGive(s_lock);
				for (int i = 0; i < n; i++) {
					dash_state_on_frame(s_base_id, frames[i].id, frames[i].data, frames[i].dlc, now);
				}
			} while (xQueueReceive(s_rxq, &it, 0) == pdTRUE);
		}
		const uint32_t now = dash_now_ms();
		xSemaphoreTake(s_lock, portMAX_DELAY);
		radio_rx_link_ok(&s_rx, now);
		const size_t len = s_started ? radio_tx_poll(&s_tx, now, pkt, sizeof(pkt)) : 0;
		xSemaphoreGive(s_lock);
		if (len && eh_host_peer_data_send(KLM_MSG_TX, pkt, len) != ESP_OK) {
			s_tx_fail_host++;
		}
	}
}

/* ---------------------------------------------------------------- API */

esp_err_t radio_link_start(uint32_t base_id) {
	s_base_id = base_id;
	s_lock = xSemaphoreCreateMutex();
	s_rxq = xQueueCreate(RXQ_LEN, sizeof(rx_item_t));
	radio_rx_init(&s_rx);
	radio_tx_init(&s_tx);
	cfg_load();
	if (s_cfg.source != 1) {
		ESP_LOGI(TAG, "source: CAN wire (radio off)");
		return ESP_OK;
	}
	if (!radio_cfg_complete(&s_cfg)) {
		ESP_LOGW(TAG, "source radio but peer or keys missing (klr set ...)");
	}
	s_task = xTaskCreatePinnedToCore(radio_task, "radio", 6144, NULL, 10, NULL, 0) == pdPASS;
	return s_task ? ESP_OK : ESP_ERR_NO_MEM;
}

bool radio_link_present(void) {
	return true;
}

bool radio_link_active(void) {
	return s_cfg.source == 1;
}

void radio_link_send(uint16_t id, const uint8_t* data, uint8_t dlc, bool urgent) {
	if (!s_lock) return;
	xSemaphoreTake(s_lock, portMAX_DELAY);
	radio_tx_push(&s_tx, id, data, dlc, urgent, dash_now_ms());
	xSemaphoreGive(s_lock);
}

void radio_link_snapshot(radio_snapshot_t* o) {
	memset(o, 0, sizeof(*o));
	o->present = true;
	o->source_radio = s_cfg.source == 1;
	if (!s_lock) return;
	xSemaphoreTake(s_lock, portMAX_DELAY);
	radio_rx_link_ok(&s_rx, dash_now_ms());
	o->c6_ok = s_c6_ok;
	o->started = s_started;
	o->link = s_rx.link;
	o->rssi = s_rx.rssi;
	o->quality = s_rx.link ? s_rx.quality_pct : 0xFF;
	o->packets = s_rx.packets;
	o->lost = s_rx.lost;
	o->rejected = s_rx.rejected;
	o->tx_fail = s_c6.tx_fail + s_tx_fail_host + s_tx.dropped;
	o->cfg_mismatch = s_fp_mismatch;
	o->last_err = s_c6.last_err;
	memcpy(o->c6_mac, s_c6.own_mac, 6);
	xSemaphoreGive(s_lock);
}

#define MAC_FMT "%02X:%02X:%02X:%02X:%02X:%02X"
#define MAC_ARG(m) (m)[0], (m)[1], (m)[2], (m)[3], (m)[4], (m)[5]

bool radio_link_console(const char* raw, char* out, size_t cap, bool* reboot) {
	if (strncmp(raw, "klr ", 4) != 0) {
		return false;
	}
	char line[200];
	snprintf(line, sizeof(line), "%s", raw);
	for (size_t n = strlen(line); n && (line[n - 1] == '\r' || line[n - 1] == ' '); n--) {
		line[n - 1] = 0; /* terminals send CR LF */
	}
	const char* cmd = line + 4;
	while (*cmd == ' ') cmd++;
	if (strcmp(cmd, "info") == 0) {
		radio_snapshot_t s;
		radio_link_snapshot(&s);
		snprintf(out, cap,
			"KLR {\"source\":\"%s\",\"configured\":%s,\"channel\":%u,\"peer\":\"" MAC_FMT "\","
			"\"c6\":%s,\"c6_mac\":\"" MAC_FMT "\",\"radio\":%s,\"link\":%s,\"rssi\":%d,\"quality\":%u,"
			"\"packets\":%lu,\"lost\":%lu,\"rejected\":%lu,\"tx_fail\":%lu,\"peer_cfg_mismatch\":%s,\"err\":%ld}\n",
			s.source_radio ? "radio" : "can", radio_cfg_complete(&s_cfg) ? "true" : "false", s_cfg.channel,
			MAC_ARG(s_cfg.peer), s.c6_ok ? "true" : "false", MAC_ARG(s.c6_mac), s.started ? "true" : "false",
			s.link ? "true" : "false", s.rssi, s.quality, (unsigned long)s.packets, (unsigned long)s.lost,
			(unsigned long)s.rejected, (unsigned long)s.tx_fail, s.cfg_mismatch ? "true" : "false",
			(long)s.last_err);
		return true;
	}
	if (strncmp(cmd, "set ", 4) == 0) {
		char err[48];
		radio_cfg_t c = s_cfg;
		if (!radio_cfg_set(&c, cmd + 4, err, sizeof(err))) {
			snprintf(out, cap, "KLR {\"ok\":false,\"error\":\"%s\"}\n", err);
			return true;
		}
		const esp_err_t e = cfg_save(&c);
		if (e != ESP_OK) {
			snprintf(out, cap, "KLR {\"ok\":false,\"error\":\"nvs %s\"}\n", esp_err_to_name(e));
			return true;
		}
		const bool restart = c.source != s_cfg.source; /* the SDIO link starts only at boot */
		if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
		s_cfg = c;
		s_cfg_dirty = true; /* channel, peer and keys apply live */
		if (s_lock) xSemaphoreGive(s_lock);
		snprintf(out, cap, "KLR {\"ok\":true,\"reboot_required\":%s}\n", restart ? "true" : "false");
		return true;
	}
	if (strcmp(cmd, "reboot") == 0) {
		snprintf(out, cap, "KLR {\"ok\":true}\n");
		*reboot = true;
		return true;
	}
	snprintf(out, cap, "KLR {\"ok\":false,\"error\":\"unknown command\"}\n");
	return true;
}

#else /* no C6 on this board */

esp_err_t radio_link_start(uint32_t base_id) {
	(void)base_id;
	return ESP_OK;
}
bool radio_link_present(void) {
	return false;
}
bool radio_link_active(void) {
	return false;
}
void radio_link_send(uint16_t id, const uint8_t* data, uint8_t dlc, bool urgent) {
	(void)id;
	(void)data;
	(void)dlc;
	(void)urgent;
}
void radio_link_snapshot(radio_snapshot_t* out) {
	memset(out, 0, sizeof(*out));
}
bool radio_link_console(const char* line, char* out, size_t cap, bool* reboot) {
	(void)reboot;
	if (strncmp(line, "klr ", 4) != 0) {
		return false;
	}
	snprintf(out, cap, "KLR {\"ok\":false,\"error\":\"no radio on this board\"}\n");
	return true;
}

#endif

#pragma once
/* host stub: one in-memory blob (test/test_settings.c fills it) */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef int esp_err_t;
typedef int nvs_handle_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define NVS_READONLY 0
#define NVS_READWRITE 1

extern unsigned char g_nvs_blob[65536];
extern size_t g_nvs_len;

static inline esp_err_t nvs_open(const char* ns, int mode, nvs_handle_t* h) { (void)ns; (void)mode; *h = 1; return ESP_OK; }
static inline void nvs_close(nvs_handle_t h) { (void)h; }
static inline esp_err_t nvs_commit(nvs_handle_t h) { (void)h; return ESP_OK; }
static inline esp_err_t nvs_get_blob(nvs_handle_t h, const char* k, void* out, size_t* len) {
	(void)h; (void)k;
	if (!g_nvs_len) return ESP_FAIL;
	if (out) { if (*len < g_nvs_len) return ESP_FAIL; memcpy(out, g_nvs_blob, g_nvs_len); }
	*len = g_nvs_len;
	return ESP_OK;
}
static inline esp_err_t nvs_set_blob(nvs_handle_t h, const char* k, const void* in, size_t len) {
	(void)h; (void)k;
	if (len > sizeof(g_nvs_blob)) return ESP_FAIL;
	memcpy(g_nvs_blob, in, len); g_nvs_len = len;
	return ESP_OK;
}

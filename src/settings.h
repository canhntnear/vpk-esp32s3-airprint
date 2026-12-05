// Runtime settings stored in NVS ("vpk_cfg"), with defaults from .env.
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#define VPK_DEFAULT_AP_SSID "VPK AirPrint"

typedef struct {
    char wifi_ssid[33];
    char wifi_pass[65];
    char ap_ssid[33];
    char ap_pass[65];
    char printer_name[64];
    char hostname[33];
    char driver_override[32];   // "" = auto-detect
} vpk_settings_t;

esp_err_t settings_load(void);
const vpk_settings_t *settings_get(void);
esp_err_t settings_save(const vpk_settings_t *next);
esp_err_t settings_reset_wifi(void);

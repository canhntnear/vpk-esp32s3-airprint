#include "settings.h"

#include <string.h>

#include "esp_log.h"
#include "local_config.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "settings";
static const char *NVS_NS = "vpk_cfg";

static vpk_settings_t s_cfg;
static bool s_loaded;

static void read_str(nvs_handle_t h, const char *key, char *dst, size_t n)
{
    size_t len = n;
    (void)nvs_get_str(h, key, dst, &len);
}

static void init_defaults(void)
{
    memset(&s_cfg, 0, sizeof(s_cfg));
    snprintf(s_cfg.wifi_ssid, sizeof(s_cfg.wifi_ssid), "%s", WIFI_SSID);
    snprintf(s_cfg.wifi_pass, sizeof(s_cfg.wifi_pass), "%s", WIFI_PASSWORD);
    snprintf(s_cfg.ap_ssid, sizeof(s_cfg.ap_ssid), "%s", VPK_DEFAULT_AP_SSID);
    s_cfg.ap_pass[0] = '\0';
    snprintf(s_cfg.printer_name, sizeof(s_cfg.printer_name), "%s",
             strlen(PRINTER_NAME) ? PRINTER_NAME : VPK_DEFAULT_AP_SSID);
    snprintf(s_cfg.hostname, sizeof(s_cfg.hostname), "%s",
             strlen(HOSTNAME) ? HOSTNAME : "mayinvpk");
    s_cfg.driver_override[0] = '\0';
}

esp_err_t settings_load(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK)
        return err;

    init_defaults();

    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        read_str(h, "wifi_ssid", s_cfg.wifi_ssid, sizeof(s_cfg.wifi_ssid));
        read_str(h, "wifi_pass", s_cfg.wifi_pass, sizeof(s_cfg.wifi_pass));
        read_str(h, "ap_ssid", s_cfg.ap_ssid, sizeof(s_cfg.ap_ssid));
        read_str(h, "ap_pass", s_cfg.ap_pass, sizeof(s_cfg.ap_pass));
        read_str(h, "printer_name", s_cfg.printer_name, sizeof(s_cfg.printer_name));
        read_str(h, "hostname", s_cfg.hostname, sizeof(s_cfg.hostname));
        read_str(h, "driver", s_cfg.driver_override, sizeof(s_cfg.driver_override));
        nvs_close(h);
    }

    if (s_cfg.ap_ssid[0] == '\0')
        snprintf(s_cfg.ap_ssid, sizeof(s_cfg.ap_ssid), "%s", VPK_DEFAULT_AP_SSID);
    if (s_cfg.printer_name[0] == '\0')
        snprintf(s_cfg.printer_name, sizeof(s_cfg.printer_name), "%s", VPK_DEFAULT_AP_SSID);
    if (s_cfg.hostname[0] == '\0')
        snprintf(s_cfg.hostname, sizeof(s_cfg.hostname), "mayinvpk");

    s_loaded = true;
    ESP_LOGI(TAG, "loaded: name=\"%s\" host=\"%s.local\" ap=\"%s\" sta=\"%s\" driver=\"%s\"",
             s_cfg.printer_name, s_cfg.hostname, s_cfg.ap_ssid,
             s_cfg.wifi_ssid[0] ? s_cfg.wifi_ssid : "(none)",
             s_cfg.driver_override[0] ? s_cfg.driver_override : "auto");
    return ESP_OK;
}

const vpk_settings_t *settings_get(void)
{
    if (!s_loaded)
        init_defaults();
    return &s_cfg;
}

esp_err_t settings_save(const vpk_settings_t *next)
{
    if (!next)
        return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;

    nvs_set_str(h, "wifi_ssid", next->wifi_ssid);
    nvs_set_str(h, "wifi_pass", next->wifi_pass);
    nvs_set_str(h, "ap_ssid", next->ap_ssid[0] ? next->ap_ssid : VPK_DEFAULT_AP_SSID);
    nvs_set_str(h, "ap_pass", next->ap_pass);
    nvs_set_str(h, "printer_name", next->printer_name[0] ? next->printer_name : VPK_DEFAULT_AP_SSID);
    nvs_set_str(h, "hostname", next->hostname[0] ? next->hostname : "mayinvpk");
    nvs_set_str(h, "driver", next->driver_override);
    err = nvs_commit(h);
    nvs_close(h);

    if (err == ESP_OK) {
        s_cfg = *next;
        if (s_cfg.ap_ssid[0] == '\0')
            snprintf(s_cfg.ap_ssid, sizeof(s_cfg.ap_ssid), "%s", VPK_DEFAULT_AP_SSID);
        if (s_cfg.printer_name[0] == '\0')
            snprintf(s_cfg.printer_name, sizeof(s_cfg.printer_name), "%s", VPK_DEFAULT_AP_SSID);
        if (s_cfg.hostname[0] == '\0')
            snprintf(s_cfg.hostname, sizeof(s_cfg.hostname), "mayinvpk");
    }
    return err;
}

esp_err_t settings_reset_wifi(void)
{
    vpk_settings_t next = *settings_get();
    next.wifi_ssid[0] = '\0';
    next.wifi_pass[0] = '\0';
    return settings_save(&next);
}

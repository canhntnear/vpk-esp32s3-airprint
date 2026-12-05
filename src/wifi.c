#include "wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "nvs_flash.h"
#include "settings.h"

static const char *TAG = "wifi_vpk";

static volatile bool s_connected;
static volatile bool s_ap_active;
static int s_retries;
static esp_netif_t *s_netif_sta;
static esp_netif_t *s_netif_ap;

static void start_softap_config(void)
{
    const vpk_settings_t *cfg = settings_get();
    wifi_config_t ap = {0};
    strncpy((char *)ap.ap.ssid, cfg->ap_ssid, sizeof(ap.ap.ssid) - 1);
    ap.ap.ssid_len = (uint8_t)strlen((char *)ap.ap.ssid);
    ap.ap.channel = 1;
    ap.ap.max_connection = 4;
    if (strlen(cfg->ap_pass) >= 8) {
        strncpy((char *)ap.ap.password, cfg->ap_pass, sizeof(ap.ap.password) - 1);
        ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        ap.ap.authmode = WIFI_AUTH_OPEN;
    }
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    s_ap_active = true;
    ESP_LOGI(TAG, "SoftAP active: SSID=\"%s\" IP=192.168.4.1 (%s)",
             (char *)ap.ap.ssid, ap.ap.authmode == WIFI_AUTH_OPEN ? "open" : "WPA2");
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (settings_get()->wifi_ssid[0])
            esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *d = data;
        s_connected = false;
        s_retries++;
        if (s_retries % 10 == 1)
            ESP_LOGW(TAG, "disconnected (reason %d), retrying", d->reason);
        // After 8 failed attempts, bring up SoftAP fallback so the user can reconfigure
        if (s_retries == 8 && !s_ap_active) {
            ESP_LOGW(TAG, "STA unreachable, enabling SoftAP fallback");
            esp_wifi_set_mode(WIFI_MODE_APSTA);
            start_softap_config();
        }
        if (settings_get()->wifi_ssid[0])
            esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "connected, IP " IPSTR, IP2STR(&e->ip_info.ip));
        s_retries = 0;
        s_connected = true;
    }
}

esp_err_t wifi_start(const char *hostname)
{
    const vpk_settings_t *scfg = settings_get();

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    ESP_RETURN_ON_ERROR(err, TAG, "nvs");
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");

    s_netif_sta = esp_netif_create_default_wifi_sta();
    s_netif_ap = esp_netif_create_default_wifi_ap();
    esp_netif_set_hostname(s_netif_sta, hostname);

    esp_log_level_set("wifi", ESP_LOG_WARN);
    esp_log_level_set("wifi_init", ESP_LOG_WARN);
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "wifi init");
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);

    bool has_sta = strlen(scfg->wifi_ssid) > 0;
    if (has_sta) {
        wifi_config_t cfg = {0};
        strncpy((char *)cfg.sta.ssid, scfg->wifi_ssid, sizeof(cfg.sta.ssid) - 1);
        strncpy((char *)cfg.sta.password, scfg->wifi_pass, sizeof(cfg.sta.password) - 1);
        cfg.sta.threshold.authmode = strlen(scfg->wifi_pass) ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
        cfg.sta.pmf_cfg.capable = true;
        ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
        ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &cfg), TAG, "sta config");
    } else {
        // Use APSTA so Wi-Fi scanning works while serving the AP setup portal
        ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "mode");
        start_softap_config();
    }

    esp_wifi_set_ps(WIFI_PS_NONE);
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");

    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&sntp);
    ESP_LOGI(TAG, "started as %s.local (%s)", hostname, has_sta ? "STA" : "AP setup");
    return ESP_OK;
}

bool wifi_connected(void)
{
    return s_connected;
}

bool wifi_ap_active(void)
{
    return s_ap_active;
}

bool wifi_get_ip(char *buf, size_t n)
{
    esp_netif_ip_info_t ip;
    if (s_connected && s_netif_sta && esp_netif_get_ip_info(s_netif_sta, &ip) == ESP_OK) {
        snprintf(buf, n, IPSTR, IP2STR(&ip.ip));
        return true;
    }
    if (s_ap_active && s_netif_ap && esp_netif_get_ip_info(s_netif_ap, &ip) == ESP_OK) {
        snprintf(buf, n, IPSTR, IP2STR(&ip.ip));
        return true;
    }
    if (n)
        buf[0] = 0;
    return false;
}

int wifi_rssi(void)
{
    int rssi = 0;
    if (!s_connected || esp_wifi_sta_get_rssi(&rssi) != ESP_OK)
        return 0;
    return rssi;
}

int wifi_scan_json(char *buf, size_t n)
{
    wifi_scan_config_t sc = {0};
    sc.show_hidden = false;
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) {
        return snprintf(buf, n, "[]");
    }
    uint16_t count = 16;
    wifi_ap_record_t *recs = calloc(count, sizeof(*recs));
    if (!recs)
        return snprintf(buf, n, "[]");
    if (esp_wifi_scan_get_ap_records(&count, recs) != ESP_OK)
        count = 0;

    cJSON *arr = cJSON_CreateArray();
    for (uint16_t i = 0; i < count; i++) {
        if (!recs[i].ssid[0])
            continue;
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "ssid", (const char *)recs[i].ssid);
        cJSON_AddNumberToObject(o, "rssi", recs[i].rssi);
        cJSON_AddBoolToObject(o, "open", recs[i].authmode == WIFI_AUTH_OPEN);
        cJSON_AddItemToArray(arr, o);
    }
    free(recs);

    char *printed = cJSON_PrintUnformatted(arr);
    cJSON_Delete(arr);
    if (!printed)
        return snprintf(buf, n, "[]");
    int len = snprintf(buf, n, "%s", printed);
    free(printed);
    return len;
}

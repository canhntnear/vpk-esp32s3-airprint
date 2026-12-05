// WiFi station + SoftAP fallback ("VPK AirPrint") using runtime settings
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

// Starts WiFi (STA if configured, otherwise AP setup mode; falls back to AP+STA on failure).
esp_err_t wifi_start(const char *hostname);
bool wifi_connected(void);
bool wifi_ap_active(void);
// Current IPv4 address (STA IP if connected, else AP IP "192.168.4.1").
bool wifi_get_ip(char *buf, size_t n);
// Signal of the access point in dBm, 0 when unknown.
int wifi_rssi(void);
// Scan nearby 2.4 GHz Wi-Fi networks into JSON array `[{"ssid":...,"rssi":...,"open":...}]`.
int wifi_scan_json(char *buf, size_t n);

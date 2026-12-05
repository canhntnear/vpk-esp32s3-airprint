#include "settings_http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "airprint_esp.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "print_job.h"
#include "printer_driver.h"
#include "raw9100.h"
#include "settings.h"
#include "usb_printer.h"
#include "wifi.h"

static const char *TAG = "settings_http";

static void reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(800));
    esp_restart();
}

static void schedule_reboot(void)
{
    xTaskCreate(reboot_task, "reboot", 2048, NULL, 5, NULL);
}

static void send_json(airprint_http_t *h, const char *status, const char *json)
{
    airprint_http_send_ex(h, status, "application/json", "Cache-Control: no-store\r\n", json, strlen(json));
}

static void send_err(airprint_http_t *h, const char *status, const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", false);
    cJSON_AddStringToObject(o, "error", msg);
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    send_json(h, status, s ? s : "{\"ok\":false}");
    free(s);
}

static void handle_get_settings(airprint_http_t *h)
{
    const vpk_settings_t *cfg = settings_get();
    const printer_driver_t *drv = print_job_driver();
    const esp_partition_t *part = esp_ota_get_running_partition();
    const esp_app_desc_t *app = esp_app_get_description();
    char ip[32] = "";
    wifi_get_ip(ip, sizeof(ip));

    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "printer_name", cfg->printer_name);
    cJSON_AddStringToObject(o, "hostname", cfg->hostname);
    cJSON_AddStringToObject(o, "ap_ssid", cfg->ap_ssid);
    cJSON_AddBoolToObject(o, "ap_pass_set", cfg->ap_pass[0] != '\0');
    cJSON_AddStringToObject(o, "wifi_ssid", cfg->wifi_ssid);
    cJSON_AddBoolToObject(o, "wifi_pass_set", cfg->wifi_pass[0] != '\0');
    cJSON_AddStringToObject(o, "driver_override", cfg->driver_override);

    cJSON_AddStringToObject(o, "ip", ip);
    cJSON_AddBoolToObject(o, "wifi_connected", wifi_connected());
    cJSON_AddBoolToObject(o, "ap_active", wifi_ap_active());
    cJSON_AddNumberToObject(o, "rssi", wifi_rssi());
    cJSON_AddNumberToObject(o, "free_heap", (double)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(o, "free_psram", (double)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    cJSON_AddStringToObject(o, "ota_partition", part ? part->label : "unknown");
    cJSON_AddStringToObject(o, "app_version", app ? app->version : "unknown");
    cJSON_AddStringToObject(o, "active_driver", drv ? drv->id : "");
    cJSON_AddStringToObject(o, "active_model", drv ? drv->make_model : "");

    raw9100_stats_t r9;
    raw9100_get_stats(&r9);
    cJSON_AddNumberToObject(o, "raw9100_jobs", r9.jobs);
    cJSON_AddNumberToObject(o, "raw9100_bytes", (double)r9.bytes);
    cJSON_AddBoolToObject(o, "raw9100_active", r9.active);
    cJSON_AddStringToObject(o, "raw9100_last_client", r9.last_client);

    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    send_json(h, "200 OK", s ? s : "{}");
    free(s);
}

static void copy_json_str(cJSON *root, const char *key, char *dst, size_t n)
{
    cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (cJSON_IsString(it) && it->valuestring) {
        snprintf(dst, n, "%s", it->valuestring);
    }
}

static void handle_post_settings(airprint_http_t *h)
{
    char body[1024];
    int total = 0, r;
    while (total < (int)sizeof(body) - 1 && (r = airprint_http_read_body(h, body + total, sizeof(body) - 1 - total)) > 0)
        total += r;
    body[total] = '\0';

    cJSON *root = cJSON_Parse(body);
    if (!root) {
        send_err(h, "400 Bad Request", "Invalid JSON");
        return;
    }

    vpk_settings_t next = *settings_get();
    copy_json_str(root, "printer_name", next.printer_name, sizeof(next.printer_name));
    copy_json_str(root, "hostname", next.hostname, sizeof(next.hostname));
    copy_json_str(root, "ap_ssid", next.ap_ssid, sizeof(next.ap_ssid));
    copy_json_str(root, "wifi_ssid", next.wifi_ssid, sizeof(next.wifi_ssid));
    copy_json_str(root, "driver_override", next.driver_override, sizeof(next.driver_override));

    // Passwords are only replaced if explicitly provided as a non-null string
    cJSON *wp = cJSON_GetObjectItemCaseSensitive(root, "wifi_pass");
    if (cJSON_IsString(wp) && wp->valuestring)
        snprintf(next.wifi_pass, sizeof(next.wifi_pass), "%s", wp->valuestring);
    cJSON *ap = cJSON_GetObjectItemCaseSensitive(root, "ap_pass");
    if (cJSON_IsString(ap) && ap->valuestring)
        snprintf(next.ap_pass, sizeof(next.ap_pass), "%s", ap->valuestring);

    bool do_reboot = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "reboot"));
    cJSON_Delete(root);

    if (settings_save(&next) != ESP_OK) {
        send_err(h, "500 Internal Server Error", "Failed to save NVS settings");
        return;
    }

    if (print_job_set_override(next.driver_override))
        airprint_esp_driver_changed();

    send_json(h, "200 OK", do_reboot ? "{\"ok\":true,\"rebooting\":true}" : "{\"ok\":true,\"rebooting\":false}");
    if (do_reboot)
        schedule_reboot();
}

static void handle_wifi_scan(airprint_http_t *h)
{
    char *buf = malloc(4096);
    if (!buf) {
        send_err(h, "500 Internal Server Error", "Out of memory");
        return;
    }
    wifi_scan_json(buf, 4096);
    send_json(h, "200 OK", buf);
    free(buf);
}

static void handle_usb_probe(airprint_http_t *h)
{
    usb_printer_info_t info = {0};
    bool connected = usb_printer_get_info(&info);
    const printer_driver_t *active = print_job_driver();
    const printer_driver_t *matched = connected ? printer_driver_match(info.vid, info.pid, info.device_id) : NULL;

    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "connected", connected);
    if (connected) {
        char vid[8], pid[8];
        snprintf(vid, sizeof(vid), "%04X", info.vid);
        snprintf(pid, sizeof(pid), "%04X", info.pid);
        cJSON_AddStringToObject(o, "vid", vid);
        cJSON_AddStringToObject(o, "pid", pid);
        cJSON_AddStringToObject(o, "manufacturer", info.manufacturer);
        cJSON_AddStringToObject(o, "product", info.product);
        cJSON_AddStringToObject(o, "serial", info.serial);
        cJSON_AddStringToObject(o, "device_id", info.device_id);
        cJSON_AddBoolToObject(o, "bidirectional", info.bidirectional);
        cJSON_AddBoolToObject(o, "scanner_present", usb_scanner_present());
    }
    cJSON_AddStringToObject(o, "matched_driver", matched ? matched->id : "");
    cJSON_AddStringToObject(o, "active_driver", active ? active->id : "");
    cJSON_AddStringToObject(o, "driver_override", settings_get()->driver_override);

    cJSON *arr = cJSON_CreateArray();
    for (int i = 0; printer_drivers[i]; i++) {
        const printer_driver_t *d = printer_drivers[i];
        cJSON *di = cJSON_CreateObject();
        cJSON_AddStringToObject(di, "id", d->id);
        cJSON_AddStringToObject(di, "make_model", d->make_model);
        cJSON_AddBoolToObject(di, "color", d->color);
        cJSON_AddBoolToObject(di, "scanner", d->scanner);
        cJSON_AddItemToArray(arr, di);
    }
    cJSON_AddItemToObject(o, "drivers", arr);

    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    send_json(h, "200 OK", s ? s : "{}");
    free(s);
}

static void web_test_page_task(void *arg)
{
    bool dry_run = !usb_printer_connected();
    print_stats_t st;
    esp_err_t err = print_job_test_page(dry_run, print_job_default_dpi(), &st);
    ESP_LOGI(TAG, "web test page (%s): %s, %lu bytes, %lu ms",
             dry_run ? "dry_run" : "usb", esp_err_to_name(err), (unsigned long)st.bytes, (unsigned long)st.ms);
    vTaskDelete(NULL);
}

static void handle_test_page(airprint_http_t *h)
{
    if (usb_printer_job_active()) {
        send_err(h, "409 Conflict", "Printer is busy");
        return;
    }
    if (xTaskCreatePinnedToCore(web_test_page_task, "web_test", 8192, NULL, 4, NULL, 1) != pdPASS) {
        send_err(h, "500 Internal Server Error", "Cannot start test page task");
        return;
    }
    send_json(h, "200 OK", "{\"ok\":true}");
}

static void handle_ota_upload(airprint_http_t *h)
{
    if (usb_printer_job_active()) {
        send_err(h, "409 Conflict", "Printer is busy; try again when idle");
        return;
    }
    const esp_partition_t *update = esp_ota_get_next_update_partition(NULL);
    if (!update) {
        send_err(h, "500 Internal Server Error", "No OTA partition available");
        return;
    }

    uint8_t *buf = malloc(4096);
    if (!buf) {
        send_err(h, "500 Internal Server Error", "Out of memory");
        return;
    }

    esp_ota_handle_t ota = 0;
    size_t written = 0;
    bool started = false;
    int r;

    while ((r = airprint_http_read_body(h, buf, 4096)) > 0) {
        if (!started) {
            if (buf[0] != ESP_IMAGE_HEADER_MAGIC) {
                free(buf);
                send_err(h, "400 Bad Request", "Invalid ESP32 firmware image (bad magic)");
                return;
            }
            esp_err_t err = esp_ota_begin(update, OTA_WITH_SEQUENTIAL_WRITES, &ota);
            if (err != ESP_OK) {
                free(buf);
                send_err(h, "500 Internal Server Error", esp_err_to_name(err));
                return;
            }
            started = true;
            ESP_LOGI(TAG, "Web OTA started -> partition %s", update->label);
        }
        esp_err_t err = esp_ota_write(ota, buf, (size_t)r);
        if (err != ESP_OK) {
            esp_ota_abort(ota);
            free(buf);
            send_err(h, "500 Internal Server Error", esp_err_to_name(err));
            return;
        }
        written += (size_t)r;
    }
    free(buf);

    if (r < 0 || !started || written < 65536) {
        if (started)
            esp_ota_abort(ota);
        send_err(h, "400 Bad Request", "Incomplete or empty firmware upload");
        return;
    }

    esp_err_t err = esp_ota_end(ota);
    if (err != ESP_OK) {
        send_err(h, "400 Bad Request", esp_err_to_name(err));
        return;
    }
    err = esp_ota_set_boot_partition(update);
    if (err != ESP_OK) {
        send_err(h, "500 Internal Server Error", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "Web OTA succeeded: %u bytes written to %s, rebooting", (unsigned)written, update->label);
    char resp[128];
    snprintf(resp, sizeof(resp), "{\"ok\":true,\"bytes\":%u,\"partition\":\"%s\"}", (unsigned)written, update->label);
    send_json(h, "200 OK", resp);
    schedule_reboot();
}

bool settings_http(airprint_http_t *h, const char *method, const char *path)
{
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/settings") == 0) {
        handle_get_settings(h);
        return true;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/settings") == 0) {
        handle_post_settings(h);
        return true;
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/wifi/scan") == 0) {
        handle_wifi_scan(h);
        return true;
    }
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/usb/probe") == 0) {
        handle_usb_probe(h);
        return true;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/test-page") == 0) {
        handle_test_page(h);
        return true;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/ota") == 0) {
        handle_ota_upload(h);
        return true;
    }
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/reboot") == 0) {
        send_json(h, "200 OK", "{\"ok\":true}");
        schedule_reboot();
        return true;
    }
    return false;
}

#include "raw9100.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "status_led.h"
#include "usb_printer.h"

static const char *TAG = "raw9100";

static raw9100_stats_t s_stats;

void raw9100_get_stats(raw9100_stats_t *out)
{
    if (out)
        *out = s_stats;
}

static void handle_client(int sock, const char *client_ip)
{
    struct timeval tv = {.tv_sec = 15, .tv_usec = 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    int nodelay = 1;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    if (!usb_printer_connected()) {
        ESP_LOGW(TAG, "job from %s rejected: no USB printer connected", client_ip);
        return;
    }

    // Wait briefly if another job just finished
    esp_err_t err = ESP_FAIL;
    for (int i = 0; i < 20; i++) {
        err = usb_printer_job_begin();
        if (err == ESP_OK)
            break;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "job from %s rejected: USB printer busy (%s)", client_ip, esp_err_to_name(err));
        return;
    }

    uint8_t *buf = malloc(4096);
    if (!buf) {
        usb_printer_job_end();
        ESP_LOGE(TAG, "out of memory");
        return;
    }

    s_stats.active = true;
    snprintf(s_stats.last_client, sizeof(s_stats.last_client), "%s", client_ip);
    status_led_set(LED_BUSY);
    ESP_LOGI(TAG, "RAW 9100 job started from %s", client_ip);

    size_t job_bytes = 0;
    bool ok = true;

    while (1) {
        int n = recv(sock, buf, 4096, 0);
        if (n > 0) {
            if (usb_printer_write(buf, (size_t)n) != ESP_OK) {
                ESP_LOGW(TAG, "USB write failed during RAW 9100 job");
                ok = false;
                break;
            }
            job_bytes += (size_t)n;
        } else if (n == 0) {
            // Client closed connection cleanly (end of print job)
            break;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                ESP_LOGI(TAG, "RAW 9100 receive idle timeout after %u bytes", (unsigned)job_bytes);
                break;
            }
            ESP_LOGW(TAG, "RAW 9100 recv error: errno %d", errno);
            ok = false;
            break;
        }
    }

    free(buf);
    if (ok && job_bytes > 0)
        usb_printer_flush();
    usb_printer_job_end();

    s_stats.active = false;
    if (job_bytes > 0) {
        s_stats.jobs++;
        s_stats.bytes += job_bytes;
    }
    status_led_set(usb_printer_connected() ? LED_READY : LED_WAITING);
    ESP_LOGI(TAG, "RAW 9100 job finished from %s: %u bytes (%s)", client_ip, (unsigned)job_bytes, ok ? "ok" : "error");
}

static void raw9100_task(void *arg)
{
    int srv = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (srv < 0) {
        ESP_LOGE(TAG, "socket failed: errno %d", errno);
        vTaskDelete(NULL);
        return;
    }

    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port = htons(RAW9100_PORT),
    };

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(srv, 2) != 0) {
        ESP_LOGE(TAG, "bind/listen on port %d failed: errno %d", RAW9100_PORT, errno);
        close(srv);
        vTaskDelete(NULL);
        return;
    }

    ESP_LOGI(TAG, "RAW TCP print server listening on port %d", RAW9100_PORT);

    while (1) {
        struct sockaddr_in caddr;
        socklen_t clen = sizeof(caddr);
        int sock = accept(srv, (struct sockaddr *)&caddr, &clen);
        if (sock < 0) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        char ip[24] = "";
        inet_ntoa_r(caddr.sin_addr, ip, sizeof(ip));
        handle_client(sock, ip);
        shutdown(sock, SHUT_RDWR);
        close(sock);
    }
}

esp_err_t raw9100_start(void)
{
    if (xTaskCreatePinnedToCore(raw9100_task, "raw9100", 4096, NULL, 4, NULL, 0) != pdPASS)
        return ESP_ERR_NO_MEM;
    return ESP_OK;
}

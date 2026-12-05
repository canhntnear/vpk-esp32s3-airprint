// Universal RAW TCP Port 9100 (AppSocket / JetDirect) -> USB OTG passthrough
// Allows Windows / macOS / Linux / POS to print to ANY USB printer using native drivers.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define RAW9100_PORT 9100

typedef struct {
    uint32_t jobs;
    uint64_t bytes;
    bool active;
    char last_client[24];
} raw9100_stats_t;

esp_err_t raw9100_start(void);
void raw9100_get_stats(raw9100_stats_t *out);

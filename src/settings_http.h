// HTTP API endpoints for runtime settings, USB printer probing, and Web OTA.
#pragma once

#include <stdbool.h>
#include "airprint.h"

bool settings_http(airprint_http_t *h, const char *method, const char *path);

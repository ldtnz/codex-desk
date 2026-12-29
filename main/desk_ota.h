#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_http_server.h"

// These modes are mutually exclusive. Settings are available only on the setup AP.
void desk_update_ap(httpd_handle_t server);
void desk_update_station(void);
void desk_update_check_boot(bool settings_ok);
bool desk_update_busy(void);
unsigned desk_update_challenge(void);
void desk_update_confirm(unsigned challenge);

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_http_server.h"
#include "boot_button.h"
#include "feed.h"

// These modes are mutually exclusive. Settings are available only on the setup AP.
void desk_update_ap(httpd_handle_t server);
void desk_update_station(void);
void desk_update_check_boot(bool settings_ok);
bool desk_update_busy(void);
unsigned desk_update_challenge(void);
void desk_update_confirm(unsigned challenge);

// Pin an offer while BOOT is held. Only the network task performs TLS and I/O.
bool desk_update_offer(const release_t *release);
key_mode_t desk_update_press(void);
void desk_update_dismiss(void);
void desk_update_install(void);
void desk_update_process(void);

// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Front light, BOOT button and e-paper. Call first so the light is dark during start-up.
void led_web_hardware_init(void);
// Restores the saved settings, then starts the status screen, the light and button task,
// the web server on port 80, the led command and EspHub messages. Needs eh_agent_start().
// tunnel tells the screen whether https://<device-slug>.esphub.sh is enabled.
esp_err_t led_web_start(bool tunnel);

#ifdef __cplusplus
}
#endif

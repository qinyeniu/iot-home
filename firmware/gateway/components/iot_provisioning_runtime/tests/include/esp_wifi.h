#pragma once

#include <stdint.h>

#include "esp_err.h"

typedef enum {
    WIFI_IF_STA = 0,
} wifi_interface_t;

typedef struct {
    struct {
        uint8_t ssid[33];
        uint8_t password[65];
    } sta;
} wifi_config_t;

esp_err_t esp_wifi_get_config(wifi_interface_t interface, wifi_config_t *config);
esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t *config);
esp_err_t esp_wifi_connect(void);
esp_err_t esp_wifi_disconnect(void);

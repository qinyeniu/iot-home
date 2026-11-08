#include "iot_provisioning_runtime.h"

#include <stdbool.h>

static bool s_initialized;
static bool s_running;

esp_err_t iot_provisioning_runtime_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }

    s_initialized = true;
    return ESP_OK;
}

esp_err_t iot_provisioning_runtime_start(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    s_running = true;
    return ESP_OK;
}

esp_err_t iot_provisioning_runtime_stop(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    s_running = false;
    return ESP_OK;
}

#include "iot_provisioning_runtime_commit.h"

#include <stddef.h>

#include "esp_system.h"
#include "esp_timer.h"
#include "iot_product_config.h"
#include "iot_provisioning_runtime_commit_map.h"

#define PROVISIONING_REBOOT_DELAY_US 2000000LL

static esp_timer_handle_t s_reboot_timer;

static void reboot_callback(void *arg)
{
    (void)arg;
    esp_restart();
}

static iot_http_commit_result_t commit_result(iot_prov_error_t code)
{
    const iot_http_commit_result_t result = {
        .code = code,
        .field = IOT_PROV_FIELD_NONE,
    };

    return result;
}

esp_err_t iot_provisioning_runtime_commit_init(void)
{
    const esp_timer_create_args_t args = {
        .callback = reboot_callback,
        .arg = NULL,
        .name = "prov_reboot",
    };

    if (s_reboot_timer != NULL) {
        return ESP_OK;
    }
    return esp_timer_create(&args, &s_reboot_timer);
}

esp_err_t iot_provisioning_runtime_commit_stop(void)
{
    esp_err_t ret;

    if (s_reboot_timer == NULL) {
        return ESP_OK;
    }
    (void)esp_timer_stop(s_reboot_timer);
    ret = esp_timer_delete(s_reboot_timer);
    s_reboot_timer = NULL;
    return ret;
}

iot_http_commit_result_t iot_provisioning_runtime_commit_handler(
    const iot_prov_bundle_t *bundle,
    void *context)
{
    iot_wifi_config_t wifi;
    iot_mqtt_config_t mqtt;
    esp_err_t ret;

    (void)context;
    if (bundle == NULL || s_reboot_timer == NULL) {
        return commit_result(IOT_PROV_ERR_INTERNAL);
    }

    ret = iot_provisioning_runtime_map_bundle(bundle, &wifi, &mqtt);
    if (ret != ESP_OK) {
        iot_provisioning_runtime_clear_product_config(&wifi, &mqtt);
        return commit_result(IOT_PROV_ERR_INTERNAL);
    }

    ret = iot_product_config_save_bundle(&wifi, &mqtt);
    iot_provisioning_runtime_clear_product_config(&wifi, &mqtt);
    if (ret != ESP_OK) {
        return commit_result(IOT_PROV_ERR_INTERNAL);
    }

    ret = esp_timer_start_once(s_reboot_timer, PROVISIONING_REBOOT_DELAY_US);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        return commit_result(IOT_PROV_ERR_INTERNAL);
    }
    return commit_result(IOT_PROV_OK);
}

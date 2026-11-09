#include "iot_provisioning_runtime_commit_map.h"

#include <stddef.h>
#include <string.h>

static esp_err_t copy_bounded(char *destination, size_t capacity,
                              const char *source)
{
    size_t length;

    if (destination == NULL || source == NULL || capacity == 0U) {
        return ESP_ERR_INVALID_ARG;
    }
    length = strnlen(source, capacity);
    if (length >= capacity) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(destination, 0, capacity);
    memcpy(destination, source, length);
    return ESP_OK;
}

void iot_provisioning_runtime_clear_product_config(
    iot_wifi_config_t *wifi,
    iot_mqtt_config_t *mqtt)
{
    if (wifi != NULL) {
        volatile unsigned char *p = (volatile unsigned char *)wifi;

        for (size_t i = 0U; i < sizeof(*wifi); ++i) {
            p[i] = 0U;
        }
    }
    if (mqtt != NULL) {
        volatile unsigned char *p = (volatile unsigned char *)mqtt;

        for (size_t i = 0U; i < sizeof(*mqtt); ++i) {
            p[i] = 0U;
        }
    }
}

esp_err_t iot_provisioning_runtime_map_bundle(
    const iot_prov_bundle_t *bundle,
    iot_wifi_config_t *wifi,
    iot_mqtt_config_t *mqtt)
{
    esp_err_t ret;

    if (bundle == NULL || wifi == NULL || mqtt == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    iot_provisioning_runtime_clear_product_config(wifi, mqtt);

    ret = copy_bounded(wifi->ssid, sizeof(wifi->ssid), bundle->wifi_ssid);
    if (ret != ESP_OK) {
        goto fail;
    }
    ret = copy_bounded(wifi->password, sizeof(wifi->password),
                       bundle->wifi_password);
    if (ret != ESP_OK) {
        goto fail;
    }
    ret = copy_bounded(mqtt->uri, sizeof(mqtt->uri), bundle->mqtt_uri);
    if (ret != ESP_OK) {
        goto fail;
    }
    ret = copy_bounded(mqtt->username, sizeof(mqtt->username),
                       bundle->mqtt_username);
    if (ret != ESP_OK) {
        goto fail;
    }
    ret = copy_bounded(mqtt->password, sizeof(mqtt->password),
                       bundle->mqtt_password);
    if (ret != ESP_OK) {
        goto fail;
    }
    ret = copy_bounded(mqtt->client_id, sizeof(mqtt->client_id),
                       bundle->mqtt_client_id);
    if (ret == ESP_OK) {
        return ESP_OK;
    }

fail:
    iot_provisioning_runtime_clear_product_config(wifi, mqtt);
    return ret;
}

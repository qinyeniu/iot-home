#include "iot_provisioning_runtime_commit_map.h"

#include <stdio.h>
#include <string.h>

static int s_failures;

#define CHECK(condition) do {                                         \
    if (!(condition)) {                                               \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,    \
               __LINE__);                                             \
        ++s_failures;                                                 \
    }                                                                 \
} while (0)

static void test_bundle_maps_to_product_config(void)
{
    iot_prov_bundle_t bundle = {0};
    iot_wifi_config_t wifi;
    iot_mqtt_config_t mqtt;

    strcpy(bundle.wifi_ssid, "HomeWiFi");
    strcpy(bundle.wifi_password, "wifi-password");
    strcpy(bundle.mqtt_uri, "mqtt://mqtt.example.com:1883");
    strcpy(bundle.mqtt_username, "gateway");
    strcpy(bundle.mqtt_password, "mqtt-secret");
    strcpy(bundle.mqtt_client_id, "gw-001");

    CHECK(iot_provisioning_runtime_map_bundle(
              &bundle, &wifi, &mqtt) == ESP_OK);
    CHECK(strcmp(wifi.ssid, "HomeWiFi") == 0);
    CHECK(strcmp(wifi.password, "wifi-password") == 0);
    CHECK(strcmp(mqtt.uri, "mqtt://mqtt.example.com:1883") == 0);
    CHECK(strcmp(mqtt.username, "gateway") == 0);
    CHECK(strcmp(mqtt.password, "mqtt-secret") == 0);
    CHECK(strcmp(mqtt.client_id, "gw-001") == 0);
}

static void test_bundle_mapping_rejects_invalid_arguments(void)
{
    iot_prov_bundle_t bundle = {0};
    iot_wifi_config_t wifi;
    iot_mqtt_config_t mqtt;

    CHECK(iot_provisioning_runtime_map_bundle(
              NULL, &wifi, &mqtt) == ESP_ERR_INVALID_ARG);
    CHECK(iot_provisioning_runtime_map_bundle(
              &bundle, NULL, &mqtt) == ESP_ERR_INVALID_ARG);
    CHECK(iot_provisioning_runtime_map_bundle(
              &bundle, &wifi, NULL) == ESP_ERR_INVALID_ARG);
}

int main(void)
{
    test_bundle_maps_to_product_config();
    test_bundle_mapping_rejects_invalid_arguments();
    return s_failures == 0 ? 0 : 1;
}

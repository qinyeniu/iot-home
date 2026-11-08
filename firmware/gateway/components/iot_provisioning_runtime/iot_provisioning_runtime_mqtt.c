#include "iot_provisioning_runtime_mqtt.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "iot_mqtt_client.h"

static iot_mqtt_client_t *s_client;
static iot_prov_mqtt_test_config_t s_config;
static iot_provisioning_runtime_mqtt_event_cb_t s_event_cb;
static void *s_event_context;
static portMUX_TYPE s_callback_mux = portMUX_INITIALIZER_UNLOCKED;

static void clear_mqtt_config(void)
{
    volatile unsigned char *p = (volatile unsigned char *)&s_config;

    for (size_t i = 0U; i < sizeof(s_config); ++i) {
        p[i] = 0U;
    }
}

static void notify_event(iot_prov_mqtt_event_t event)
{
    iot_provisioning_runtime_mqtt_event_cb_t callback;
    void *context;

    taskENTER_CRITICAL(&s_callback_mux);
    callback = s_event_cb;
    context = s_event_context;
    taskEXIT_CRITICAL(&s_callback_mux);

    if (callback != NULL) {
        callback(event, context);
    }
}

static void mqtt_connected(void *arg)
{
    (void)arg;
    notify_event(IOT_PROV_MQTT_EVENT_CONNECTED);
}

static void mqtt_disconnected(void *arg)
{
    (void)arg;
    notify_event(IOT_PROV_MQTT_EVENT_DISCONNECTED);
}

esp_err_t iot_provisioning_runtime_mqtt_start(
    const iot_prov_mqtt_test_config_t *config,
    iot_provisioning_runtime_mqtt_event_cb_t event_cb,
    void *context)
{
    const iot_mqtt_client_callbacks_t callbacks = {
        .on_connected = mqtt_connected,
        .on_disconnected = mqtt_disconnected,
        .on_data = NULL,
    };
    iot_mqtt_client_config_t client_config;
    esp_err_t ret;

    if (config == NULL || event_cb == NULL || config->uri[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    if (strncmp(config->uri, "mqtt://", 7U) != 0) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (s_client != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    s_config = *config;
    taskENTER_CRITICAL(&s_callback_mux);
    s_event_cb = event_cb;
    s_event_context = context;
    taskEXIT_CRITICAL(&s_callback_mux);

    memset(&client_config, 0, sizeof(client_config));
    client_config.uri = s_config.uri;
    client_config.username =
        s_config.username[0] != '\0' ? s_config.username : NULL;
    client_config.password =
        s_config.password[0] != '\0' ? s_config.password : NULL;
    client_config.client_id =
        s_config.client_id[0] != '\0' ? s_config.client_id : NULL;

    ret = iot_mqtt_client_create(&client_config, &callbacks, NULL, &s_client);
    if (ret == ESP_OK) {
        ret = iot_mqtt_client_start(s_client);
    }
    if (ret != ESP_OK) {
        if (s_client != NULL) {
            (void)iot_mqtt_client_destroy(s_client);
            s_client = NULL;
        }
        taskENTER_CRITICAL(&s_callback_mux);
        s_event_cb = NULL;
        s_event_context = NULL;
        taskEXIT_CRITICAL(&s_callback_mux);
        clear_mqtt_config();
    }
    return ret;
}

esp_err_t iot_provisioning_runtime_mqtt_stop(void)
{
    esp_err_t ret = ESP_OK;

    taskENTER_CRITICAL(&s_callback_mux);
    s_event_cb = NULL;
    s_event_context = NULL;
    taskEXIT_CRITICAL(&s_callback_mux);
    if (s_client != NULL) {
        ret = iot_mqtt_client_destroy(s_client);
        s_client = NULL;
    }
    clear_mqtt_config();
    return ret;
}

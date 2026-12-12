#include "iot_provisioning_runtime.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#ifndef IOT_PROVISIONING_RUNTIME_HOST_TEST
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "iot_provisioning_runtime_commit.h"
#include "iot_provisioning_runtime_http.h"
#include "iot_provisioning_runtime_worker.h"
#endif

static bool s_initialized;
static bool s_running;

#ifndef IOT_PROVISIONING_RUNTIME_HOST_TEST
static bool s_owns_netif;
static bool s_owns_event_loop;
static bool s_wifi_initialized;
static bool s_wifi_started;
static esp_netif_t *s_ap_netif;
static esp_netif_t *s_sta_netif;

static esp_err_t runtime_platform_stop(void);

static esp_err_t runtime_platform_start(char *ssid, size_t capacity)
{
    uint8_t mac[6];
    wifi_init_config_t wifi_init_config = WIFI_INIT_CONFIG_DEFAULT();
    wifi_config_t ap_config = {0};
    esp_err_t ret;

    esp_log_level_set("wifi", ESP_LOG_INFO);

    ret = esp_netif_init();
    if (ret == ESP_OK) {
        s_owns_netif = true;
    } else if (ret == ESP_ERR_INVALID_STATE) {
        s_owns_netif = false;
    } else {
        return ret;
    }

    ret = esp_event_loop_create_default();
    if (ret == ESP_OK) {
        s_owns_event_loop = true;
    } else if (ret == ESP_ERR_INVALID_STATE) {
        s_owns_event_loop = false;
    } else {
        (void)runtime_platform_stop();
        return ret;
    }

    s_ap_netif = esp_netif_create_default_wifi_ap();
    if (s_ap_netif == NULL) {
        (void)runtime_platform_stop();
        return ESP_FAIL;
    }

    /* Candidate Wi-Fi tests need their own DHCP client and got-IP events. */
    s_sta_netif = esp_netif_create_default_wifi_sta();
    if (s_sta_netif == NULL) {
        (void)runtime_platform_stop();
        return ESP_FAIL;
    }

    ret = esp_wifi_init(&wifi_init_config);
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }
    s_wifi_initialized = true;

    ret = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }

    ret = esp_wifi_get_mac(WIFI_IF_AP, mac);
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }

    ret = iot_provisioning_runtime_make_ap_ssid(mac, ssid, capacity);
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }

    ret = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }

    // HT40 on 2.4 GHz makes phones flap between the setup AP and cellular.
    ret = esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }

    ap_config.ap.ssid_len = (uint8_t)strlen(ssid);
    memcpy(ap_config.ap.ssid, ssid, ap_config.ap.ssid_len);
    ap_config.ap.channel = 1;
    ap_config.ap.authmode = WIFI_AUTH_OPEN;
    /* Keep spare station slots for rapid client reconnects during provisioning. */
    ap_config.ap.max_connection = 4;
    ap_config.ap.pmf_cfg.required = false;

    ret = esp_wifi_set_config(WIFI_IF_AP, &ap_config);
    memset(&ap_config, 0, sizeof(ap_config));
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }

    // Home 2.4 GHz APs in CN often run on channel 12/13. Without this the
    // provisioning STA join fails with WIFI_ASSOC_TIMEOUT on those channels.
    const wifi_country_t country = {
        .cc = {'C', 'N'},
        .schan = 1,
        .nchan = 13,
        .policy = WIFI_COUNTRY_POLICY_MANUAL,
    };
    ret = esp_wifi_set_country(&country);
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }

    ret = esp_wifi_start();
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }
    s_wifi_started = true;

    ret = iot_provisioning_runtime_commit_init();
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }

    ret = iot_provisioning_runtime_http_start(
        ssid, "mvp-1", s_ap_netif,
        iot_provisioning_runtime_worker_enqueue_test,
        iot_provisioning_runtime_worker_cancel_test, NULL,
        iot_provisioning_runtime_commit_handler, NULL);
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }

    ret = iot_provisioning_runtime_worker_start();
    if (ret != ESP_OK) {
        (void)runtime_platform_stop();
        return ret;
    }
    return ESP_OK;
}

static esp_err_t runtime_platform_stop(void)
{
    esp_err_t first_error = ESP_OK;
    esp_err_t ret;

    ret = iot_provisioning_runtime_worker_stop();
    if (first_error == ESP_OK) {
        first_error = ret;
    }

    ret = iot_provisioning_runtime_http_stop();
    if (first_error == ESP_OK) {
        first_error = ret;
    }

    ret = iot_provisioning_runtime_commit_stop();
    if (first_error == ESP_OK) {
        first_error = ret;
    }

    if (s_wifi_started) {
        ret = esp_wifi_stop();
        if (first_error == ESP_OK) {
            first_error = ret;
        }
        s_wifi_started = false;
    }

    if (s_wifi_initialized) {
        ret = esp_wifi_deinit();
        if (first_error == ESP_OK) {
            first_error = ret;
        }
        s_wifi_initialized = false;
    }

    if (s_sta_netif != NULL) {
        esp_netif_destroy_default_wifi(s_sta_netif);
        s_sta_netif = NULL;
    }

    if (s_ap_netif != NULL) {
        esp_netif_destroy_default_wifi(s_ap_netif);
        s_ap_netif = NULL;
    }

    if (s_owns_event_loop) {
        esp_event_loop_delete_default();
        s_owns_event_loop = false;
    }

    if (s_owns_netif) {
        esp_netif_deinit();
        s_owns_netif = false;
    }

    return first_error;
}
#else
static esp_err_t runtime_platform_start(char *ssid, size_t capacity)
{
    (void)ssid;
    (void)capacity;
    return ESP_OK;
}

static esp_err_t runtime_platform_stop(void)
{
    return ESP_OK;
}
#endif

esp_err_t iot_provisioning_runtime_make_ap_ssid(
    const uint8_t mac[6],
    char *ssid,
    size_t capacity)
{
    if (mac == NULL || ssid == NULL ||
        capacity < IOT_PROVISIONING_AP_SSID_CAPACITY) {
        return ESP_ERR_INVALID_ARG;
    }

    const int written = snprintf(ssid, capacity, "IoT-Home-%02X%02X",
                                 mac[4], mac[5]);
    if (written < 0 ||
        (size_t)written >= IOT_PROVISIONING_AP_SSID_CAPACITY) {
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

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
    if (s_running) {
        return ESP_OK;
    }

    char ssid[IOT_PROVISIONING_AP_SSID_CAPACITY];
    const esp_err_t ret = runtime_platform_start(ssid, sizeof(ssid));
    if (ret == ESP_OK) {
        s_running = true;
    }
    return ret;
}

esp_err_t iot_provisioning_runtime_stop(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_running) {
        return ESP_OK;
    }

    const esp_err_t ret = runtime_platform_stop();
    s_running = false;
    return ret;
}

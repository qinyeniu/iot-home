#include "iot_provisioning_runtime.h"

#include <stdint.h>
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

static void test_start_before_init_is_rejected(void)
{
    CHECK(iot_provisioning_runtime_start() == ESP_ERR_INVALID_STATE);
}

static void test_make_ap_ssid_from_mac_tail(void)
{
    const uint8_t mac[6] = {0x24, 0x0A, 0xC4, 0x11, 0x3F, 0x9A};
    char ssid[14];

    CHECK(iot_provisioning_runtime_make_ap_ssid(
              mac, ssid, sizeof(ssid)) == ESP_OK);
    CHECK(strcmp(ssid, "IoT-Home-3F9A") == 0);
}

static void test_make_ap_ssid_rejects_invalid_arguments(void)
{
    const uint8_t mac[6] = {0x24, 0x0A, 0xC4, 0x11, 0x3F, 0x9A};
    char ssid[4];
    char valid_ssid[14];

    CHECK(iot_provisioning_runtime_make_ap_ssid(
              NULL, valid_ssid, sizeof(valid_ssid)) == ESP_ERR_INVALID_ARG);
    CHECK(iot_provisioning_runtime_make_ap_ssid(
              mac, NULL, sizeof(valid_ssid)) == ESP_ERR_INVALID_ARG);
    CHECK(iot_provisioning_runtime_make_ap_ssid(
              mac, ssid, sizeof(ssid)) == ESP_ERR_INVALID_ARG);
}

int main(void)
{
    test_start_before_init_is_rejected();
    test_make_ap_ssid_from_mac_tail();
    test_make_ap_ssid_rejects_invalid_arguments();
    return s_failures == 0 ? 0 : 1;
}

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "iot_ssd1306.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Callbacks provided by main.c so local_control can reuse existing logic. */
typedef void (*local_control_mqtt_pub_t)(const char *topic_suffix,
                                         const char *payload,
                                         bool retained);
typedef bool (*local_control_onoff_send_t)(uint16_t addr, const char *command);
typedef uint16_t (*local_control_active_child_t)(void);

/* Snapshot of the latest cached sensor values for one Zigbee child.
 * Mirror of iot_zb_node_t so local_control does not depend on the model. */
typedef struct {
    uint16_t addr;
    int16_t temp_raw;      /* 0.01 C */
    uint16_t hum_raw;      /* 0.01 %RH */
    int16_t pressure_raw;  /* 0.1 hPa */
    uint16_t eco2_ppm;
    uint16_t tvoc_ppb;
    uint8_t occupancy;    /* 0/1 */
    uint8_t valid;       /* IOT_ZB_MASK_* bits */
    uint8_t onoff_valid;
    uint8_t onoff_value;
} local_control_node_info_t;

typedef bool (*local_control_node_info_get_t)(
    uint16_t addr, local_control_node_info_t *out);

/* Enumerate the short addresses of all active Zigbee children.
 * Returns the number of addresses copied into addrs. */
typedef uint8_t (*local_control_node_list_t)(
    uint16_t *addrs, uint8_t max_count);

typedef struct {
    local_control_mqtt_pub_t mqtt_publish;
    local_control_onoff_send_t onoff_send;
    local_control_active_child_t get_active_rf_addr;
    local_control_node_info_get_t get_node_info;
    local_control_node_list_t list_nodes;
} local_control_api_t;

/** Initialize the local control UI (rotary encoder + OLED menus). */

/** Return true when the local control UI is active and owns the OLED. */
bool local_control_is_active(void);

esp_err_t local_control_init(iot_ssd1306_t *oled,
                             const local_control_api_t *api);

#ifdef __cplusplus
}
#endif

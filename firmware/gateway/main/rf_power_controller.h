/*
 * RF power controller component - extracted from gateway main.c.
 *
 * Handles gateway-side automatic TX power control (ATPC), RF policy
 * QUERY/SET/AUTO, tx backoff and Zigbee APS report handling.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_zigbee_core.h"

/* Cluster/endpoint constants shared with main.c Zigbee endpoint setup. */
#define RF_POWER_CLUSTER_ID     0xFC10
#define RF_ZB_ENDPOINT          10

/* MQTT publish callback (registered by main.c). */
typedef void (*rf_power_controller_mqtt_pub_t)(const char *topic_suffix,
                                               const char *payload,
                                               bool retained);

/* Active-child check callback (registered by main.c). */
typedef bool (*rf_power_controller_active_child_cb_t)(uint16_t addr);

void rf_power_controller_set_mqtt_publisher(rf_power_controller_mqtt_pub_t pub);
void rf_power_controller_set_active_child_check(rf_power_controller_active_child_cb_t cb);

void rf_power_controller_init(void);
void rf_power_controller_periodic(void);
void rf_power_controller_health_check(void);

/* Zigbee callbacks (register these with the ESP-Zigbee stack). */
void rf_power_controller_aps_data_confirm(esp_zb_apsde_data_confirm_t confirm);
bool rf_power_controller_aps_indication(esp_zb_apsde_data_ind_t ind);

/* Zigbee event hooks. */
void rf_power_controller_on_announce(uint16_t addr);
void rf_power_controller_publish_querying(uint16_t addr, const char *request_id);
void rf_power_controller_on_leave(uint16_t addr);

/* State queries used by MQTT command handling in main.c. */
uint16_t rf_power_controller_get_active_addr(void);

/* MQTT command entry points. */
void rf_power_controller_mqtt_query(const char *request_id);
void rf_power_controller_mqtt_set_manual(int8_t power_dbm, const char *request_id);
void rf_power_controller_mqtt_set_auto(const char *request_id);

/*
 * Gateway remote control for node A (P1 extension, 2026-10-29).
 * Reuses the private RF APS channel with an 8-byte V2 frame.
 * Command codes: 0x10 = debug ON, 0x11 = debug OFF,
 * 0x12 = set report interval (interval_x10s, big-endian in bytes [5..6]).
 */
#define RF_REMOTE_CMD_DEBUG_ON            0x10
#define RF_REMOTE_CMD_DEBUG_OFF           0x11
#define RF_REMOTE_CMD_SET_REPORT_INTERVAL 0x12

void rf_power_controller_send_debug_mode(uint16_t addr, bool on);
void rf_power_controller_send_report_interval(uint16_t addr,
                                               uint16_t interval_x10s,
                                               const char *request_id);

/* Node-B actuator forwarding (2026-11-01).
 * Command codes: 0x20 relay, 0x21 buzzer, 0x22 fan, 0x23 servo,
 * 0x24 WS2812 (R,G,B), 0x25 audio (reserved).
 * Payload bytes are copied verbatim into frame bytes [5..7].
 */
#define RF_NODEB_CMD_RELAY   0x20
#define RF_NODEB_CMD_BUZZER  0x21
#define RF_NODEB_CMD_FAN     0x22
#define RF_NODEB_CMD_SERVO   0x23
#define RF_NODEB_CMD_WS2812 0x24
#define RF_NODEB_CMD_AUDIO  0x25

esp_err_t rf_power_controller_send_nodeb_cmd(uint16_t addr, uint8_t cmd,
                                             const uint8_t *payload,
                                             size_t payload_len);

#if defined(RF_COMMAND_QUEUE_ENABLED) && RF_COMMAND_QUEUE_ENABLED
esp_err_t rf_power_controller_local_console_start(void);
#endif

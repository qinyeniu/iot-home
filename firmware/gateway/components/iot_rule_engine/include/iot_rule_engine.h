/*
 * IoT-Home gateway rule engine.
 *
 * Lightweight local rule engine that runs on the Zigbee coordinator so
 * cross-node automation keeps working while Wi-Fi/MQTT is down.
 *
 * Design (see docs/IOT_SYSTEM_ARCHITECTURE_2026-10-28.md §4):
 * - Cloud persists rules and pushes them via MQTT rule/set (QoS1, retained).
 * - This component caches the rule set in NVS and evaluates conditions on
 *   every telemetry update.
 * - Actions are executed locally (ZCL commands) and do not depend on MQTT.
 * - rule/ack reports activation/conflict/error back to the cloud.
 * - alert events are published on the gateway alert topic.
 * - rule_event reports one local execution (trigger snapshot, action
 *   results, dispatch status) on iot-home/{gw}/rule_event.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Maximum number of cached rules. */
#define IOT_RULE_MAX_RULES        8
/* Maximum NVS storage per rule (JSON payload). */
#define IOT_RULE_MAX_JSON_LEN     512
/* NVS namespace used for the rule cache. */
#define IOT_RULE_NVS_NAMESPACE   "gwrules"

/* Metric names understood by the condition evaluator. */
#define IOT_RULE_METRIC_TEMP        "temperature"
#define IOT_RULE_METRIC_HUM           "humidity"
#define IOT_RULE_METRIC_LUX           "lux"
#define IOT_RULE_METRIC_PRESSURE      "pressure"
#define IOT_RULE_METRIC_ECO2         "eco2"
#define IOT_RULE_METRIC_TVOC         "tvoc"
#define IOT_RULE_METRIC_OCCUPANCY    "occupancy"
#define IOT_RULE_METRIC_RADAR        "radar_presence"
#define IOT_RULE_METRIC_ONOFF        "on_off"

/* Rule action types. */
#define IOT_RULE_ACTION_COMMAND      "command"
#define IOT_RULE_ACTION_ALERT        "alert"
#define IOT_RULE_ACTION_DELAY        "delay"

/* rule_ack status values. */
#define IOT_RULE_ACK_ACTIVE         "active"
#define IOT_RULE_ACK_CONFLICT       "conflict"
#define IOT_RULE_ACK_ERROR         "error"
#define IOT_RULE_ACK_DELETED        "deleted"

/* rule_set operations. */
#define IOT_RULE_OP_UPSERT          "upsert"
#define IOT_RULE_OP_DELETE          "delete"
#define IOT_RULE_OP_ENABLE          "enable"
#define IOT_RULE_OP_DISABLE         "disable"

/* Latest cached sensor snapshot for one node (mirrors iot_zb_node_t). */
typedef struct {
    uint16_t addr;
    float temperature;      /* °C */
    float humidity;         /* %RH */
    float lux;
    float pressure;         /* hPa */
    uint16_t eco2_ppm;
    uint16_t tvoc_ppb;
    uint8_t occupancy;      /* 0/1 */
    uint8_t radar_state;    /* 0 none, 1 moving, 2 static, 3 both */
    uint8_t radar_detect_cm;
    uint8_t onoff;          /* 0/1 when onoff_valid */
    uint8_t valid_mask;     /* IOT_ZB_MASK_* bits */
    uint8_t onoff_valid;
} iot_rule_metric_snapshot_t;

/* MQTT publish callback (topic suffix under iot-home/{gw}). */
typedef void (*iot_rule_mqtt_pub_t)(const char *topic_suffix,
                                    const char *payload,
                                    bool retained);

/* Execute a local command action. payload_json may be NULL. */
typedef bool (*iot_rule_command_exec_t)(uint16_t short_addr,
                                        const char *command,
                                        const char *payload_json);

/* Query the latest metric snapshot for a node. Returns false when unknown. */
typedef bool (*iot_rule_metric_get_t)(uint16_t short_addr,
                                      iot_rule_metric_snapshot_t *out);

/* Callbacks registered by the application (main.c). */
typedef struct {
    iot_rule_mqtt_pub_t mqtt_publish;
    iot_rule_command_exec_t command_exec;
    iot_rule_metric_get_t metric_get;
} iot_rule_engine_callbacks_t;

/**
 * Initialize the rule engine and load cached rules from NVS.
 * Callbacks must remain valid for the lifetime of the engine.
 */
esp_err_t iot_rule_engine_init(const iot_rule_engine_callbacks_t *callbacks);

/** Return true after successful init. */
bool iot_rule_engine_ready(void);

/**
 * Handle a cloud rule_set message (unified envelope payload).
 * Parses op/rule, validates, persists to NVS and publishes rule/ack.
 */
void iot_rule_engine_handle_rule_set(const char *payload);

/**
 * Evaluate all enabled rules against the latest telemetry for a node.
 * Called by main.c whenever a Zigbee report updates a node.
 */
void iot_rule_engine_on_telemetry(uint16_t addr);

/**
 * Execute delayed rule actions whose due time has elapsed.
 * Must be called periodically from the same task as on_telemetry; this
 * function never blocks and executes each scheduled action at most once.
 */
void iot_rule_engine_tick(void);

/** Delete all cached rules (used by tests / factory reset). */
esp_err_t iot_rule_engine_clear_all(void);

/** Return the number of currently cached rules. */
uint8_t iot_rule_engine_count(void);

#ifdef __cplusplus
}
#endif


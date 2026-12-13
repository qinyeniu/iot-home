#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_NODEB_PAYLOAD_MAX_LEN 3U
#define IOT_NODEB_FRAME_LEN 8U
#define IOT_NODEB_FRAME_MAGIC0 0x52U
#define IOT_NODEB_FRAME_MAGIC1 0x46U
#define IOT_NODEB_FRAME_VERSION 2U

#define IOT_NODEB_CMD_RELAY  0x20U
#define IOT_NODEB_CMD_BUZZER 0x21U
#define IOT_NODEB_CMD_FAN    0x22U
#define IOT_NODEB_CMD_SERVO  0x23U
#define IOT_NODEB_CMD_WS2812 0x24U

typedef enum {
    IOT_NODEB_PAYLOAD_OK = 0,
    IOT_NODEB_PAYLOAD_UNSUPPORTED_COMMAND,
    IOT_NODEB_PAYLOAD_INVALID_ARG,
    IOT_NODEB_PAYLOAD_INVALID_VALUE,
} iot_nodeb_payload_result_t;

/* Map a JSON command name to the node B RF command code. */
bool iot_nodeb_command_code(const char *command, uint8_t *code);

/*
 * Encode a node B actuator payload into the 1-3 byte RF layout.
 *
 * payload may be NULL (treated as an empty object). On success out_len is
 * 1-3; on failure out_len is set to 0 and out is left untouched.
 */
iot_nodeb_payload_result_t
iot_nodeb_payload_encode(const char *command, const cJSON *payload,
                         uint8_t out[IOT_NODEB_PAYLOAD_MAX_LEN],
                         size_t *out_len);

/*
 * Build the 8-byte private RF frame consumed by node B
 * (node_control_command_parse). Returns false on invalid arguments.
 */
bool iot_nodeb_frame_build(uint8_t code, uint8_t sequence,
                           const uint8_t *payload, size_t payload_len,
                           uint8_t out[IOT_NODEB_FRAME_LEN]);

/*
 * Return how long to wait before the next node B transmission so that two
 * APS requests are never queued back-to-back. Handles 32-bit millis wrap.
 * last_ms == 0 means no previous transmission.
 */
uint32_t iot_nodeb_tx_gap_ms(uint32_t last_ms, uint32_t now_ms,
                             uint32_t min_gap_ms);

/* Rule actions fire right after the triggering telemetry burst. Wait once
 * before the first command of a burst so the Zigbee stack can finish
 * receiving the remaining metric frames, then dispatch subsequent actions
 * without repeating the settle delay. */
#define IOT_NODEB_RULE_SETTLE_MS        800U
#define IOT_NODEB_RULE_BURST_WINDOW_MS 2000U

/*
 * Return the settle delay for a rule action. last_action_ms == 0 or an
 * elapsed time at/after the burst window means a new burst. Handles
 * 32-bit millis wrap.
 */
uint32_t iot_nodeb_rule_settle_ms(uint32_t last_action_ms, uint32_t now_ms);

const char *
iot_nodeb_payload_result_to_string(iot_nodeb_payload_result_t result);

#ifdef __cplusplus
}
#endif

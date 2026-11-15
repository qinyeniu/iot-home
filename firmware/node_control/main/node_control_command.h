#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_NODE_RF_PACKET_LEN 8U
#define IOT_NODE_RF_PACKET_MAGIC0 0x52U
#define IOT_NODE_RF_PACKET_MAGIC1 0x46U
#define IOT_NODE_RF_PACKET_VERSION 2U

#define IOT_NODE_RF_CMD_RELAY  0x20U
#define IOT_NODE_RF_CMD_BUZZER 0x21U
#define IOT_NODE_RF_CMD_FAN    0x22U
#define IOT_NODE_RF_CMD_SERVO  0x23U
#define IOT_NODE_RF_CMD_WS2812 0x24U
#define IOT_NODE_RF_CMD_AUDIO  0x25U

#define IOT_NODE_SERVO_PULSE_MIN_US 500U
#define IOT_NODE_SERVO_PULSE_MAX_US 2500U

typedef enum {
    IOT_NODE_COMMAND_PARSE_OK = 0,
    IOT_NODE_COMMAND_PARSE_INVALID_ARG,
    IOT_NODE_COMMAND_PARSE_BAD_LENGTH,
    IOT_NODE_COMMAND_PARSE_BAD_HEADER,
    IOT_NODE_COMMAND_PARSE_UNKNOWN_COMMAND,
    IOT_NODE_COMMAND_PARSE_BAD_VALUE,
} iot_node_command_parse_result_t;

typedef enum {
    IOT_NODE_COMMAND_TARGET_RELAY = 0,
    IOT_NODE_COMMAND_TARGET_BUZZER,
    IOT_NODE_COMMAND_TARGET_FAN,
    IOT_NODE_COMMAND_TARGET_SERVO,
    IOT_NODE_COMMAND_TARGET_WS2812,
    IOT_NODE_COMMAND_TARGET_AUDIO,
} iot_node_command_target_t;

typedef struct {
    iot_node_command_target_t target;
    uint8_t code;
    uint8_t value;
    uint16_t pulse_us;
    uint32_t rgb; /* 0xRRGGBB */
} iot_node_command_t;

/*
 * 解析网关下发的 8 字节私有 RF 帧。
 * 失败时不修改 out；调用方必须先判断返回值再执行任何硬件动作。
 */
iot_node_command_parse_result_t
iot_node_command_parse(const uint8_t *asdu, size_t length,
                       iot_node_command_t *out);

const char *
iot_node_command_parse_result_to_string(iot_node_command_parse_result_t result);

#ifdef __cplusplus
}
#endif

#include "node_control_command.h"

static iot_node_command_parse_result_t
parse_boolean_payload(const uint8_t *asdu, iot_node_command_target_t target,
                      iot_node_command_t *command)
{
    if (asdu[5] > 1U) {
        return IOT_NODE_COMMAND_PARSE_BAD_VALUE;
    }
    command->target = target;
    command->value = asdu[5];
    return IOT_NODE_COMMAND_PARSE_OK;
}

iot_node_command_parse_result_t
iot_node_command_parse(const uint8_t *asdu, size_t length,
                       iot_node_command_t *out)
{
    if (asdu == NULL || out == NULL) {
        return IOT_NODE_COMMAND_PARSE_INVALID_ARG;
    }
    if (length != IOT_NODE_RF_PACKET_LEN) {
        return IOT_NODE_COMMAND_PARSE_BAD_LENGTH;
    }
    if (asdu[0] != IOT_NODE_RF_PACKET_MAGIC0 ||
        asdu[1] != IOT_NODE_RF_PACKET_MAGIC1 ||
        asdu[2] != IOT_NODE_RF_PACKET_VERSION) {
        return IOT_NODE_COMMAND_PARSE_BAD_HEADER;
    }

    iot_node_command_t parsed = {
        .code = asdu[3],
    };
    iot_node_command_parse_result_t result = IOT_NODE_COMMAND_PARSE_OK;

    switch (parsed.code) {
    case IOT_NODE_RF_CMD_RELAY:
        result = parse_boolean_payload(asdu, IOT_NODE_COMMAND_TARGET_RELAY,
                                       &parsed);
        break;
    case IOT_NODE_RF_CMD_BUZZER:
        result = parse_boolean_payload(asdu, IOT_NODE_COMMAND_TARGET_BUZZER,
                                       &parsed);
        break;
    case IOT_NODE_RF_CMD_FAN:
        if (asdu[5] > 2U) {
            result = IOT_NODE_COMMAND_PARSE_BAD_VALUE;
        } else {
            parsed.target = IOT_NODE_COMMAND_TARGET_FAN;
            parsed.value = asdu[5];
        }
        break;
    case IOT_NODE_RF_CMD_SERVO:
        parsed.pulse_us = (uint16_t)(((uint16_t)asdu[5] << 8) | asdu[6]);
        if (parsed.pulse_us < IOT_NODE_SERVO_PULSE_MIN_US ||
            parsed.pulse_us > IOT_NODE_SERVO_PULSE_MAX_US) {
            result = IOT_NODE_COMMAND_PARSE_BAD_VALUE;
        } else {
            parsed.target = IOT_NODE_COMMAND_TARGET_SERVO;
        }
        break;
    case IOT_NODE_RF_CMD_WS2812:
        parsed.target = IOT_NODE_COMMAND_TARGET_WS2812;
        parsed.rgb = ((uint32_t)asdu[5] << 16) |
                     ((uint32_t)asdu[6] << 8) |
                     (uint32_t)asdu[7];
        break;
    case IOT_NODE_RF_CMD_AUDIO:
        parsed.target = IOT_NODE_COMMAND_TARGET_AUDIO;
        break;
    default:
        result = IOT_NODE_COMMAND_PARSE_UNKNOWN_COMMAND;
        break;
    }

    if (result == IOT_NODE_COMMAND_PARSE_OK) {
        *out = parsed;
    }
    return result;
}

const char *
iot_node_command_parse_result_to_string(iot_node_command_parse_result_t result)
{
    switch (result) {
    case IOT_NODE_COMMAND_PARSE_OK:
        return "ok";
    case IOT_NODE_COMMAND_PARSE_INVALID_ARG:
        return "invalid_arg";
    case IOT_NODE_COMMAND_PARSE_BAD_LENGTH:
        return "bad_length";
    case IOT_NODE_COMMAND_PARSE_BAD_HEADER:
        return "bad_header";
    case IOT_NODE_COMMAND_PARSE_UNKNOWN_COMMAND:
        return "unknown_command";
    case IOT_NODE_COMMAND_PARSE_BAD_VALUE:
        return "bad_value";
    default:
        return "invalid_result";
    }
}

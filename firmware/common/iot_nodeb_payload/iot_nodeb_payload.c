#include "iot_nodeb_payload.h"

#include <limits.h>
#include <string.h>

typedef struct {
    const char *name;
    uint8_t code;
} nodeb_command_map_t;

static const nodeb_command_map_t s_command_map[] = {
    {"relay", IOT_NODEB_CMD_RELAY},
    {"buzzer", IOT_NODEB_CMD_BUZZER},
    {"fan", IOT_NODEB_CMD_FAN},
    {"servo", IOT_NODEB_CMD_SERVO},
    {"ws2812", IOT_NODEB_CMD_WS2812},
};

static bool number_to_int(const cJSON *item, long long *out)
{
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    const double raw = item->valuedouble;
    if (raw < (double)LLONG_MIN || raw > (double)LLONG_MAX) {
        return false;
    }
    const long long value = (long long)raw;
    if ((double)value != raw) {
        return false;
    }
    *out = value;
    return true;
}

static bool int_in_range(const cJSON *item, long long low, long long high,
                         long long *out)
{
    long long value = 0;
    if (!number_to_int(item, &value) || value < low || value > high) {
        return false;
    }
    *out = value;
    return true;
}

bool iot_nodeb_command_code(const char *command, uint8_t *code)
{
    if (command == NULL || code == NULL) {
        return false;
    }
    for (size_t i = 0; i < sizeof(s_command_map) / sizeof(s_command_map[0]);
         ++i) {
        if (strcmp(command, s_command_map[i].name) == 0) {
            *code = s_command_map[i].code;
            return true;
        }
    }
    return false;
}

static iot_nodeb_payload_result_t encode_relay(const cJSON *payload,
                                               uint8_t *out, size_t *out_len)
{
    long long value = 0;
    const cJSON *value_item = cJSON_GetObjectItem(payload, "value");
    if (value_item != NULL) {
        if (!int_in_range(value_item, 0, 1, &value)) {
            return IOT_NODEB_PAYLOAD_INVALID_VALUE;
        }
        out[0] = (uint8_t)value;
        *out_len = 1;
        return IOT_NODEB_PAYLOAD_OK;
    }

    const cJSON *state = cJSON_GetObjectItem(payload, "state");
    if (!cJSON_IsString(state)) {
        return IOT_NODEB_PAYLOAD_INVALID_VALUE;
    }
    if (strcmp(state->valuestring, "on") == 0) {
        out[0] = 1;
    } else if (strcmp(state->valuestring, "off") == 0) {
        out[0] = 0;
    } else {
        return IOT_NODEB_PAYLOAD_INVALID_VALUE;
    }
    *out_len = 1;
    return IOT_NODEB_PAYLOAD_OK;
}

static iot_nodeb_payload_result_t encode_scalar(const cJSON *payload,
                                                const char *key,
                                                long long low, long long high,
                                                uint8_t *out, size_t *out_len)
{
    long long value = 0;
    if (!int_in_range(cJSON_GetObjectItem(payload, key), low, high, &value)) {
        return IOT_NODEB_PAYLOAD_INVALID_VALUE;
    }
    out[0] = (uint8_t)value;
    *out_len = 1;
    return IOT_NODEB_PAYLOAD_OK;
}

static iot_nodeb_payload_result_t encode_servo(const cJSON *payload,
                                                uint8_t *out, size_t *out_len)
{
    long long pulse_us = 0;
    if (!int_in_range(cJSON_GetObjectItem(payload, "pulse_us"),
                      500, 2500, &pulse_us)) {
        return IOT_NODEB_PAYLOAD_INVALID_VALUE;
    }
    out[0] = (uint8_t)((pulse_us >> 8) & 0xFF);
    out[1] = (uint8_t)(pulse_us & 0xFF);
    *out_len = 2;
    return IOT_NODEB_PAYLOAD_OK;
}

static iot_nodeb_payload_result_t encode_ws2812(const cJSON *payload,
                                                uint8_t *out, size_t *out_len)
{
    const cJSON *rgb = cJSON_GetObjectItem(payload, "rgb");
    if (rgb != NULL) {
        long long value = 0;
        if (!int_in_range(rgb, 0, 0xFFFFFF, &value)) {
            return IOT_NODEB_PAYLOAD_INVALID_VALUE;
        }
        out[0] = (uint8_t)((value >> 16) & 0xFF);
        out[1] = (uint8_t)((value >> 8) & 0xFF);
        out[2] = (uint8_t)(value & 0xFF);
        *out_len = 3;
        return IOT_NODEB_PAYLOAD_OK;
    }

    const char *keys[3] = {"r", "g", "b"};
    for (size_t i = 0; i < 3; ++i) {
        long long channel = 0;
        if (!int_in_range(cJSON_GetObjectItem(payload, keys[i]),
                          0, 255, &channel)) {
            return IOT_NODEB_PAYLOAD_INVALID_VALUE;
        }
        out[i] = (uint8_t)channel;
    }
    *out_len = 3;
    return IOT_NODEB_PAYLOAD_OK;
}

iot_nodeb_payload_result_t
iot_nodeb_payload_encode(const char *command, const cJSON *payload,
                         uint8_t out[IOT_NODEB_PAYLOAD_MAX_LEN],
                         size_t *out_len)
{
    if (out_len == NULL) {
        return IOT_NODEB_PAYLOAD_INVALID_ARG;
    }
    *out_len = 0;
    if (command == NULL || out == NULL) {
        return IOT_NODEB_PAYLOAD_INVALID_ARG;
    }
    if (payload == NULL) {
        return IOT_NODEB_PAYLOAD_INVALID_VALUE;
    }

    if (strcmp(command, "relay") == 0) {
        return encode_relay(payload, out, out_len);
    }
    if (strcmp(command, "buzzer") == 0) {
        return encode_scalar(payload, "value", 0, 1, out, out_len);
    }
    if (strcmp(command, "fan") == 0) {
        return encode_scalar(payload, "mode", 0, 2, out, out_len);
    }
    if (strcmp(command, "servo") == 0) {
        return encode_servo(payload, out, out_len);
    }
    if (strcmp(command, "ws2812") == 0) {
        return encode_ws2812(payload, out, out_len);
    }
    return IOT_NODEB_PAYLOAD_UNSUPPORTED_COMMAND;
}

bool iot_nodeb_frame_build(uint8_t code, uint8_t sequence,
                           const uint8_t *payload, size_t payload_len,
                           uint8_t out[IOT_NODEB_FRAME_LEN])
{
    if (out == NULL || payload_len > IOT_NODEB_PAYLOAD_MAX_LEN) {
        return false;
    }
    if (payload == NULL && payload_len > 0) {
        return false;
    }

    memset(out, 0, IOT_NODEB_FRAME_LEN);
    out[0] = IOT_NODEB_FRAME_MAGIC0;
    out[1] = IOT_NODEB_FRAME_MAGIC1;
    out[2] = IOT_NODEB_FRAME_VERSION;
    out[3] = code;
    out[4] = sequence;
    if (payload_len > 0) {
        memcpy(&out[5], payload, payload_len);
    }
    return true;
}

uint32_t iot_nodeb_tx_gap_ms(uint32_t last_ms, uint32_t now_ms,
                             uint32_t min_gap_ms)
{
    if (last_ms == 0 || min_gap_ms == 0) {
        return 0;
    }
    const uint32_t elapsed = now_ms - last_ms;
    if (elapsed >= min_gap_ms) {
        return 0;
    }
    return min_gap_ms - elapsed;
}

uint32_t iot_nodeb_rule_settle_ms(uint32_t last_action_ms, uint32_t now_ms)
{
    if (last_action_ms == 0) {
        return IOT_NODEB_RULE_SETTLE_MS;
    }
    if (now_ms - last_action_ms >= IOT_NODEB_RULE_BURST_WINDOW_MS) {
        return IOT_NODEB_RULE_SETTLE_MS;
    }
    return 0;
}

const char *
iot_nodeb_payload_result_to_string(iot_nodeb_payload_result_t result)
{
    switch (result) {
    case IOT_NODEB_PAYLOAD_OK:
        return "ok";
    case IOT_NODEB_PAYLOAD_UNSUPPORTED_COMMAND:
        return "unsupported_command";
    case IOT_NODEB_PAYLOAD_INVALID_ARG:
        return "invalid_arg";
    case IOT_NODEB_PAYLOAD_INVALID_VALUE:
        return "invalid_value";
    default:
        return "invalid_result";
    }
}

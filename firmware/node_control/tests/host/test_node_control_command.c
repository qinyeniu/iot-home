#include <stdio.h>
#include <string.h>

#include "node_control_command.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static void make_frame(uint8_t frame[IOT_NODE_RF_PACKET_LEN], uint8_t code,
                       uint8_t p5, uint8_t p6, uint8_t p7)
{
    frame[0] = IOT_NODE_RF_PACKET_MAGIC0;
    frame[1] = IOT_NODE_RF_PACKET_MAGIC1;
    frame[2] = IOT_NODE_RF_PACKET_VERSION;
    frame[3] = code;
    frame[4] = 0U;
    frame[5] = p5;
    frame[6] = p6;
    frame[7] = p7;
}

static iot_node_command_parse_result_t
parse_frame(uint8_t code, uint8_t p5, uint8_t p6, uint8_t p7,
            iot_node_command_t *out)
{
    uint8_t frame[IOT_NODE_RF_PACKET_LEN];
    make_frame(frame, code, p5, p6, p7);
    return iot_node_command_parse(frame, sizeof(frame), out);
}

static void test_null_and_length(void)
{
    uint8_t frame[IOT_NODE_RF_PACKET_LEN] = {0};
    iot_node_command_t command;

    CHECK(iot_node_command_parse(NULL, sizeof(frame), &command) ==
          IOT_NODE_COMMAND_PARSE_INVALID_ARG);
    CHECK(iot_node_command_parse(frame, sizeof(frame), NULL) ==
          IOT_NODE_COMMAND_PARSE_INVALID_ARG);
    CHECK(iot_node_command_parse(frame, sizeof(frame) - 1U, &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_LENGTH);
    CHECK(iot_node_command_parse(frame, sizeof(frame) + 1U, &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_LENGTH);
}

static void test_header_checks(void)
{
    uint8_t frame[IOT_NODE_RF_PACKET_LEN];
    iot_node_command_t command;

    make_frame(frame, IOT_NODE_RF_CMD_RELAY, 1U, 0U, 0U);
    frame[0] = 0U;
    CHECK(iot_node_command_parse(frame, sizeof(frame), &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_HEADER);

    make_frame(frame, IOT_NODE_RF_CMD_RELAY, 1U, 0U, 0U);
    frame[1] = 0U;
    CHECK(iot_node_command_parse(frame, sizeof(frame), &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_HEADER);

    make_frame(frame, IOT_NODE_RF_CMD_RELAY, 1U, 0U, 0U);
    frame[2] = IOT_NODE_RF_PACKET_VERSION + 1U;
    CHECK(iot_node_command_parse(frame, sizeof(frame), &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_HEADER);
}

static void test_relay_and_buzzer(void)
{
    iot_node_command_t command;

    CHECK(parse_frame(IOT_NODE_RF_CMD_RELAY, 0U, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(command.target == IOT_NODE_COMMAND_TARGET_RELAY);
    CHECK(command.code == IOT_NODE_RF_CMD_RELAY);
    CHECK(command.value == 0U);

    CHECK(parse_frame(IOT_NODE_RF_CMD_RELAY, 1U, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(command.value == 1U);
    CHECK(parse_frame(IOT_NODE_RF_CMD_RELAY, 2U, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_VALUE);

    CHECK(parse_frame(IOT_NODE_RF_CMD_BUZZER, 1U, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(command.target == IOT_NODE_COMMAND_TARGET_BUZZER);
    CHECK(command.value == 1U);
    CHECK(parse_frame(IOT_NODE_RF_CMD_BUZZER, 0U, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(parse_frame(IOT_NODE_RF_CMD_BUZZER, 0xFFU, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_VALUE);
}

static void test_fan_modes(void)
{
    iot_node_command_t command;

    for (uint8_t mode = 0U; mode <= 2U; ++mode) {
        CHECK(parse_frame(IOT_NODE_RF_CMD_FAN, mode, 0U, 0U, &command) ==
              IOT_NODE_COMMAND_PARSE_OK);
        CHECK(command.target == IOT_NODE_COMMAND_TARGET_FAN);
        CHECK(command.value == mode);
    }
    CHECK(parse_frame(IOT_NODE_RF_CMD_FAN, 3U, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_VALUE);
    CHECK(parse_frame(IOT_NODE_RF_CMD_FAN, 0xFFU, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_VALUE);
}

static void test_servo_boundaries(void)
{
    iot_node_command_t command;

    CHECK(parse_frame(IOT_NODE_RF_CMD_SERVO, 0x01U, 0xF4U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(command.target == IOT_NODE_COMMAND_TARGET_SERVO);
    CHECK(command.pulse_us == IOT_NODE_SERVO_PULSE_MIN_US);

    CHECK(parse_frame(IOT_NODE_RF_CMD_SERVO, 0x09U, 0xC4U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(command.pulse_us == IOT_NODE_SERVO_PULSE_MAX_US);

    CHECK(parse_frame(IOT_NODE_RF_CMD_SERVO, 0x05U, 0xDCU, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(command.pulse_us == 1500U);

    CHECK(parse_frame(IOT_NODE_RF_CMD_SERVO, 0x01U, 0xF3U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_VALUE);
    CHECK(parse_frame(IOT_NODE_RF_CMD_SERVO, 0x09U, 0xC5U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_VALUE);
    CHECK(parse_frame(IOT_NODE_RF_CMD_SERVO, 0xFFU, 0xFFU, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_BAD_VALUE);
}

static void test_ws2812_and_audio(void)
{
    iot_node_command_t command;

    CHECK(parse_frame(IOT_NODE_RF_CMD_WS2812, 0x12U, 0x34U, 0x56U,
                      &command) == IOT_NODE_COMMAND_PARSE_OK);
    CHECK(command.target == IOT_NODE_COMMAND_TARGET_WS2812);
    CHECK(command.rgb == 0x123456U);

    CHECK(parse_frame(IOT_NODE_RF_CMD_WS2812, 0U, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(command.rgb == 0U);

    CHECK(parse_frame(IOT_NODE_RF_CMD_AUDIO, 0U, 0U, 0U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(command.target == IOT_NODE_COMMAND_TARGET_AUDIO);
}

static void test_unknown_command_and_output_preservation(void)
{
    iot_node_command_t command = {
        .target = IOT_NODE_COMMAND_TARGET_AUDIO,
        .code = 0xEEU,
        .value = 0xAAU,
        .pulse_us = 0xBBCCU,
        .rgb = 0xDDEEFFU,
    };
    const iot_node_command_t original = command;

    CHECK(parse_frame(0x00U, 1U, 2U, 3U, &command) ==
          IOT_NODE_COMMAND_PARSE_UNKNOWN_COMMAND);
    CHECK(memcmp(&command, &original, sizeof(command)) == 0);
    CHECK(parse_frame(0x25U, 1U, 2U, 3U, &command) ==
          IOT_NODE_COMMAND_PARSE_OK);
    CHECK(parse_frame(0x26U, 1U, 2U, 3U, &command) ==
          IOT_NODE_COMMAND_PARSE_UNKNOWN_COMMAND);
}

static void test_all_command_codes_are_bounded(void)
{
    iot_node_command_t command;

    for (uint32_t code = 0U; code <= 0xFFU; ++code) {
        iot_node_command_parse_result_t result =
            parse_frame((uint8_t)code, 0U, 0U, 0U, &command);
        if (code >= IOT_NODE_RF_CMD_RELAY && code <= IOT_NODE_RF_CMD_AUDIO) {
            CHECK(result == IOT_NODE_COMMAND_PARSE_OK ||
                  result == IOT_NODE_COMMAND_PARSE_BAD_VALUE);
        } else {
            CHECK(result == IOT_NODE_COMMAND_PARSE_UNKNOWN_COMMAND);
        }
    }
}

static void test_strings(void)
{
    CHECK(strcmp(iot_node_command_parse_result_to_string(
                     IOT_NODE_COMMAND_PARSE_OK), "ok") == 0);
    CHECK(strcmp(iot_node_command_parse_result_to_string(
                     IOT_NODE_COMMAND_PARSE_INVALID_ARG),
                 "invalid_arg") == 0);
    CHECK(strcmp(iot_node_command_parse_result_to_string(
                     IOT_NODE_COMMAND_PARSE_BAD_LENGTH),
                 "bad_length") == 0);
    CHECK(strcmp(iot_node_command_parse_result_to_string(
                     IOT_NODE_COMMAND_PARSE_BAD_HEADER),
                 "bad_header") == 0);
    CHECK(strcmp(iot_node_command_parse_result_to_string(
                     IOT_NODE_COMMAND_PARSE_UNKNOWN_COMMAND),
                 "unknown_command") == 0);
    CHECK(strcmp(iot_node_command_parse_result_to_string(
                     IOT_NODE_COMMAND_PARSE_BAD_VALUE),
                 "bad_value") == 0);
    CHECK(strcmp(iot_node_command_parse_result_to_string(
                     (iot_node_command_parse_result_t)99),
                 "invalid_result") == 0);
}

int main(void)
{
    test_null_and_length();
    test_header_checks();
    test_relay_and_buzzer();
    test_fan_modes();
    test_servo_boundaries();
    test_ws2812_and_audio();
    test_unknown_command_and_output_preservation();
    test_all_command_codes_are_bounded();
    test_strings();

    if (s_failures != 0) {
        printf("%d node_control command checks failed\n", s_failures);
        return 1;
    }
    printf("all node_control command tests passed\n");
    return 0;
}

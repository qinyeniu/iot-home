#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "iot_nodeb_payload.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static cJSON *parse_object(const char *json)
{
    cJSON *root = cJSON_Parse(json);
    if (root == NULL) {
        printf("bad test json: %s\n", json);
    }
    return root;
}

static void expect_encode(const char *command, const char *json,
                          const uint8_t *expected, size_t expected_len)
{
    cJSON *root = parse_object(json);
    uint8_t out[IOT_NODEB_PAYLOAD_MAX_LEN] = {0xEE, 0xEE, 0xEE};
    size_t out_len = 99;

    CHECK(root != NULL);
    if (root == NULL) {
        return;
    }
    CHECK(iot_nodeb_payload_encode(command, root, out, &out_len) ==
          IOT_NODEB_PAYLOAD_OK);
    CHECK(out_len == expected_len);
    CHECK(memcmp(out, expected, expected_len) == 0);
    cJSON_Delete(root);
}

static void expect_invalid(const char *command, const char *json)
{
    cJSON *root = parse_object(json);
    uint8_t out[IOT_NODEB_PAYLOAD_MAX_LEN] = {0xEE, 0xEE, 0xEE};
    size_t out_len = 99;

    CHECK(root != NULL);
    if (root == NULL) {
        return;
    }
    CHECK(iot_nodeb_payload_encode(command, root, out, &out_len) ==
          IOT_NODEB_PAYLOAD_INVALID_VALUE);
    CHECK(out_len == 0);
    cJSON_Delete(root);
}

static void test_command_codes(void)
{
    uint8_t code = 0;

    CHECK(iot_nodeb_command_code("relay", &code));
    CHECK(code == IOT_NODEB_CMD_RELAY);
    CHECK(iot_nodeb_command_code("buzzer", &code));
    CHECK(code == IOT_NODEB_CMD_BUZZER);
    CHECK(iot_nodeb_command_code("fan", &code));
    CHECK(code == IOT_NODEB_CMD_FAN);
    CHECK(iot_nodeb_command_code("servo", &code));
    CHECK(code == IOT_NODEB_CMD_SERVO);
    CHECK(iot_nodeb_command_code("ws2812", &code));
    CHECK(code == IOT_NODEB_CMD_WS2812);
    CHECK(!iot_nodeb_command_code("on", &code));
    CHECK(!iot_nodeb_command_code("RELAY", &code));
    CHECK(!iot_nodeb_command_code(NULL, &code));
    CHECK(!iot_nodeb_command_code("relay", NULL));
}

static void test_relay(void)
{
    const uint8_t on[] = {1};
    const uint8_t off[] = {0};

    expect_encode("relay", "{\"value\":1}", on, 1);
    expect_encode("relay", "{\"value\":0}", off, 1);
    expect_encode("relay", "{\"state\":\"on\"}", on, 1);
    expect_encode("relay", "{\"state\":\"off\"}", off, 1);
    expect_encode("relay", "{\"value\":1,\"state\":\"off\"}", on, 1);

    expect_invalid("relay", "{}");
    expect_invalid("relay", "{\"value\":2}");
    expect_invalid("relay", "{\"value\":-1}");
    expect_invalid("relay", "{\"value\":1.5}");
    expect_invalid("relay", "{\"value\":true}");
    expect_invalid("relay", "{\"value\":\"1\"}");
    expect_invalid("relay", "{\"state\":\"maybe\"}");
    expect_invalid("relay", "{\"state\":1}");
    expect_invalid("relay", "{\"value\":2,\"state\":\"on\"}");
}

static void test_buzzer(void)
{
    const uint8_t on[] = {1};
    const uint8_t off[] = {0};

    expect_encode("buzzer", "{\"value\":1}", on, 1);
    expect_encode("buzzer", "{\"value\":0}", off, 1);
    expect_invalid("buzzer", "{}");
    expect_invalid("buzzer", "{\"value\":2}");
    expect_invalid("buzzer", "{\"value\":true}");
}

static void test_fan(void)
{
    const uint8_t mode0[] = {0};
    const uint8_t mode1[] = {1};
    const uint8_t mode2[] = {2};

    expect_encode("fan", "{\"mode\":0}", mode0, 1);
    expect_encode("fan", "{\"mode\":1}", mode1, 1);
    expect_encode("fan", "{\"mode\":2}", mode2, 1);
    expect_invalid("fan", "{}");
    expect_invalid("fan", "{\"mode\":3}");
    expect_invalid("fan", "{\"mode\":-1}");
    expect_invalid("fan", "{\"mode\":1.5}");
}

static void test_servo(void)
{
    const uint8_t low[] = {0x01, 0xF4};
    const uint8_t mid[] = {0x05, 0xDC};
    const uint8_t high[] = {0x09, 0xC4};

    expect_encode("servo", "{\"pulse_us\":500}", low, 2);
    expect_encode("servo", "{\"pulse_us\":1500}", mid, 2);
    expect_encode("servo", "{\"pulse_us\":2500}", high, 2);
    expect_invalid("servo", "{}");
    expect_invalid("servo", "{\"pulse_us\":499}");
    expect_invalid("servo", "{\"pulse_us\":2501}");
    expect_invalid("servo", "{\"pulse_us\":1500.5}");
    expect_invalid("servo", "{\"pulse_us\":true}");
}

static void test_ws2812(void)
{
    const uint8_t rgb[] = {0x12, 0x34, 0x56};
    const uint8_t channels[] = {0xFF, 0x80, 0x00};
    const uint8_t black[] = {0x00, 0x00, 0x00};

    expect_encode("ws2812", "{\"rgb\":1193046}", rgb, 3);
    expect_encode("ws2812", "{\"rgb\":0}", black, 3);
    expect_encode("ws2812", "{\"r\":255,\"g\":128,\"b\":0}", channels, 3);
    expect_invalid("ws2812", "{}");
    expect_invalid("ws2812", "{\"rgb\":16777216}");
    expect_invalid("ws2812", "{\"rgb\":-1}");
    expect_invalid("ws2812", "{\"rgb\":1.5}");
    expect_invalid("ws2812", "{\"r\":255,\"g\":255}");
    expect_invalid("ws2812", "{\"r\":256,\"g\":0,\"b\":0}");
    expect_invalid("ws2812", "{\"r\":0,\"g\":-1,\"b\":0}");
    expect_invalid("ws2812", "{\"r\":true,\"g\":0,\"b\":0}");
}

static void test_argument_and_unsupported(void)
{
    uint8_t out[IOT_NODEB_PAYLOAD_MAX_LEN] = {0};
    size_t out_len = 99;
    cJSON *root = parse_object("{\"value\":1}");

    CHECK(root != NULL);
    if (root == NULL) {
        return;
    }
    CHECK(iot_nodeb_payload_encode(NULL, root, out, &out_len) ==
          IOT_NODEB_PAYLOAD_INVALID_ARG);
    CHECK(iot_nodeb_payload_encode("relay", root, NULL, &out_len) ==
          IOT_NODEB_PAYLOAD_INVALID_ARG);
    CHECK(iot_nodeb_payload_encode("relay", root, out, NULL) ==
          IOT_NODEB_PAYLOAD_INVALID_ARG);
    CHECK(iot_nodeb_payload_encode("on", root, out, &out_len) ==
          IOT_NODEB_PAYLOAD_UNSUPPORTED_COMMAND);
    CHECK(out_len == 0);

    out_len = 99;
    CHECK(iot_nodeb_payload_encode("relay", NULL, out, &out_len) ==
          IOT_NODEB_PAYLOAD_INVALID_VALUE);
    CHECK(out_len == 0);
    cJSON_Delete(root);
}

static void test_nodes_state_ignores_other_fields(void)
{
    const uint8_t on[] = {1};

    expect_encode("relay", "{\"value\":1,\"extra\":\"ignored\"}", on, 1);
}

int main(void)
{
    test_command_codes();
    test_relay();
    test_buzzer();
    test_fan();
    test_servo();
    test_ws2812();
    test_argument_and_unsupported();
    test_nodes_state_ignores_other_fields();

    if (s_failures != 0) {
        printf("%d checks failed\n", s_failures);
        return 1;
    }
    printf("all nodeb payload checks passed\n");
    return 0;
}

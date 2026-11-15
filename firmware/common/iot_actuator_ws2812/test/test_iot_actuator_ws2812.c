#include <stdio.h>

#include "fake_gpio.h"
#include "fake_rmt.h"
#include "iot_actuator_ws2812.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

#define WS2812_GPIO GPIO_NUM_8

static iot_ws2812_handle_t make_ws2812(uint16_t max_channel)
{
    iot_ws2812_handle_t ws = NULL;
    iot_ws2812_config_t config = {
        .gpio = WS2812_GPIO,
        .resolution_hz = 0U,
        .max_channel = max_channel,
        .timeout_ms = 0U,
    };

    fake_gpio_reset();
    fake_rmt_reset();
    CHECK(iot_ws2812_init(&config, &ws) == ESP_OK);
    return ws;
}

static void test_color_math(void)
{
    uint8_t grb[3];

    iot_ws2812_rgb_to_grb(0x112233U, grb);
    CHECK(grb[0] == 0x22U);
    CHECK(grb[1] == 0x11U);
    CHECK(grb[2] == 0x33U);

    iot_ws2812_rgb_to_grb(0x000000U, grb);
    CHECK(grb[0] == 0U && grb[1] == 0U && grb[2] == 0U);
    iot_ws2812_rgb_to_grb(0xFFFFFFU, grb);
    CHECK(grb[0] == 0xFFU && grb[1] == 0xFFU && grb[2] == 0xFFU);

    CHECK(iot_ws2812_clamp_rgb(0x112233U, 255U) == 0x112233U);
    CHECK(iot_ws2812_clamp_rgb(0x112233U, 0x20U) == 0x112020U);
    CHECK(iot_ws2812_clamp_rgb(0xFF0000U, 0U) == 0x000000U);
}

static void test_init_validation(void)
{
    iot_ws2812_handle_t ws = (iot_ws2812_handle_t)1;
    iot_ws2812_config_t config = {
        .gpio = WS2812_GPIO,
    };

    CHECK(iot_ws2812_init(NULL, &ws) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ws2812_init(&config, NULL) == ESP_ERR_INVALID_ARG);
    config.gpio = GPIO_NUM_NC;
    CHECK(iot_ws2812_init(&config, &ws) == ESP_ERR_INVALID_ARG);
    config.gpio = 64;
    CHECK(iot_ws2812_init(&config, &ws) == ESP_ERR_INVALID_ARG);
}

static void test_custom_resolution_and_timeout(void)
{
    iot_ws2812_handle_t ws = NULL;
    iot_ws2812_config_t config = {
        .gpio = WS2812_GPIO,
        .resolution_hz = 20000000U,
        .max_channel = 0x10U,
        .timeout_ms = 50U,
    };

    fake_gpio_reset();
    fake_rmt_reset();
    CHECK(iot_ws2812_init(&config, &ws) == ESP_OK);
    CHECK(fake_rmt_last_resolution_hz() == 20000000U);
    CHECK(iot_ws2812_set_rgb(ws, 0xFFFFFFU) == ESP_OK);
    CHECK(fake_rmt_last_payload()[0] == 0x10U);
    CHECK(iot_ws2812_deinit(ws) == ESP_OK);
}

static void test_init_sends_black_frame(void)
{
    iot_ws2812_handle_t ws = make_ws2812(0U);
    iot_ws2812_state_t state;
    const rmt_bytes_encoder_config_t *enc = fake_rmt_last_encoder_config();

    CHECK(fake_rmt_channel_count() == 1U);
    CHECK(fake_rmt_encoder_count() == 1U);
    CHECK(fake_rmt_enable_count() == 1U);
    CHECK(fake_rmt_transmit_count() == 1U);
    CHECK(fake_rmt_last_payload_len() == 3U);
    CHECK(fake_rmt_last_payload()[0] == 0U);
    CHECK(fake_rmt_last_payload()[1] == 0U);
    CHECK(fake_rmt_last_payload()[2] == 0U);
    CHECK(fake_rmt_last_resolution_hz() == IOT_WS2812_RESOLUTION_HZ_DEFAULT);
    CHECK(enc->bit0.duration0 == 3U && enc->bit0.duration1 == 9U);
    CHECK(enc->bit1.duration0 == 9U && enc->bit1.duration1 == 3U);
    CHECK(enc->flags.msb_first);

    CHECK(iot_ws2812_get_state(ws, &state) == ESP_OK);
    CHECK(state.commanded_rgb == 0U);
    CHECK(state.applied_rgb == 0U);
    CHECK(state.max_channel == 255U);
    CHECK(state.accepted);
    CHECK(!state.confirmed);
    CHECK(!state.confirmation_supported);
    CHECK(state.frame_count == 0U);
    CHECK(iot_ws2812_deinit(ws) == ESP_OK);
    CHECK(fake_rmt_transmit_count() == 2U);
    CHECK(fake_rmt_last_payload()[0] == 0U);
    CHECK(fake_rmt_last_payload()[1] == 0U);
    CHECK(fake_rmt_last_payload()[2] == 0U);
}

static void test_set_rgb_and_clamp(void)
{
    iot_ws2812_handle_t ws = make_ws2812(0x40U);
    iot_ws2812_state_t state;

    CHECK(iot_ws2812_set_rgb(ws, 0x112233U) == ESP_OK);
    CHECK(fake_rmt_last_payload_len() == 3U);
    CHECK(fake_rmt_last_payload()[0] == 0x22U);
    CHECK(fake_rmt_last_payload()[1] == 0x11U);
    CHECK(fake_rmt_last_payload()[2] == 0x33U);

    CHECK(iot_ws2812_set_rgb(ws, 0xFF8000U) == ESP_OK);
    CHECK(fake_rmt_last_payload()[0] == 0x40U);
    CHECK(fake_rmt_last_payload()[1] == 0x40U);
    CHECK(fake_rmt_last_payload()[2] == 0U);

    CHECK(iot_ws2812_get_state(ws, &state) == ESP_OK);
    CHECK(state.commanded_rgb == 0x404000U);
    CHECK(state.applied_rgb == 0x404000U);
    CHECK(state.frame_count == 2U);
    CHECK(iot_ws2812_deinit(ws) == ESP_OK);
}

static void test_init_error_paths(void)
{
    iot_ws2812_handle_t ws = NULL;
    iot_ws2812_config_t config = {
        .gpio = WS2812_GPIO,
    };

    fake_rmt_reset();
    fake_rmt_set_channel_error(ESP_ERR_INVALID_STATE);
    CHECK(iot_ws2812_init(&config, &ws) == ESP_ERR_INVALID_STATE);
    CHECK(ws == NULL);

    fake_rmt_reset();
    fake_rmt_set_encoder_error(ESP_ERR_INVALID_STATE);
    CHECK(iot_ws2812_init(&config, &ws) == ESP_ERR_INVALID_STATE);
    CHECK(ws == NULL);
    CHECK(fake_rmt_del_channel_count() == 1U);

    fake_rmt_reset();
    fake_rmt_set_enable_error(ESP_ERR_INVALID_STATE);
    CHECK(iot_ws2812_init(&config, &ws) == ESP_ERR_INVALID_STATE);
    CHECK(ws == NULL);
    CHECK(fake_rmt_del_encoder_count() == 1U);
    CHECK(fake_rmt_del_channel_count() == 1U);

    fake_rmt_reset();
    fake_rmt_set_transmit_error(ESP_FAIL);
    CHECK(iot_ws2812_init(&config, &ws) == ESP_FAIL);
    CHECK(ws == NULL);
    CHECK(fake_rmt_del_encoder_count() == 1U);
    CHECK(fake_rmt_del_channel_count() == 1U);

    fake_rmt_reset();
    fake_rmt_set_transmit_error(ESP_FAIL);
    fake_rmt_set_del_channel_error(ESP_FAIL);
    CHECK(iot_ws2812_init(&config, &ws) == ESP_FAIL);
    CHECK(ws == NULL);
    CHECK(fake_rmt_del_encoder_count() == 1U);
    CHECK(fake_rmt_del_channel_count() == 0U);
}

static void test_transmit_and_timeout_errors(void)
{
    iot_ws2812_handle_t ws = make_ws2812(0U);
    iot_ws2812_state_t state;
    iot_actuator_health_t health;

    fake_rmt_set_transmit_error(ESP_FAIL);
    CHECK(iot_ws2812_set_rgb(ws, 0x112233U) == ESP_FAIL);
    CHECK(iot_ws2812_get_state(ws, &state) == ESP_OK);
    CHECK(state.commanded_rgb == 0x112233U);
    CHECK(state.applied_rgb == 0U);
    CHECK(!state.accepted);
    CHECK(iot_ws2812_get_health(ws, &health) == ESP_OK);
    CHECK(health.last_error == IOT_ACTUATOR_ERR_INTERNAL);

    fake_rmt_set_transmit_error(0);
    fake_rmt_set_wait_error(ESP_ERR_TIMEOUT);
    CHECK(iot_ws2812_set_rgb(ws, 0x112233U) == ESP_ERR_TIMEOUT);
    CHECK(iot_ws2812_get_health(ws, &health) == ESP_OK);
    CHECK(health.last_error == IOT_ACTUATOR_ERR_TIMEOUT);
    CHECK(health.timeout_errors == 1U);

    fake_rmt_set_wait_error(0);
    CHECK(iot_ws2812_set_rgb(ws, 0x112233U) == ESP_OK);
    CHECK(iot_ws2812_deinit(ws) == ESP_OK);
}

static void test_deinit_retries(void)
{
    iot_ws2812_handle_t ws = make_ws2812(0U);

    fake_rmt_set_transmit_error(ESP_FAIL);
    CHECK(iot_ws2812_deinit(ws) == ESP_FAIL);
    fake_rmt_set_transmit_error(0);

    fake_rmt_set_del_encoder_error(ESP_FAIL);
    CHECK(iot_ws2812_deinit(ws) == ESP_FAIL);
    fake_rmt_set_del_encoder_error(0);

    fake_rmt_set_disable_error(ESP_FAIL);
    CHECK(iot_ws2812_deinit(ws) == ESP_FAIL);
    fake_rmt_set_disable_error(0);

    fake_rmt_set_del_channel_error(ESP_FAIL);
    CHECK(iot_ws2812_deinit(ws) == ESP_FAIL);
    fake_rmt_set_del_channel_error(0);

    CHECK(iot_ws2812_deinit(ws) == ESP_OK);
    CHECK(fake_rmt_del_encoder_count() == 1U);
    CHECK(fake_rmt_del_channel_count() == 1U);
}

static void test_deinit_reset_error(void)
{
    iot_ws2812_handle_t ws = make_ws2812(0U);

    fake_gpio_set_reset_error(ESP_FAIL);
    CHECK(iot_ws2812_deinit(ws) == ESP_FAIL);
    CHECK(fake_rmt_del_encoder_count() == 1U);
    CHECK(fake_rmt_del_channel_count() == 1U);
}

static void test_null_accessors(void)
{
    iot_ws2812_state_t state;
    iot_actuator_health_t health;
    uint8_t out[3] = {1U, 2U, 3U};

    iot_ws2812_rgb_to_grb(0U, NULL);
    CHECK(out[0] == 1U);
    CHECK(iot_ws2812_set_rgb(NULL, 0U) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ws2812_get_state(NULL, &state) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ws2812_get_state(NULL, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ws2812_get_health(NULL, &health) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ws2812_deinit(NULL) == ESP_ERR_INVALID_ARG);

    iot_ws2812_handle_t ws = make_ws2812(0U);
    CHECK(iot_ws2812_get_state(ws, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ws2812_get_health(ws, NULL) == ESP_ERR_INVALID_ARG);
    CHECK(iot_ws2812_deinit(ws) == ESP_OK);
}

static void test_100_frames(void)
{
    iot_ws2812_handle_t ws = make_ws2812(0U);
    iot_ws2812_state_t state;

    for (uint32_t i = 0; i < 100U; ++i) {
        CHECK(iot_ws2812_set_rgb(ws, i * 0x010101U) == ESP_OK);
    }
    CHECK(iot_ws2812_get_state(ws, &state) == ESP_OK);
    CHECK(state.frame_count == 100U);
    CHECK(state.sequence == 101U);
    CHECK(iot_ws2812_deinit(ws) == ESP_OK);
}

int main(void)
{
    test_color_math();
    test_init_validation();
    test_custom_resolution_and_timeout();
    test_init_sends_black_frame();
    test_set_rgb_and_clamp();
    test_init_error_paths();
    test_transmit_and_timeout_errors();
    test_deinit_retries();
    test_deinit_reset_error();
    test_null_accessors();
    test_100_frames();

    if (s_failures != 0) {
        printf("%d ws2812 checks failed\n", s_failures);
        return 1;
    }
    printf("all ws2812 tests passed\n");
    return 0;
}

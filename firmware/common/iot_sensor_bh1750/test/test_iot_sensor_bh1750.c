#include <math.h>
#include <stdio.h>

#include "iot_sensor_bh1750.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static bool near(float actual, float expected)
{
    return fabsf(actual - expected) < 0.01f;
}

static void test_decode_raw_zero(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(0U, &sample) == IOT_SENSOR_OK);
    CHECK(sample.lux == 0.0f);
    CHECK(!sample.saturated);
}

static void test_decode_raw_one_count(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(1U, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, 0.8333f));
    CHECK(!sample.saturated);
}

static void test_decode_raw_typical(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(1234U, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, 1028.3333f));
    CHECK(!sample.saturated);
}

static void test_decode_raw_saturated(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(IOT_BH1750_RAW_SATURATED, &sample) ==
          IOT_SENSOR_OK);
    CHECK(near(sample.lux, IOT_BH1750_LUX_MAX));
    CHECK(sample.saturated);
}

static void test_decode_raw_below_saturation(void)
{
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_raw(0xFFFEU, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, 54611.6667f));
    CHECK(!sample.saturated);
}

static void test_decode_raw_rejects_null(void)
{
    CHECK(iot_bh1750_decode_raw(1234U, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_decode_frame_byte_order(void)
{
    static const uint8_t frame[IOT_BH1750_FRAME_SIZE] = {0x04U, 0xD2U};
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, 1028.3333f));
    CHECK(!sample.saturated);
}

static void test_decode_frame_zero(void)
{
    static const uint8_t frame[IOT_BH1750_FRAME_SIZE] = {0x00U, 0x00U};
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(sample.lux == 0.0f);
    CHECK(!sample.saturated);
}

static void test_decode_frame_saturated(void)
{
    static const uint8_t frame[IOT_BH1750_FRAME_SIZE] = {0xFFU, 0xFFU};
    iot_bh1750_sample_t sample;

    CHECK(iot_bh1750_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.lux, IOT_BH1750_LUX_MAX));
    CHECK(sample.saturated);
}

static void test_decode_frame_rejects_null(void)
{
    iot_bh1750_sample_t sample;
    static const uint8_t frame[IOT_BH1750_FRAME_SIZE] = {0x00U, 0x00U};

    CHECK(iot_bh1750_decode_frame(NULL, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bh1750_decode_frame(frame, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

int main(void)
{
    test_decode_raw_zero();
    test_decode_raw_one_count();
    test_decode_raw_typical();
    test_decode_raw_saturated();
    test_decode_raw_below_saturation();
    test_decode_raw_rejects_null();
    test_decode_frame_byte_order();
    test_decode_frame_zero();
    test_decode_frame_saturated();
    test_decode_frame_rejects_null();

    if (s_failures != 0) {
        printf("%d checks failed\n", s_failures);
        return 1;
    }

    printf("all iot_sensor_bh1750 tests passed\n");
    return 0;
}

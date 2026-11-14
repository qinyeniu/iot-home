#include <math.h>
#include <stdio.h>
#include <string.h>

#include "iot_sensor_aht21.h"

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

static void sample_poison(iot_aht21_sample_t *sample)
{
    sample->temperature_c = 123.0f;
    sample->humidity_pct = 456.0f;
}

static bool sample_poisoned(const iot_aht21_sample_t *sample)
{
    return sample->temperature_c == 123.0f &&
           sample->humidity_pct == 456.0f;
}

static void test_crc_known_vector(void)
{
    static const uint8_t frame[] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U,
    };

    CHECK(iot_aht21_crc8(frame, sizeof(frame)) == 0x23U);
    CHECK(iot_aht21_crc8(frame, 0U) == 0xFFU);
    CHECK(iot_aht21_crc8(NULL, 0U) == 0xFFU);
    CHECK(iot_aht21_crc8(NULL, 6U) == 0x00U);
}

static void test_frame_crc_validation(void)
{
    static const uint8_t good[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x23U,
    };
    uint8_t bad[IOT_AHT21_FRAME_SIZE];

    CHECK(iot_aht21_frame_crc_valid(good));
    CHECK(!iot_aht21_frame_crc_valid(NULL));

    memcpy(bad, good, sizeof(bad));
    bad[IOT_AHT21_FRAME_SIZE - 1U] ^= 0x01U;
    CHECK(!iot_aht21_frame_crc_valid(bad));

    memcpy(bad, good, sizeof(bad));
    bad[2] ^= 0x80U;
    CHECK(!iot_aht21_frame_crc_valid(bad));
}

static void test_decode_25c_50rh(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x23U,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, 25.0f));
    CHECK(near(sample.humidity_pct, 50.0f));
}

static void test_decode_negative_temperature(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x33U, 0x33U, 0x33U, 0x33U, 0x33U, 0x3FU,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, -10.0f));
    CHECK(near(sample.humidity_pct, 20.0f));
}

static void test_decode_rejects_busy(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x98U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0xCFU,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(sample_poisoned(&sample));
}

static void test_decode_rejects_uncalibrated(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x10U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0xF9U,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(sample_poisoned(&sample));
}

static void test_decode_rejects_bad_crc(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x24U,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) == IOT_SENSOR_ERR_CRC);
    CHECK(sample_poisoned(&sample));
}

static void test_decode_rejects_out_of_range(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x35U,
    };
    iot_aht21_sample_t sample;

    sample_poison(&sample);
    CHECK(iot_aht21_decode_frame(frame, &sample) == IOT_SENSOR_ERR_RANGE);
    CHECK(sample_poisoned(&sample));
}

static void test_decode_rejects_null(void)
{
    static const uint8_t frame[IOT_AHT21_FRAME_SIZE] = {
        0x18U, 0x80U, 0x00U, 0x06U, 0x00U, 0x00U, 0x23U,
    };
    iot_aht21_sample_t sample;

    CHECK(iot_aht21_decode_frame(NULL, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_aht21_decode_frame(frame, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

int main(void)
{
    test_crc_known_vector();
    test_frame_crc_validation();
    test_decode_25c_50rh();
    test_decode_negative_temperature();
    test_decode_rejects_busy();
    test_decode_rejects_uncalibrated();
    test_decode_rejects_bad_crc();
    test_decode_rejects_out_of_range();
    test_decode_rejects_null();

    if (s_failures != 0) {
        printf("%d checks failed\n", s_failures);
        return 1;
    }

    printf("all iot_sensor_aht21 tests passed\n");
    return 0;
}

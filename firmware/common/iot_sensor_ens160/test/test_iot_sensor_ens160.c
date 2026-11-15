#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "iot_sensor_ens160.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static void put_u16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & 0xFFU);
    out[1] = (uint8_t)(value >> 8);
}

static iot_ens160_sample_t decode_success(uint8_t status, uint8_t aqi,
                                          uint16_t tvoc, uint16_t eco2)
{
    uint8_t raw[IOT_ENS160_MEASUREMENT_SIZE] = {0};
    iot_ens160_sample_t sample;

    raw[0] = aqi;
    put_u16(&raw[1], tvoc);
    put_u16(&raw[3], eco2);
    CHECK(iot_ens160_decode_measurement(raw, status, &sample) ==
          IOT_SENSOR_OK);
    return sample;
}

static void test_part_id_accepts_expected_value(void)
{
    CHECK(iot_ens160_validate_part_id(IOT_ENS160_PART_ID) ==
          IOT_SENSOR_OK);
}

static void test_part_id_rejects_zero(void)
{
    CHECK(iot_ens160_validate_part_id(0x0000U) ==
          IOT_SENSOR_ERR_CHIP_ID);
}

static void test_status_accepts_normal_new_data(void)
{
    bool valid = false;
    bool data_error = true;

    CHECK(iot_ens160_decode_status(0x81U, &valid, &data_error) ==
          IOT_SENSOR_OK);
    CHECK(valid);
    CHECK(!data_error);
}

static void test_status_warmup_is_not_ready(void)
{
    bool valid = true;
    bool data_error = true;

    CHECK(iot_ens160_decode_status(0x85U, &valid, &data_error) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(!valid);
    CHECK(!data_error);
}

static void test_status_startup_is_not_ready(void)
{
    bool valid = true;
    bool data_error = true;

    CHECK(iot_ens160_decode_status(0x89U, &valid, &data_error) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(!valid);
    CHECK(!data_error);
}

static void test_status_invalid_output_is_protocol_error(void)
{
    bool valid = true;
    bool data_error = false;

    CHECK(iot_ens160_decode_status(0x8DU, &valid, &data_error) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(!valid);
    CHECK(data_error);
}

static void test_status_stater_is_protocol_error(void)
{
    bool valid = true;
    bool data_error = false;

    CHECK(iot_ens160_decode_status(0xC1U, &valid, &data_error) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(!valid);
    CHECK(data_error);
}

static void test_status_not_running_is_not_ready(void)
{
    bool valid = true;
    bool data_error = true;

    CHECK(iot_ens160_decode_status(0x01U, &valid, &data_error) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(!valid);
    CHECK(!data_error);
    CHECK(iot_ens160_decode_status(0x81U, NULL, &data_error) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_ens160_decode_status(0x81U, &valid, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_status_without_new_data_is_not_ready(void)
{
    bool valid = true;
    bool data_error = true;

    CHECK(iot_ens160_decode_status(0x80U, &valid, &data_error) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(!valid);
    CHECK(!data_error);
}

static void test_decode_measurement_fields(void)
{
    iot_ens160_sample_t sample =
        decode_success(0x81U, 3U, 456U, 789U);

    CHECK(sample.aqi == 3U);
    CHECK(sample.tvoc_ppb == 456U);
    CHECK(sample.eco2_ppm == 789U);
    CHECK(sample.valid);
    CHECK(!sample.data_error);
}

static void test_decode_measurement_masks_reserved_aqi_bits(void)
{
    iot_ens160_sample_t sample =
        decode_success(0x81U, 0xFDU, 0U, 0U);

    CHECK(sample.aqi == 5U);
}

static void test_decode_measurement_rejects_reserved_aqi(void)
{
    uint8_t raw[IOT_ENS160_MEASUREMENT_SIZE] = {0};
    iot_ens160_sample_t sample;

    raw[0] = 6U;
    CHECK(iot_ens160_decode_measurement(raw, 0x81U, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
}

static void test_decode_measurement_rejects_invalid_status(void)
{
    uint8_t raw[IOT_ENS160_MEASUREMENT_SIZE] = {0};
    uint8_t expected[sizeof(iot_ens160_sample_t)];
    iot_ens160_sample_t sample;

    memset(&sample, 0x5A, sizeof(sample));
    memset(expected, 0x5A, sizeof(expected));
    CHECK(iot_ens160_decode_measurement(raw, 0x80U, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(memcmp(&sample, expected, sizeof(sample)) == 0);
}

static void test_decode_measurement_rejects_null_arguments(void)
{
    uint8_t raw[IOT_ENS160_MEASUREMENT_SIZE] = {0};
    iot_ens160_sample_t sample;

    CHECK(iot_ens160_decode_measurement(NULL, 0x81U, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_ens160_decode_measurement(raw, 0x81U, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_encode_temp_humidity_nominal(void)
{
    uint8_t raw[4];

    CHECK(iot_ens160_encode_temp_humidity(25.0f, 50.0f, raw) ==
          IOT_SENSOR_OK);
    CHECK((uint16_t)(raw[0] | (raw[1] << 8)) == 19082U);
    CHECK((uint16_t)(raw[2] | (raw[3] << 8)) == 25600U);
}

static void test_encode_temp_humidity_boundaries(void)
{
    uint8_t raw[4];

    CHECK(iot_ens160_encode_temp_humidity(-40.0f, 0.0f, raw) ==
          IOT_SENSOR_OK);
    CHECK((uint16_t)(raw[0] | (raw[1] << 8)) == 14922U);
    CHECK((uint16_t)(raw[2] | (raw[3] << 8)) == 0U);

    CHECK(iot_ens160_encode_temp_humidity(85.0f, 100.0f, raw) ==
          IOT_SENSOR_OK);
    CHECK((uint16_t)(raw[0] | (raw[1] << 8)) == 22922U);
    CHECK((uint16_t)(raw[2] | (raw[3] << 8)) == 51200U);
}

static void test_encode_temp_humidity_rejects_range(void)
{
    uint8_t raw[4] = {0x11, 0x22, 0x33, 0x44};

    CHECK(iot_ens160_encode_temp_humidity(-40.1f, 50.0f, raw) ==
          IOT_SENSOR_ERR_RANGE);
    CHECK(iot_ens160_encode_temp_humidity(85.1f, 50.0f, raw) ==
          IOT_SENSOR_ERR_RANGE);
    CHECK(iot_ens160_encode_temp_humidity(25.0f, -0.1f, raw) ==
          IOT_SENSOR_ERR_RANGE);
    CHECK(iot_ens160_encode_temp_humidity(25.0f, 100.1f, raw) ==
          IOT_SENSOR_ERR_RANGE);
    CHECK(raw[0] == 0x11U);
    CHECK(raw[3] == 0x44U);
}

static void test_encode_temp_humidity_rejects_null(void)
{
    CHECK(iot_ens160_encode_temp_humidity(25.0f, 50.0f, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

int main(void)
{
    test_part_id_accepts_expected_value();
    test_part_id_rejects_zero();
    test_status_accepts_normal_new_data();
    test_status_warmup_is_not_ready();
    test_status_startup_is_not_ready();
    test_status_invalid_output_is_protocol_error();
    test_status_stater_is_protocol_error();
    test_status_not_running_is_not_ready();
    test_status_without_new_data_is_not_ready();
    test_decode_measurement_fields();
    test_decode_measurement_masks_reserved_aqi_bits();
    test_decode_measurement_rejects_reserved_aqi();
    test_decode_measurement_rejects_invalid_status();
    test_decode_measurement_rejects_null_arguments();
    test_encode_temp_humidity_nominal();
    test_encode_temp_humidity_boundaries();
    test_encode_temp_humidity_rejects_range();
    test_encode_temp_humidity_rejects_null();

    if (s_failures != 0) {
        printf("%d CHECK(s) failed\n", s_failures);
        return 1;
    }
    printf("all iot_sensor_ens160 checks passed\n");
    return 0;
}

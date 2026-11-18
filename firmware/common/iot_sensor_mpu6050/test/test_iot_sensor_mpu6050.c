#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "iot_sensor_mpu6050.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static bool near(float actual, float expected, float tolerance)
{
    return fabsf(actual - expected) <= tolerance;
}

static void put_be16(uint8_t *out, int16_t value)
{
    uint16_t raw = (uint16_t)value;

    out[0] = (uint8_t)(raw >> 8);
    out[1] = (uint8_t)(raw & 0xFFU);
}

static void encode_frame(int16_t ax, int16_t ay, int16_t az, int16_t temp,
                         int16_t gx, int16_t gy, int16_t gz,
                         uint8_t raw[IOT_MPU6050_FRAME_SIZE])
{
    put_be16(&raw[0], ax);
    put_be16(&raw[2], ay);
    put_be16(&raw[4], az);
    put_be16(&raw[6], temp);
    put_be16(&raw[8], gx);
    put_be16(&raw[10], gy);
    put_be16(&raw[12], gz);
}

static iot_mpu6050_sample_t decode_success(int16_t ax, int16_t ay, int16_t az,
                                           int16_t temp, int16_t gx,
                                           int16_t gy, int16_t gz)
{
    uint8_t raw[IOT_MPU6050_FRAME_SIZE];
    iot_mpu6050_sample_t sample;

    encode_frame(ax, ay, az, temp, gx, gy, gz, raw);
    CHECK(iot_mpu6050_decode_frame(raw, &sample) == IOT_SENSOR_OK);
    return sample;
}

static void test_chip_id_accepts_expected_value(void)
{
    CHECK(iot_mpu6050_validate_chip_id(IOT_MPU6050_CHIP_ID) ==
          IOT_SENSOR_OK);
}

static void test_chip_id_accepts_mpu6500_compatible(void)
{
    CHECK(iot_mpu6050_validate_chip_id(IOT_MPU6500_CHIP_ID) ==
          IOT_SENSOR_OK);
}

static void test_chip_id_rejects_zero(void)
{
    CHECK(iot_mpu6050_validate_chip_id(0x00U) == IOT_SENSOR_ERR_CHIP_ID);
}

static void test_chip_id_rejects_unknown_value(void)
{
    CHECK(iot_mpu6050_validate_chip_id(0x71U) == IOT_SENSOR_ERR_CHIP_ID);
}

static void test_variant_from_chip_id(void)
{
    iot_mpu6050_variant_t variant = (iot_mpu6050_variant_t)0xFF;

    CHECK(iot_mpu6050_variant_from_chip_id(IOT_MPU6050_CHIP_ID, &variant) ==
          IOT_SENSOR_OK);
    CHECK(variant == IOT_MPU6050_VARIANT_MPU6050);
    CHECK(iot_mpu6050_variant_from_chip_id(IOT_MPU6500_CHIP_ID, &variant) ==
          IOT_SENSOR_OK);
    CHECK(variant == IOT_MPU6050_VARIANT_MPU6500);
    CHECK(iot_mpu6050_variant_from_chip_id(0x71U, &variant) ==
          IOT_SENSOR_ERR_CHIP_ID);
    CHECK(variant == IOT_MPU6050_VARIANT_MPU6500);
    CHECK(iot_mpu6050_variant_from_chip_id(IOT_MPU6050_CHIP_ID, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_decode_all_zero_frame(void)
{
    iot_mpu6050_sample_t sample = decode_success(0, 0, 0, 0, 0, 0, 0);

    CHECK(sample.accel_x_g == 0.0f);
    CHECK(sample.accel_y_g == 0.0f);
    CHECK(sample.accel_z_g == 0.0f);
    CHECK(sample.gyro_x_dps == 0.0f);
    CHECK(sample.gyro_y_dps == 0.0f);
    CHECK(sample.gyro_z_dps == 0.0f);
    CHECK(near(sample.temperature_c, 36.53f, 0.0001f));
}

static void test_decode_positive_and_negative_one_g(void)
{
    iot_mpu6050_sample_t sample =
        decode_success(16384, -16384, 8192, 340, 131, -131, 0);

    CHECK(near(sample.accel_x_g, 1.0f, 0.0001f));
    CHECK(near(sample.accel_y_g, -1.0f, 0.0001f));
    CHECK(near(sample.accel_z_g, 0.5f, 0.0001f));
    CHECK(near(sample.gyro_x_dps, 1.0f, 0.0001f));
    CHECK(near(sample.gyro_y_dps, -1.0f, 0.0001f));
    CHECK(sample.gyro_z_dps == 0.0f);
    CHECK(near(sample.temperature_c, 37.53f, 0.0001f));
}

static void test_decode_uses_big_endian_axis_order(void)
{
    uint8_t raw[IOT_MPU6050_FRAME_SIZE] = {0};
    iot_mpu6050_sample_t sample;

    put_be16(&raw[0], 0x1234);
    CHECK(iot_mpu6050_decode_frame(raw, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.accel_x_g, 4660.0f / 16384.0f, 0.0001f));
}

static void test_decode_axis_extremes(void)
{
    iot_mpu6050_sample_t sample =
        decode_success(INT16_MAX, INT16_MIN, 0, 0,
                       INT16_MAX, INT16_MIN, 0);

    CHECK(near(sample.accel_x_g, 32767.0f / 16384.0f, 0.0001f));
    CHECK(near(sample.accel_y_g, -2.0f, 0.0001f));
    CHECK(near(sample.gyro_x_dps, 32767.0f / 131.0f, 0.0001f));
    CHECK(near(sample.gyro_y_dps, -32768.0f / 131.0f, 0.0001f));
}

static void test_decode_negative_temperature(void)
{
    iot_mpu6050_sample_t sample = decode_success(0, 0, 0, -340, 0, 0, 0);

    CHECK(near(sample.temperature_c, 35.53f, 0.0001f));
}

static void test_decode_frame_mpu6500_temperature(void)
{
    uint8_t raw[IOT_MPU6050_FRAME_SIZE];
    iot_mpu6050_sample_t sample;

    /* MPU6500：1335 / 333.87 + 21 = 25.00 C；同一帧按 MPU6050 公式约 40.46 C。 */
    encode_frame(16384, 0, 0, 1335, 131, 0, 0, raw);
    CHECK(iot_mpu6050_decode_frame_variant(raw, IOT_MPU6050_VARIANT_MPU6500,
                                           &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, 25.00f, 0.01f));
    CHECK(near(sample.accel_x_g, 1.0f, 0.0001f));
    CHECK(near(sample.gyro_x_dps, 1.0f, 0.0001f));

    CHECK(iot_mpu6050_decode_frame_variant(raw, IOT_MPU6050_VARIANT_MPU6050,
                                           &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, 40.46f, 0.01f));
}

static void test_decode_frame_variant_rejects_unknown_variant(void)
{
    uint8_t raw[IOT_MPU6050_FRAME_SIZE] = {0};
    iot_mpu6050_sample_t sample;

    CHECK(iot_mpu6050_decode_frame_variant(raw, (iot_mpu6050_variant_t)7,
                                           &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_decode_rejects_low_temperature_without_modifying_output(void)
{
    uint8_t raw[IOT_MPU6050_FRAME_SIZE];
    uint8_t expected[sizeof(iot_mpu6050_sample_t)];
    iot_mpu6050_sample_t sample;

    memset(&sample, 0x5A, sizeof(sample));
    memset(expected, 0x5A, sizeof(expected));
    encode_frame(1, 2, 3, -26100, 4, 5, 6, raw);
    CHECK(iot_mpu6050_decode_frame(raw, &sample) == IOT_SENSOR_ERR_RANGE);
    CHECK(memcmp(&sample, expected, sizeof(sample)) == 0);
}

static void test_decode_rejects_high_temperature(void)
{
    uint8_t raw[IOT_MPU6050_FRAME_SIZE];
    iot_mpu6050_sample_t sample;

    encode_frame(0, 0, 0, 16481, 0, 0, 0, raw);
    CHECK(iot_mpu6050_decode_frame(raw, &sample) == IOT_SENSOR_ERR_RANGE);
}

static void test_decode_rejects_null_arguments(void)
{
    uint8_t raw[IOT_MPU6050_FRAME_SIZE] = {0};
    iot_mpu6050_sample_t sample;

    CHECK(iot_mpu6050_decode_frame(NULL, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_mpu6050_decode_frame(raw, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

int main(void)
{
    test_chip_id_accepts_expected_value();
    test_chip_id_accepts_mpu6500_compatible();
    test_chip_id_rejects_zero();
    test_chip_id_rejects_unknown_value();
    test_variant_from_chip_id();
    test_decode_all_zero_frame();
    test_decode_positive_and_negative_one_g();
    test_decode_uses_big_endian_axis_order();
    test_decode_axis_extremes();
    test_decode_negative_temperature();
    test_decode_frame_mpu6500_temperature();
    test_decode_frame_variant_rejects_unknown_variant();
    test_decode_rejects_low_temperature_without_modifying_output();
    test_decode_rejects_high_temperature();
    test_decode_rejects_null_arguments();

    if (s_failures != 0) {
        printf("%d CHECK(s) failed\n", s_failures);
        return 1;
    }
    printf("all iot_sensor_mpu6050 checks passed\n");
    return 0;
}

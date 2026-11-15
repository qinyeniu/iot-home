#include "iot_sensor_mpu6050.h"

#include <stddef.h>

static int16_t read_be16(const uint8_t *raw)
{
    return (int16_t)(((uint16_t)raw[0] << 8) | (uint16_t)raw[1]);
}

iot_sensor_error_t iot_mpu6050_validate_chip_id(uint8_t chip_id)
{
    return chip_id == IOT_MPU6050_CHIP_ID ? IOT_SENSOR_OK
                                          : IOT_SENSOR_ERR_CHIP_ID;
}

iot_sensor_error_t iot_mpu6050_decode_frame(
    const uint8_t raw[IOT_MPU6050_FRAME_SIZE],
    iot_mpu6050_sample_t *out)
{
    iot_mpu6050_sample_t sample;

    if (raw == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    sample.accel_x_g =
        (float)read_be16(&raw[0]) / IOT_MPU6050_ACCEL_LSB_PER_G;
    sample.accel_y_g =
        (float)read_be16(&raw[2]) / IOT_MPU6050_ACCEL_LSB_PER_G;
    sample.accel_z_g =
        (float)read_be16(&raw[4]) / IOT_MPU6050_ACCEL_LSB_PER_G;
    sample.temperature_c =
        (float)read_be16(&raw[6]) / IOT_MPU6050_TEMP_LSB_PER_C +
        IOT_MPU6050_TEMP_OFFSET_C;
    sample.gyro_x_dps =
        (float)read_be16(&raw[8]) / IOT_MPU6050_GYRO_LSB_PER_DPS;
    sample.gyro_y_dps =
        (float)read_be16(&raw[10]) / IOT_MPU6050_GYRO_LSB_PER_DPS;
    sample.gyro_z_dps =
        (float)read_be16(&raw[12]) / IOT_MPU6050_GYRO_LSB_PER_DPS;

    if (sample.temperature_c < IOT_MPU6050_TEMPERATURE_MIN_C ||
        sample.temperature_c > IOT_MPU6050_TEMPERATURE_MAX_C) {
        return IOT_SENSOR_ERR_RANGE;
    }

    *out = sample;
    return IOT_SENSOR_OK;
}

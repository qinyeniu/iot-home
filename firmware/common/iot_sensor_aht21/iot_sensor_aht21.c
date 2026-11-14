#include "iot_sensor_aht21.h"

#define AHT21_CRC_INIT   0xFFU
#define AHT21_CRC_POLY   0x31U
#define AHT21_RAW_SCALE  1048576.0f

uint8_t iot_aht21_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = AHT21_CRC_INIT;
    size_t i;

    if (data == NULL) {
        return len == 0U ? AHT21_CRC_INIT : 0U;
    }

    for (i = 0U; i < len; ++i) {
        uint8_t bit;

        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit) {
            if ((crc & 0x80U) != 0U) {
                crc = (uint8_t)((crc << 1) ^ AHT21_CRC_POLY);
            } else {
                crc = (uint8_t)(crc << 1);
            }
        }
    }
    return crc;
}

bool iot_aht21_frame_crc_valid(
    const uint8_t frame[IOT_AHT21_FRAME_SIZE])
{
    if (frame == NULL) {
        return false;
    }
    return iot_aht21_crc8(frame, IOT_AHT21_FRAME_SIZE - 1U) ==
           frame[IOT_AHT21_FRAME_SIZE - 1U];
}

iot_sensor_error_t iot_aht21_decode_frame(
    const uint8_t frame[IOT_AHT21_FRAME_SIZE], iot_aht21_sample_t *out)
{
    uint32_t humidity_raw;
    uint32_t temperature_raw;
    float temperature_c;
    float humidity_pct;

    if (frame == NULL || out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }
    if ((frame[0] & IOT_AHT21_STATUS_BUSY) != 0U) {
        return IOT_SENSOR_ERR_NOT_READY;
    }
    if ((frame[0] & IOT_AHT21_STATUS_CALIBRATED) == 0U) {
        return IOT_SENSOR_ERR_NOT_READY;
    }
    if (!iot_aht21_frame_crc_valid(frame)) {
        return IOT_SENSOR_ERR_CRC;
    }

    humidity_raw = ((uint32_t)frame[1] << 12) |
                   ((uint32_t)frame[2] << 4) |
                   ((uint32_t)frame[3] >> 4);
    temperature_raw = ((uint32_t)(frame[3] & 0x0FU) << 16) |
                      ((uint32_t)frame[4] << 8) |
                      (uint32_t)frame[5];

    temperature_c = (float)temperature_raw / AHT21_RAW_SCALE * 200.0f - 50.0f;
    humidity_pct = (float)humidity_raw / AHT21_RAW_SCALE * 100.0f;

    if (temperature_c < IOT_AHT21_TEMP_MIN_C ||
        temperature_c > IOT_AHT21_TEMP_MAX_C ||
        humidity_pct < IOT_AHT21_HUM_MIN_PCT ||
        humidity_pct > IOT_AHT21_HUM_MAX_PCT) {
        return IOT_SENSOR_ERR_RANGE;
    }

    out->temperature_c = temperature_c;
    out->humidity_pct = humidity_pct;
    return IOT_SENSOR_OK;
}

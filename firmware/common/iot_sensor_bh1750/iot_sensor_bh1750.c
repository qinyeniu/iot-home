#include "iot_sensor_bh1750.h"

iot_sensor_error_t iot_bh1750_decode_raw(uint16_t raw,
                                         iot_bh1750_sample_t *out)
{
    if (out == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    out->lux = (float)raw / 1.2f;
    out->saturated = raw == IOT_BH1750_RAW_SATURATED;
    return IOT_SENSOR_OK;
}

iot_sensor_error_t iot_bh1750_decode_frame(
    const uint8_t frame[IOT_BH1750_FRAME_SIZE], iot_bh1750_sample_t *out)
{
    uint16_t raw;

    if (frame == NULL) {
        return IOT_SENSOR_ERR_INVALID_ARG;
    }

    raw = ((uint16_t)frame[0] << 8) | (uint16_t)frame[1];
    return iot_bh1750_decode_raw(raw, out);
}

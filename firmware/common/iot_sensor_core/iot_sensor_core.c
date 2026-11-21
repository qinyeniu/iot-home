#include "iot_sensor_core.h"

#include <stdio.h>
#include <string.h>

void iot_sensor_health_reset(iot_driver_health_t *health)
{
    if (health == NULL) {
        return;
    }
    memset(health, 0, sizeof(*health));
}

void iot_sensor_health_mark_initialized(iot_driver_health_t *health)
{
    if (health == NULL) {
        return;
    }
    health->initialized = true;
    health->online = false;
    health->last_error = IOT_SENSOR_OK;
    health->consecutive_failures = 0U;
}

void iot_sensor_health_mark_deinitialized(iot_driver_health_t *health)
{
    if (health == NULL) {
        return;
    }
    health->initialized = false;
    health->online = false;
}

void iot_sensor_health_on_success(iot_driver_health_t *health, uint64_t now_us,
                                  bool sample_valid)
{
    if (health == NULL) {
        return;
    }

    health->online = true;
    health->read_ok++;
    health->consecutive_failures = 0U;
    health->last_error = IOT_SENSOR_OK;
    health->last_ok_us = now_us;
    if (sample_valid) {
        health->last_sample_us = now_us;
    } else {
        health->invalid_samples++;
    }
}

void iot_sensor_health_on_failure(iot_driver_health_t *health,
                                  iot_sensor_error_t error, uint64_t now_us)
{
    if (health == NULL) {
        return;
    }

    health->online = false;
    health->read_fail++;
    health->consecutive_failures++;
    health->last_error = error;
    health->last_error_us = now_us;

    switch (error) {
    case IOT_SENSOR_ERR_BUS:
        health->bus_errors++;
        break;
    case IOT_SENSOR_ERR_TIMEOUT:
        health->timeout_errors++;
        break;
    case IOT_SENSOR_ERR_CRC:
        health->crc_errors++;
        break;
    case IOT_SENSOR_ERR_PROTOCOL:
        health->protocol_errors++;
        break;
    default:
        break;
    }
}

void iot_sensor_health_on_recover_attempt(iot_driver_health_t *health)
{
    if (health == NULL) {
        return;
    }
    health->recover_attempts++;
}

void iot_sensor_health_on_recover_result(iot_driver_health_t *health,
                                         bool success, uint64_t now_us)
{
    (void)now_us;

    if (health == NULL) {
        return;
    }
    if (success) {
        health->recover_ok++;
    }
}

bool iot_driver_health_format_line(const char *name,
                                   const iot_driver_health_t *health,
                                   char *out, size_t cap)
{
    if (out == NULL || cap == 0U) {
        return false;
    }
    out[0] = '\0';
    if (name == NULL || health == NULL) {
        return false;
    }

    int written = snprintf(out, cap, "%s=%u/%d/%lu/%lu/%lu/%lu/%lu",
                           name,
                           health->online ? 1U : 0U,
                           (int)health->last_error,
                           (unsigned long)health->consecutive_failures,
                           (unsigned long)health->read_ok,
                           (unsigned long)health->read_fail,
                           (unsigned long)health->invalid_samples,
                           (unsigned long)health->recover_attempts);
    if (written < 0 || (size_t)written >= cap) {
        out[0] = '\0';
        return false;
    }
    return true;
}

void iot_sensor_sample_meta_init(iot_sensor_sample_meta_t *meta,
                                 uint32_t sequence, uint64_t timestamp_us)
{
    if (meta == NULL) {
        return;
    }
    meta->valid = false;
    meta->sequence = sequence;
    meta->timestamp_us = timestamp_us;
    meta->error = IOT_SENSOR_OK;
}

void iot_sensor_sample_meta_set_valid(iot_sensor_sample_meta_t *meta)
{
    if (meta == NULL) {
        return;
    }
    meta->valid = true;
    meta->error = IOT_SENSOR_OK;
}

void iot_sensor_sample_meta_set_error(iot_sensor_sample_meta_t *meta,
                                      iot_sensor_error_t error)
{
    if (meta == NULL) {
        return;
    }
    meta->valid = false;
    meta->error = error;
}

void iot_sample_batch_meta_init(iot_sample_batch_meta_t *meta,
                                uint32_t sequence, uint64_t timestamp_us)
{
    if (meta == NULL) {
        return;
    }
    memset(meta, 0, sizeof(*meta));
    meta->sequence = sequence;
    meta->timestamp_us = timestamp_us;
}

void iot_sample_batch_meta_set_channel(iot_sample_batch_meta_t *meta,
                                       iot_sample_channel_t channel,
                                       bool valid,
                                       iot_sensor_error_t error)
{
    if (meta == NULL ||
        (unsigned)channel >= (unsigned)IOT_SAMPLE_BATCH_CHANNEL_COUNT) {
        return;
    }

    uint8_t bit = (uint8_t)(1U << (unsigned)channel);
    if (valid) {
        meta->valid_mask |= bit;
        meta->error_mask &= (uint8_t)~bit;
        error = IOT_SENSOR_OK;
    } else {
        meta->valid_mask &= (uint8_t)~bit;
        if (error != IOT_SENSOR_OK) {
            meta->error_mask |= bit;
        } else {
            meta->error_mask &= (uint8_t)~bit;
        }
    }
    meta->channel_error[channel] = error;
}

void iot_sample_batch_meta_set_channel_from_health(
    iot_sample_batch_meta_t *meta, iot_sample_channel_t channel, bool valid,
    const iot_driver_health_t *health)
{
    iot_sensor_error_t error = IOT_SENSOR_OK;
    if (!valid) {
        if (health == NULL) {
            error = IOT_SENSOR_ERR_NOT_INITIALIZED;
        } else if (health->last_error != IOT_SENSOR_OK) {
            error = health->last_error;
        } else {
            error = IOT_SENSOR_ERR_NOT_READY;
        }
    }
    iot_sample_batch_meta_set_channel(meta, channel, valid, error);
}

bool iot_sample_batch_meta_format_json(const iot_sample_batch_meta_t *meta,
                                       char *out, size_t out_size)
{
    if (out == NULL || out_size == 0U) {
        return false;
    }
    out[0] = '\0';
    if (meta == NULL) {
        return false;
    }

    iot_sensor_error_t first_error = IOT_SENSOR_OK;
    for (size_t i = 0; i < IOT_SAMPLE_BATCH_CHANNEL_COUNT; ++i) {
        if (meta->channel_error[i] != IOT_SENSOR_OK) {
            first_error = meta->channel_error[i];
            break;
        }
    }

    int written = snprintf(
        out, out_size,
        "{\"v\":1,\"seq\":%lu,\"up_ms\":%llu,\"valid\":%u,"
        "\"err_mask\":%u,\"err\":\"%s\"}",
        (unsigned long)meta->sequence,
        (unsigned long long)(meta->timestamp_us / 1000U),
        (unsigned)meta->valid_mask, (unsigned)meta->error_mask,
        iot_sensor_error_to_string(first_error));
    if (written < 0 || (size_t)written >= out_size) {
        out[0] = '\0';
        return false;
    }
    return true;
}

#define IOT_SAMPLE_MASK_ALL \
    ((uint8_t)((1U << IOT_SAMPLE_BATCH_CHANNEL_COUNT) - 1U))

static uint16_t iot_sample_crc16_ccitt(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (unsigned bit = 0; bit < 8U; ++bit) {
            if ((crc & 0x8000U) != 0U) {
                crc = (uint16_t)((crc << 1) ^ 0x1021U);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

static void iot_sample_put_u16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & 0xFFU);
    out[1] = (uint8_t)((value >> 8) & 0xFFU);
}

static void iot_sample_put_u32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value & 0xFFU);
    out[1] = (uint8_t)((value >> 8) & 0xFFU);
    out[2] = (uint8_t)((value >> 16) & 0xFFU);
    out[3] = (uint8_t)((value >> 24) & 0xFFU);
}

static uint16_t iot_sample_get_u16(const uint8_t *in)
{
    return (uint16_t)((uint16_t)in[0] | ((uint16_t)in[1] << 8));
}

static uint32_t iot_sample_get_u32(const uint8_t *in)
{
    return (uint32_t)in[0] | ((uint32_t)in[1] << 8) |
           ((uint32_t)in[2] << 16) | ((uint32_t)in[3] << 24);
}

/*
 * 校验掩码与逐通道错误码的一致性。返回 false 时帧不可信。
 * 规则：错误位必须与 channel_error 非 OK 一一对应；有效位与错误位互斥。
 */
static bool iot_sample_frame_state_valid(const iot_sample_batch_meta_t *meta)
{
    if ((meta->valid_mask & (uint8_t)~IOT_SAMPLE_MASK_ALL) != 0U ||
        (meta->error_mask & (uint8_t)~IOT_SAMPLE_MASK_ALL) != 0U) {
        return false;
    }
    if ((meta->valid_mask & meta->error_mask) != 0U) {
        return false;
    }
    for (size_t i = 0; i < IOT_SAMPLE_BATCH_CHANNEL_COUNT; ++i) {
        iot_sensor_error_t error = meta->channel_error[i];
        if ((unsigned)error > (unsigned)IOT_SENSOR_ERR_INTERNAL) {
            return false;
        }
        bool error_bit = ((meta->error_mask >> i) & 0x01U) != 0U;
        bool has_error = error != IOT_SENSOR_OK;
        if (error_bit != has_error) {
            return false;
        }
    }
    return true;
}

bool iot_sample_frame_encode(const iot_sample_batch_meta_t *meta,
                             uint8_t *out, size_t out_size)
{
    if (out != NULL && out_size > 0U) {
        memset(out, 0, out_size);
    }
    if (meta == NULL || out == NULL || out_size < IOT_SAMPLE_FRAME_SIZE) {
        return false;
    }
    if (!iot_sample_frame_state_valid(meta)) {
        return false;
    }

    out[0] = (uint8_t)IOT_SAMPLE_FRAME_VERSION;
    out[1] = meta->valid_mask;
    out[2] = meta->error_mask;
    iot_sample_put_u32(&out[3], meta->sequence);
    iot_sample_put_u32(&out[7], (uint32_t)(meta->timestamp_us / 1000U));
    for (size_t i = 0; i < IOT_SAMPLE_BATCH_CHANNEL_COUNT; ++i) {
        out[11U + i] = (uint8_t)meta->channel_error[i];
    }
    iot_sample_put_u16(&out[17], iot_sample_crc16_ccitt(out, 17U));
    return true;
}

bool iot_sample_frame_decode(const uint8_t *frame, size_t frame_size,
                             iot_sample_batch_meta_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (frame == NULL || frame_size != IOT_SAMPLE_FRAME_SIZE) {
        return false;
    }
    if (frame[0] != (uint8_t)IOT_SAMPLE_FRAME_VERSION) {
        return false;
    }
    if ((frame[1] & (uint8_t)~IOT_SAMPLE_MASK_ALL) != 0U ||
        (frame[2] & (uint8_t)~IOT_SAMPLE_MASK_ALL) != 0U) {
        return false;
    }
    if ((frame[1] & frame[2]) != 0U) {
        return false;
    }
    for (size_t i = 0; i < IOT_SAMPLE_BATCH_CHANNEL_COUNT; ++i) {
        uint8_t code = frame[11U + i];
        if (code > (uint8_t)IOT_SENSOR_ERR_INTERNAL) {
            return false;
        }
        bool error_bit = ((frame[2] >> i) & 0x01U) != 0U;
        if (error_bit != (code != 0U)) {
            return false;
        }
    }
    if (iot_sample_get_u16(&frame[17]) != iot_sample_crc16_ccitt(frame, 17U)) {
        return false;
    }

    out->sequence = iot_sample_get_u32(&frame[3]);
    out->timestamp_us = (uint64_t)iot_sample_get_u32(&frame[7]) * 1000U;
    out->valid_mask = frame[1];
    out->error_mask = frame[2];
    for (size_t i = 0; i < IOT_SAMPLE_BATCH_CHANNEL_COUNT; ++i) {
        out->channel_error[i] = (iot_sensor_error_t)frame[11U + i];
    }
    return true;
}

void iot_sample_frame_to_parts(const uint8_t *frame,
                               iot_sample_frame_parts_t *parts)
{
    if (frame == NULL || parts == NULL) {
        return;
    }
    memset(parts, 0, sizeof(*parts));
    parts->word[0] = (uint64_t)iot_sample_get_u32(&frame[0]) |
                     ((uint64_t)iot_sample_get_u32(&frame[4]) << 32);
    parts->word[1] = (uint64_t)iot_sample_get_u32(&frame[8]) |
                     ((uint64_t)iot_sample_get_u32(&frame[12]) << 32);
    parts->tail = (uint32_t)frame[16] | ((uint32_t)frame[17] << 8) |
                  ((uint32_t)frame[18] << 16);
}

bool iot_sample_frame_from_parts(const iot_sample_frame_parts_t *parts,
                                 uint8_t *out, size_t out_size)
{
    if (out != NULL && out_size > 0U) {
        memset(out, 0, out_size);
    }
    if (parts == NULL || out == NULL || out_size < IOT_SAMPLE_FRAME_SIZE) {
        return false;
    }
    if (parts->tail > 0xFFFFFFU) {
        return false;
    }

    iot_sample_put_u32(&out[0], (uint32_t)(parts->word[0] & 0xFFFFFFFFU));
    iot_sample_put_u32(&out[4], (uint32_t)(parts->word[0] >> 32));
    iot_sample_put_u32(&out[8], (uint32_t)(parts->word[1] & 0xFFFFFFFFU));
    iot_sample_put_u32(&out[12], (uint32_t)(parts->word[1] >> 32));
    out[16] = (uint8_t)(parts->tail & 0xFFU);
    out[17] = (uint8_t)((parts->tail >> 8) & 0xFFU);
    out[18] = (uint8_t)((parts->tail >> 16) & 0xFFU);
    return true;
}

void iot_sample_frame_accum_reset(iot_sample_frame_accum_t *accum)
{
    if (accum == NULL) {
        return;
    }
    memset(accum, 0, sizeof(*accum));
}

bool iot_sample_frame_accum_add(iot_sample_frame_accum_t *accum, uint8_t part,
                                const uint8_t *data, size_t len)
{
    if (accum == NULL || data == NULL || part > 2U) {
        return false;
    }
    switch (part) {
    case 0:
        if (len != 8U) {
            return false;
        }
        accum->parts.word[0] = (uint64_t)iot_sample_get_u32(&data[0]) |
                               ((uint64_t)iot_sample_get_u32(&data[4]) << 32);
        break;
    case 1:
        if (len != 8U) {
            return false;
        }
        accum->parts.word[1] = (uint64_t)iot_sample_get_u32(&data[0]) |
                               ((uint64_t)iot_sample_get_u32(&data[4]) << 32);
        break;
    default:
        if (len != 3U) {
            return false;
        }
        accum->parts.tail = (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
                            ((uint32_t)data[2] << 16);
        break;
    }
    accum->seen_mask |= (uint8_t)(1U << part);
    return true;
}

bool iot_sample_frame_accum_complete(const iot_sample_frame_accum_t *accum)
{
    return accum != NULL && accum->seen_mask == IOT_SAMPLE_FRAME_SEEN_ALL;
}

const char *iot_sensor_error_to_string(iot_sensor_error_t error)
{
    switch (error) {
    case IOT_SENSOR_OK:
        return "OK";
    case IOT_SENSOR_ERR_INVALID_ARG:
        return "INVALID_ARG";
    case IOT_SENSOR_ERR_NOT_INITIALIZED:
        return "NOT_INITIALIZED";
    case IOT_SENSOR_ERR_BUS:
        return "BUS";
    case IOT_SENSOR_ERR_TIMEOUT:
        return "TIMEOUT";
    case IOT_SENSOR_ERR_CRC:
        return "CRC";
    case IOT_SENSOR_ERR_RANGE:
        return "RANGE";
    case IOT_SENSOR_ERR_CHIP_ID:
        return "CHIP_ID";
    case IOT_SENSOR_ERR_NOT_READY:
        return "NOT_READY";
    case IOT_SENSOR_ERR_PROTOCOL:
        return "PROTOCOL";
    case IOT_SENSOR_ERR_UNSUPPORTED:
        return "UNSUPPORTED";
    case IOT_SENSOR_ERR_INTERNAL:
        return "INTERNAL";
    default:
        return "UNKNOWN";
    }
}

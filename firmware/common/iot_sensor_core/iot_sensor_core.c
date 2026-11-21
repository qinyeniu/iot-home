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

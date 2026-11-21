#include "iot_sensor_core.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static void test_reset_and_error_strings(void)
{
    iot_driver_health_t health;

    memset(&health, 0xFF, sizeof(health));
    iot_sensor_health_reset(&health);

    CHECK(!health.initialized);
    CHECK(!health.online);
    CHECK(health.last_error == IOT_SENSOR_OK);
    CHECK(health.consecutive_failures == 0U);
    CHECK(health.read_ok == 0U);
    CHECK(health.read_fail == 0U);
    CHECK(health.invalid_samples == 0U);
    CHECK(health.recover_attempts == 0U);
    CHECK(health.recover_ok == 0U);
    CHECK(health.bus_errors == 0U);
    CHECK(health.timeout_errors == 0U);
    CHECK(health.crc_errors == 0U);
    CHECK(health.protocol_errors == 0U);
    CHECK(health.last_ok_us == 0U);
    CHECK(health.last_error_us == 0U);
    CHECK(health.last_sample_us == 0U);

    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_OK), "OK") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_INVALID_ARG),
                 "INVALID_ARG") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_NOT_INITIALIZED),
                 "NOT_INITIALIZED") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_BUS), "BUS") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_TIMEOUT),
                 "TIMEOUT") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_CRC), "CRC") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_RANGE), "RANGE") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_CHIP_ID),
                 "CHIP_ID") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_NOT_READY),
                 "NOT_READY") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_PROTOCOL),
                 "PROTOCOL") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_UNSUPPORTED),
                 "UNSUPPORTED") == 0);
    CHECK(strcmp(iot_sensor_error_to_string(IOT_SENSOR_ERR_INTERNAL),
                 "INTERNAL") == 0);
    CHECK(strcmp(iot_sensor_error_to_string((iot_sensor_error_t)999),
                 "UNKNOWN") == 0);

    iot_sensor_health_reset(NULL);
}

static void test_sample_metadata(void)
{
    iot_sensor_sample_meta_t meta;

    iot_sensor_sample_meta_init(&meta, 7U, 1000U);
    CHECK(!meta.valid);
    CHECK(meta.sequence == 7U);
    CHECK(meta.timestamp_us == 1000U);
    CHECK(meta.error == IOT_SENSOR_OK);

    iot_sensor_sample_meta_set_valid(&meta);
    CHECK(meta.valid);
    CHECK(meta.error == IOT_SENSOR_OK);

    iot_sensor_sample_meta_set_error(&meta, IOT_SENSOR_ERR_CRC);
    CHECK(!meta.valid);
    CHECK(meta.error == IOT_SENSOR_ERR_CRC);

    iot_sensor_sample_meta_init(NULL, 1U, 2U);
    iot_sensor_sample_meta_set_valid(NULL);
    iot_sensor_sample_meta_set_error(NULL, IOT_SENSOR_ERR_BUS);
}

static void test_initialization_and_success(void)
{
    iot_driver_health_t health;

    iot_sensor_health_reset(&health);
    iot_sensor_health_mark_initialized(&health);
    CHECK(health.initialized);
    CHECK(!health.online);
    CHECK(health.last_error == IOT_SENSOR_OK);

    health.consecutive_failures = 3U;
    health.online = false;
    iot_sensor_health_on_success(&health, 1000U, true);
    CHECK(health.online);
    CHECK(health.read_ok == 1U);
    CHECK(health.consecutive_failures == 0U);
    CHECK(health.last_error == IOT_SENSOR_OK);
    CHECK(health.last_ok_us == 1000U);
    CHECK(health.last_sample_us == 1000U);
    CHECK(health.invalid_samples == 0U);

    iot_sensor_health_on_success(&health, 2000U, false);
    CHECK(health.online);
    CHECK(health.read_ok == 2U);
    CHECK(health.invalid_samples == 1U);
    CHECK(health.last_ok_us == 2000U);
    CHECK(health.last_sample_us == 1000U);

    iot_sensor_health_mark_deinitialized(&health);
    CHECK(!health.initialized);
    CHECK(!health.online);

    iot_sensor_health_mark_initialized(NULL);
    iot_sensor_health_mark_deinitialized(NULL);
    iot_sensor_health_on_success(NULL, 1U, true);
}

static void test_failure_categories(void)
{
    iot_driver_health_t health;

    iot_sensor_health_reset(&health);
    iot_sensor_health_on_failure(&health, IOT_SENSOR_ERR_BUS, 100U);
    CHECK(!health.online);
    CHECK(health.read_fail == 1U);
    CHECK(health.consecutive_failures == 1U);
    CHECK(health.last_error == IOT_SENSOR_ERR_BUS);
    CHECK(health.last_error_us == 100U);
    CHECK(health.bus_errors == 1U);

    iot_sensor_health_on_failure(&health, IOT_SENSOR_ERR_TIMEOUT, 200U);
    CHECK(health.read_fail == 2U);
    CHECK(health.consecutive_failures == 2U);
    CHECK(health.timeout_errors == 1U);

    iot_sensor_health_on_failure(&health, IOT_SENSOR_ERR_CRC, 300U);
    CHECK(health.crc_errors == 1U);

    iot_sensor_health_on_failure(&health, IOT_SENSOR_ERR_PROTOCOL, 400U);
    CHECK(health.protocol_errors == 1U);

    iot_sensor_health_on_failure(&health, IOT_SENSOR_ERR_RANGE, 500U);
    CHECK(health.read_fail == 5U);
    CHECK(health.last_error == IOT_SENSOR_ERR_RANGE);

    iot_sensor_health_on_failure(NULL, IOT_SENSOR_ERR_BUS, 1U);
}

static void test_recovery_counters(void)
{
    iot_driver_health_t health;

    iot_sensor_health_reset(&health);
    iot_sensor_health_on_recover_attempt(&health);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);

    iot_sensor_health_on_recover_result(&health, false, 100U);
    CHECK(health.recover_attempts == 1U);
    CHECK(health.recover_ok == 0U);

    iot_sensor_health_on_recover_attempt(&health);
    iot_sensor_health_on_recover_result(&health, true, 200U);
    CHECK(health.recover_attempts == 2U);
    CHECK(health.recover_ok == 1U);

    iot_sensor_health_on_recover_attempt(NULL);
    iot_sensor_health_on_recover_result(NULL, true, 1U);
}

static void test_batch_metadata(void)
{
    iot_sample_batch_meta_t meta;
    iot_driver_health_t health;
    char json[192];

    iot_sample_batch_meta_init(&meta, 42U, 1234567U);
    CHECK(meta.sequence == 42U);
    CHECK(meta.timestamp_us == 1234567U);
    CHECK(meta.valid_mask == 0U);
    CHECK(meta.error_mask == 0U);
    for (size_t i = 0; i < IOT_SAMPLE_BATCH_CHANNEL_COUNT; ++i) {
        CHECK(meta.channel_error[i] == IOT_SENSOR_OK);
    }

    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_TEMP_HUM, true,
                                      IOT_SENSOR_ERR_BUS);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_LUX, false,
                                      IOT_SENSOR_ERR_CRC);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_PRESSURE, true,
                                      IOT_SENSOR_OK);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_AIR, false,
                                      IOT_SENSOR_ERR_TIMEOUT);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_IMU, true,
                                      IOT_SENSOR_OK);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_RADAR, true,
                                      IOT_SENSOR_OK);
    CHECK(meta.valid_mask == 0x35U);
    CHECK(meta.error_mask == 0x0AU);
    CHECK(meta.channel_error[IOT_SAMPLE_CHANNEL_TEMP_HUM] == IOT_SENSOR_OK);
    CHECK(meta.channel_error[IOT_SAMPLE_CHANNEL_LUX] == IOT_SENSOR_ERR_CRC);
    CHECK(meta.channel_error[IOT_SAMPLE_CHANNEL_AIR] == IOT_SENSOR_ERR_TIMEOUT);

    CHECK(iot_sample_batch_meta_format_json(&meta, json, sizeof(json)));
    CHECK(strcmp(json,
                 "{\"v\":1,\"seq\":42,\"up_ms\":1234,\"valid\":53,"
                 "\"err_mask\":10,\"err\":\"CRC\"}") == 0);

    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_LUX, true,
                                      IOT_SENSOR_OK);
    CHECK(meta.valid_mask == 0x37U);
    CHECK(meta.error_mask == 0x08U);
    CHECK(iot_sample_batch_meta_format_json(&meta, json, sizeof(json)));
    CHECK(strstr(json, "\"err_mask\":8,\"err\":\"TIMEOUT\"") != NULL);

    uint8_t before_valid = meta.valid_mask;
    uint8_t before_error = meta.error_mask;
    iot_sample_batch_meta_set_channel(&meta,
                                      (iot_sample_channel_t)IOT_SAMPLE_BATCH_CHANNEL_COUNT,
                                      true, IOT_SENSOR_ERR_BUS);
    CHECK(meta.valid_mask == before_valid);
    CHECK(meta.error_mask == before_error);

    iot_sensor_health_reset(&health);
    health.last_error = IOT_SENSOR_ERR_RANGE;
    iot_sample_batch_meta_set_channel_from_health(
        &meta, IOT_SAMPLE_CHANNEL_AIR, false, &health);
    CHECK(meta.channel_error[IOT_SAMPLE_CHANNEL_AIR] == IOT_SENSOR_ERR_RANGE);
    CHECK((meta.error_mask & (1U << IOT_SAMPLE_CHANNEL_AIR)) != 0);

    iot_sample_batch_meta_set_channel_from_health(
        &meta, IOT_SAMPLE_CHANNEL_AIR, true, &health);
    CHECK(meta.channel_error[IOT_SAMPLE_CHANNEL_AIR] == IOT_SENSOR_OK);
    CHECK((meta.error_mask & (1U << IOT_SAMPLE_CHANNEL_AIR)) == 0);

    iot_sample_batch_meta_set_channel_from_health(
        &meta, IOT_SAMPLE_CHANNEL_AIR, false, NULL);
    CHECK(meta.channel_error[IOT_SAMPLE_CHANNEL_AIR] ==
          IOT_SENSOR_ERR_NOT_INITIALIZED);

    iot_sensor_health_reset(&health);
    iot_sample_batch_meta_set_channel_from_health(
        &meta, IOT_SAMPLE_CHANNEL_AIR, false, &health);
    CHECK(meta.channel_error[IOT_SAMPLE_CHANNEL_AIR] ==
          IOT_SENSOR_ERR_NOT_READY);

    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_AIR, false,
                                      IOT_SENSOR_OK);
    CHECK(meta.channel_error[IOT_SAMPLE_CHANNEL_AIR] == IOT_SENSOR_OK);
    CHECK((meta.error_mask & (1U << IOT_SAMPLE_CHANNEL_AIR)) == 0);

    CHECK(iot_sample_batch_meta_format_json(&meta, json, sizeof(json)));
    size_t needed = strlen(json) + 1U;
    CHECK(iot_sample_batch_meta_format_json(&meta, json, needed));
    CHECK(iot_sample_batch_meta_format_json(&meta, json, needed - 1U) == false);
    CHECK(json[0] == '\0');
    CHECK(iot_sample_batch_meta_format_json(&meta, json, 0U) == false);
    CHECK(iot_sample_batch_meta_format_json(&meta, NULL, sizeof(json)) == false);
    CHECK(iot_sample_batch_meta_format_json(NULL, json, sizeof(json)) == false);

    iot_sample_batch_meta_init(NULL, 1U, 2U);
    iot_sample_batch_meta_set_channel(NULL, IOT_SAMPLE_CHANNEL_LUX, true,
                                      IOT_SENSOR_OK);
    iot_sample_batch_meta_set_channel_from_health(
        NULL, IOT_SAMPLE_CHANNEL_LUX, true, NULL);
}

static void test_sample_frame_roundtrip(void)
{
    iot_sample_batch_meta_t meta;
    iot_sample_batch_meta_t decoded;
    uint8_t frame[IOT_SAMPLE_FRAME_SIZE + 4U];

    iot_sample_batch_meta_init(&meta, 0x11223344U, 5000000U);
    for (unsigned ch = 0; ch < IOT_SAMPLE_BATCH_CHANNEL_COUNT; ++ch) {
        iot_sample_batch_meta_set_channel(&meta, (iot_sample_channel_t)ch, true,
                                          IOT_SENSOR_OK);
    }

    memset(frame, 0xAA, sizeof(frame));
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)));
    CHECK(frame[0] == IOT_SAMPLE_FRAME_VERSION);
    CHECK(frame[1] == 0x3FU);
    CHECK(frame[2] == 0U);
    CHECK(frame[3] == 0x44U);
    CHECK(frame[4] == 0x33U);
    CHECK(frame[5] == 0x22U);
    CHECK(frame[6] == 0x11U);
    CHECK(frame[7] == 0x88U);
    CHECK(frame[8] == 0x13U);
    CHECK(frame[9] == 0U);
    CHECK(frame[10] == 0U);
    for (size_t i = 0; i < IOT_SAMPLE_BATCH_CHANNEL_COUNT; ++i) {
        CHECK(frame[11U + i] == (uint8_t)IOT_SENSOR_OK);
    }

    memset(&decoded, 0xAA, sizeof(decoded));
    CHECK(iot_sample_frame_decode(frame, IOT_SAMPLE_FRAME_SIZE, &decoded));
    CHECK(decoded.sequence == 0x11223344U);
    CHECK(decoded.timestamp_us == 5000000U);
    CHECK(decoded.valid_mask == meta.valid_mask);
    CHECK(decoded.error_mask == meta.error_mask);
    for (size_t i = 0; i < IOT_SAMPLE_BATCH_CHANNEL_COUNT; ++i) {
        CHECK(decoded.channel_error[i] == IOT_SENSOR_OK);
    }

    CHECK(iot_sample_frame_encode(&meta, frame, IOT_SAMPLE_FRAME_SIZE));
    CHECK(iot_sample_frame_decode(frame, IOT_SAMPLE_FRAME_SIZE, &decoded));
    CHECK(decoded.sequence == meta.sequence);
}

static void test_sample_frame_error_channels(void)
{
    iot_sample_batch_meta_t meta;
    iot_sample_batch_meta_t decoded;
    uint8_t frame[IOT_SAMPLE_FRAME_SIZE];

    iot_sample_batch_meta_init(&meta, 7U, 1234567U);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_TEMP_HUM, true,
                                      IOT_SENSOR_ERR_BUS);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_LUX, false,
                                      IOT_SENSOR_ERR_CRC);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_PRESSURE, true,
                                      IOT_SENSOR_OK);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_AIR, false,
                                      IOT_SENSOR_ERR_TIMEOUT);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_IMU, false,
                                      IOT_SENSOR_ERR_CHIP_ID);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_RADAR, true,
                                      IOT_SENSOR_OK);
    CHECK(meta.valid_mask == 0x25U);
    CHECK(meta.error_mask == 0x1AU);

    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)));
    CHECK(frame[11U + IOT_SAMPLE_CHANNEL_LUX] == (uint8_t)IOT_SENSOR_ERR_CRC);
    CHECK(frame[11U + IOT_SAMPLE_CHANNEL_AIR] ==
          (uint8_t)IOT_SENSOR_ERR_TIMEOUT);
    CHECK(frame[11U + IOT_SAMPLE_CHANNEL_IMU] ==
          (uint8_t)IOT_SENSOR_ERR_CHIP_ID);

    CHECK(iot_sample_frame_decode(frame, sizeof(frame), &decoded));
    CHECK(decoded.sequence == 7U);
    CHECK(decoded.timestamp_us == 1234000U);
    CHECK(decoded.valid_mask == 0x25U);
    CHECK(decoded.error_mask == 0x1AU);
    CHECK(decoded.channel_error[IOT_SAMPLE_CHANNEL_TEMP_HUM] == IOT_SENSOR_OK);
    CHECK(decoded.channel_error[IOT_SAMPLE_CHANNEL_LUX] == IOT_SENSOR_ERR_CRC);
    CHECK(decoded.channel_error[IOT_SAMPLE_CHANNEL_AIR] ==
          IOT_SENSOR_ERR_TIMEOUT);
    CHECK(decoded.channel_error[IOT_SAMPLE_CHANNEL_IMU] ==
          IOT_SENSOR_ERR_CHIP_ID);
}

static void test_sample_frame_encode_rejects(void)
{
    iot_sample_batch_meta_t meta;
    uint8_t frame[IOT_SAMPLE_FRAME_SIZE + 4U];

    iot_sample_batch_meta_init(&meta, 1U, 2000U);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_TEMP_HUM, true,
                                      IOT_SENSOR_OK);

    CHECK(iot_sample_frame_encode(NULL, frame, sizeof(frame)) == false);
    CHECK(iot_sample_frame_encode(&meta, NULL, sizeof(frame)) == false);

    memset(frame, 0xAA, sizeof(frame));
    CHECK(iot_sample_frame_encode(&meta, frame, IOT_SAMPLE_FRAME_SIZE - 1U) ==
          false);
    CHECK(frame[0] == 0U);
    CHECK(frame[IOT_SAMPLE_FRAME_SIZE - 2U] == 0U);

    CHECK(iot_sample_frame_encode(&meta, frame, 0U) == false);
    CHECK(iot_sample_frame_encode(&meta, frame, 4U) == false);

    iot_sample_batch_meta_init(&meta, 1U, 0U);
    meta.valid_mask = 0x01U;
    meta.error_mask = 0x01U;
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)) == false);

    iot_sample_batch_meta_init(&meta, 1U, 0U);
    meta.valid_mask = 0x40U;
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)) == false);

    iot_sample_batch_meta_init(&meta, 1U, 0U);
    meta.error_mask = 0x01U;
    meta.channel_error[0] = (iot_sensor_error_t)0x7F;
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)) == false);

    iot_sample_batch_meta_init(&meta, 1U, 0U);
    meta.error_mask = 0x01U;
    meta.channel_error[0] = IOT_SENSOR_OK;
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)) == false);

    iot_sample_batch_meta_init(&meta, 1U, 0U);
    meta.channel_error[2] = IOT_SENSOR_ERR_BUS;
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)) == false);
}

static void test_sample_frame_decode_rejects(void)
{
    iot_sample_batch_meta_t meta;
    iot_sample_batch_meta_t decoded;
    uint8_t frame[IOT_SAMPLE_FRAME_SIZE];

    iot_sample_batch_meta_init(&meta, 9U, 9000U);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_RADAR, false,
                                      IOT_SENSOR_ERR_PROTOCOL);
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)));

    memset(&decoded, 0xAA, sizeof(decoded));
    CHECK(iot_sample_frame_decode(NULL, IOT_SAMPLE_FRAME_SIZE, &decoded) ==
          false);
    CHECK(decoded.sequence == 0U);
    CHECK(decoded.valid_mask == 0U);

    CHECK(iot_sample_frame_decode(frame, IOT_SAMPLE_FRAME_SIZE, NULL) == false);
    CHECK(iot_sample_frame_decode(frame, 0U, &decoded) == false);
    CHECK(iot_sample_frame_decode(frame, IOT_SAMPLE_FRAME_SIZE - 1U,
                                  &decoded) == false);
    CHECK(iot_sample_frame_decode(frame, IOT_SAMPLE_FRAME_SIZE + 1U,
                                  &decoded) == false);
    CHECK(decoded.sequence == 0U);

    frame[0] = IOT_SAMPLE_FRAME_VERSION + 1U;
    CHECK(iot_sample_frame_decode(frame, sizeof(frame), &decoded) == false);

    frame[0] = IOT_SAMPLE_FRAME_VERSION;
    frame[1] |= 0x40U;
    CHECK(iot_sample_frame_decode(frame, sizeof(frame), &decoded) == false);

    frame[1] = 0x01U;
    frame[2] = 0x01U;
    CHECK(iot_sample_frame_decode(frame, sizeof(frame), &decoded) == false);

    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)));
    frame[2] |= 0x40U;
    CHECK(iot_sample_frame_decode(frame, sizeof(frame), &decoded) == false);

    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)));
    frame[1] = 0x01U;
    frame[2] = 0x02U;
    frame[11] = (uint8_t)IOT_SENSOR_ERR_INTERNAL + 1U;
    CHECK(iot_sample_frame_decode(frame, sizeof(frame), &decoded) == false);

    frame[11] = (uint8_t)IOT_SENSOR_OK;
    CHECK(iot_sample_frame_decode(frame, sizeof(frame), &decoded) == false);

    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)));
    frame[3] ^= 0x01U;
    CHECK(iot_sample_frame_decode(frame, sizeof(frame), &decoded) == false);
    CHECK(decoded.error_mask == 0U);
}

static void test_sample_frame_timestamp_truncation(void)
{
    iot_sample_batch_meta_t meta;
    iot_sample_batch_meta_t decoded;
    uint8_t frame[IOT_SAMPLE_FRAME_SIZE];

    iot_sample_batch_meta_init(&meta, 1U, (uint64_t)0x100000000ULL * 1000ULL);
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)));
    CHECK(frame[7] == 0U);
    CHECK(frame[8] == 0U);
    CHECK(frame[9] == 0U);
    CHECK(frame[10] == 0U);
    CHECK(iot_sample_frame_decode(frame, sizeof(frame), &decoded));
    CHECK(decoded.timestamp_us == 0U);
}

static void test_sample_frame_parts(void)
{
    iot_sample_batch_meta_t meta;
    iot_sample_batch_meta_t decoded;
    iot_sample_frame_parts_t parts;
    uint8_t frame[IOT_SAMPLE_FRAME_SIZE];
    uint8_t joined[IOT_SAMPLE_FRAME_SIZE];

    iot_sample_batch_meta_init(&meta, 0xDEADBEEFU, 1234567000U);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_LUX, false,
                                      IOT_SENSOR_ERR_TIMEOUT);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_RADAR, true,
                                      IOT_SENSOR_OK);
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)));

    iot_sample_frame_to_parts(NULL, &parts);
    iot_sample_frame_to_parts(frame, NULL);

    iot_sample_frame_to_parts(frame, &parts);
    CHECK(iot_sample_frame_from_parts(&parts, joined, sizeof(joined)));
    CHECK(memcmp(frame, joined, sizeof(frame)) == 0);
    CHECK(iot_sample_frame_decode(joined, sizeof(joined), &decoded));
    CHECK(decoded.sequence == 0xDEADBEEFU);
    CHECK(decoded.timestamp_us == 1234567000U);
    CHECK(decoded.error_mask == 0x02U);

    parts.tail = 0x01000000U;
    memset(joined, 0xAA, sizeof(joined));
    CHECK(iot_sample_frame_from_parts(&parts, joined, sizeof(joined)) == false);
    CHECK(joined[0] == 0U);

    CHECK(iot_sample_frame_from_parts(NULL, joined, sizeof(joined)) == false);
    CHECK(iot_sample_frame_from_parts(&parts, NULL, sizeof(joined)) == false);
    CHECK(iot_sample_frame_from_parts(&parts, joined,
                                      IOT_SAMPLE_FRAME_SIZE - 1U) == false);
}

static void test_sample_frame_accumulator(void)
{
    iot_sample_batch_meta_t meta;
    iot_sample_frame_parts_t parts;
    iot_sample_frame_accum_t accum;
    uint8_t frame[IOT_SAMPLE_FRAME_SIZE];
    uint8_t joined[IOT_SAMPLE_FRAME_SIZE];
    const uint8_t *word0 = &frame[0];
    const uint8_t *word1 = &frame[8];
    const uint8_t *tail = &frame[16];

    iot_sample_batch_meta_init(&meta, 77U, 9000000U);
    iot_sample_batch_meta_set_channel(&meta, IOT_SAMPLE_CHANNEL_IMU, false,
                                      IOT_SENSOR_ERR_BUS);
    CHECK(iot_sample_frame_encode(&meta, frame, sizeof(frame)));
    iot_sample_frame_to_parts(frame, &parts);

    iot_sample_frame_accum_reset(NULL);
    iot_sample_frame_accum_reset(&accum);
    CHECK(iot_sample_frame_accum_complete(&accum) == false);
    CHECK(iot_sample_frame_accum_complete(NULL) == false);

    CHECK(iot_sample_frame_accum_add(&accum, 1U, word1, 8U));
    CHECK(iot_sample_frame_accum_complete(&accum) == false);
    CHECK(iot_sample_frame_accum_add(&accum, 0U, word0, 8U));
    CHECK(iot_sample_frame_accum_complete(&accum) == false);
    CHECK(iot_sample_frame_accum_add(&accum, 2U, tail, 3U));
    CHECK(iot_sample_frame_accum_complete(&accum));

    CHECK(iot_sample_frame_from_parts(&accum.parts, joined, sizeof(joined)));
    CHECK(memcmp(frame, joined, sizeof(frame)) == 0);

    CHECK(iot_sample_frame_accum_add(&accum, 2U, tail, 3U));
    CHECK(iot_sample_frame_accum_complete(&accum));

    iot_sample_frame_accum_reset(&accum);
    CHECK(iot_sample_frame_accum_complete(&accum) == false);
    CHECK(iot_sample_frame_accum_add(&accum, 0U, word0, 7U) == false);
    CHECK(iot_sample_frame_accum_add(&accum, 1U, word1, 9U) == false);
    CHECK(iot_sample_frame_accum_add(&accum, 2U, tail, 2U) == false);
    CHECK(iot_sample_frame_accum_add(&accum, 3U, tail, 3U) == false);
    CHECK(iot_sample_frame_accum_add(NULL, 0U, word0, 8U) == false);
    CHECK(iot_sample_frame_accum_add(&accum, 0U, NULL, 8U) == false);
    CHECK(iot_sample_frame_accum_complete(&accum) == false);
}

static void test_health_line_format(void)
{
    char line[80];
    iot_driver_health_t health = {0};

    CHECK(iot_driver_health_format_line("aht21", &health, line, sizeof(line)));
    CHECK(strcmp(line, "aht21=0/0/0/0/0/0/0") == 0);

    health.online = true;
    health.read_ok = 120;
    health.read_fail = 2;
    health.invalid_samples = 1;
    health.recover_attempts = 3;
    CHECK(iot_driver_health_format_line("aht21", &health, line, sizeof(line)));
    CHECK(strcmp(line, "aht21=1/0/0/120/2/1/3") == 0);

    health.online = false;
    health.last_error = IOT_SENSOR_ERR_TIMEOUT;
    health.consecutive_failures = 4;
    CHECK(iot_driver_health_format_line("bmp280", &health, line, sizeof(line)));
    CHECK(strcmp(line, "bmp280=0/4/4/120/2/1/3") == 0);

    CHECK(!iot_driver_health_format_line(NULL, &health, line, sizeof(line)));
    CHECK(!iot_driver_health_format_line("x", NULL, line, sizeof(line)));
    CHECK(!iot_driver_health_format_line("x", &health, NULL, sizeof(line)));
    CHECK(!iot_driver_health_format_line("x", &health, line, 0));

    char small[8] = "xxxxxxx";
    CHECK(!iot_driver_health_format_line("aht21", &health, small,
                                         sizeof(small)));
    CHECK(small[0] == '\0');
}

int main(void)
{
    test_reset_and_error_strings();
    test_sample_metadata();
    test_initialization_and_success();
    test_failure_categories();
    test_recovery_counters();
    test_batch_metadata();
    test_sample_frame_roundtrip();
    test_sample_frame_error_channels();
    test_sample_frame_encode_rejects();
    test_sample_frame_decode_rejects();
    test_sample_frame_timestamp_truncation();
    test_sample_frame_parts();
    test_sample_frame_accumulator();
    test_health_line_format();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }

    printf("iot_sensor_core: all checks passed\n");
    return 0;
}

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

int main(void)
{
    test_reset_and_error_strings();
    test_sample_metadata();
    test_initialization_and_success();
    test_failure_categories();
    test_recovery_counters();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }

    printf("iot_sensor_core: all checks passed\n");
    return 0;
}

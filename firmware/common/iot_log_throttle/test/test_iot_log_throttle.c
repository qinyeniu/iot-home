#include <stdio.h>

#include "iot_log_throttle.h"

static int s_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
            s_failures++;                                                    \
        }                                                                    \
    } while (0)

static void test_first_call_logs(void)
{
    iot_log_throttle_t throttle = {0};

    CHECK(iot_log_throttle_should_log(&throttle, 1000U, 60000U) == true);
    CHECK(iot_log_throttle_take_suppressed(&throttle) == 0U);
}

static void test_interval_suppresses_and_counts(void)
{
    iot_log_throttle_t throttle = {0};

    CHECK(iot_log_throttle_should_log(&throttle, 0U, 1000U) == true);
    CHECK(iot_log_throttle_should_log(&throttle, 200U, 1000U) == false);
    CHECK(iot_log_throttle_should_log(&throttle, 400U, 1000U) == false);
    CHECK(iot_log_throttle_take_suppressed(&throttle) == 2U);
    CHECK(iot_log_throttle_take_suppressed(&throttle) == 0U);
}

static void test_interval_boundary(void)
{
    iot_log_throttle_t throttle = {0};

    CHECK(iot_log_throttle_should_log(&throttle, 0U, 1000U) == true);
    CHECK(iot_log_throttle_should_log(&throttle, 999U, 1000U) == false);
    CHECK(iot_log_throttle_should_log(&throttle, 1000U, 1000U) == true);
    CHECK(iot_log_throttle_take_suppressed(&throttle) == 1U);
}

static void test_zero_interval_always_logs(void)
{
    iot_log_throttle_t throttle = {0};

    CHECK(iot_log_throttle_should_log(&throttle, 5U, 0U) == true);
    CHECK(iot_log_throttle_should_log(&throttle, 5U, 0U) == true);
    CHECK(iot_log_throttle_take_suppressed(&throttle) == 0U);
}

static void test_timer_wraparound(void)
{
    iot_log_throttle_t throttle = {0};

    CHECK(iot_log_throttle_should_log(&throttle, 0xFFFFFF00U, 1000U) == true);
    /* 0x100 - 0xFFFFFF00 = 0x200 = 512 ms < 1000 ms */
    CHECK(iot_log_throttle_should_log(&throttle, 0x00000100U, 1000U) == false);
    /* 0x300 - 0xFFFFFF00 = 0x400 = 1024 ms >= 1000 ms */
    CHECK(iot_log_throttle_should_log(&throttle, 0x00000300U, 1000U) == true);
}

static void test_reset_rearms(void)
{
    iot_log_throttle_t throttle = {0};

    CHECK(iot_log_throttle_should_log(&throttle, 100U, 1000U) == true);
    CHECK(iot_log_throttle_should_log(&throttle, 200U, 1000U) == false);
    iot_log_throttle_reset(&throttle);
    CHECK(iot_log_throttle_take_suppressed(&throttle) == 0U);
    CHECK(iot_log_throttle_should_log(&throttle, 300U, 1000U) == true);
}

static void test_null_is_safe(void)
{
    CHECK(iot_log_throttle_should_log(NULL, 0U, 1000U) == false);
    CHECK(iot_log_throttle_take_suppressed(NULL) == 0U);
    iot_log_throttle_reset(NULL);
}

int main(void)
{
    test_first_call_logs();
    test_interval_suppresses_and_counts();
    test_interval_boundary();
    test_zero_interval_always_logs();
    test_timer_wraparound();
    test_reset_rearms();
    test_null_is_safe();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("all iot_log_throttle tests passed\n");
    return 0;
}

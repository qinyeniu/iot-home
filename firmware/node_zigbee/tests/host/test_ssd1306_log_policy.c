#include <stdint.h>
#include <stdio.h>

#include "ssd1306_internal.h"

static int s_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
            s_failures++;                                                    \
        }                                                                    \
    } while (0)

static void test_first_failure_logs(void)
{
    ssd1306_note_init_success();

    CHECK(ssd1306_init_failure_should_log(1000U) == true);
    CHECK(ssd1306_init_failure_take_suppressed() == 0U);
}

static void test_retries_suppressed_until_interval(void)
{
    ssd1306_note_init_success();

    CHECK(ssd1306_init_failure_should_log(0U) == true);
    for (uint32_t now = 5000U; now < SSD1306_INIT_FAIL_LOG_INTERVAL_MS;
         now += 5000U) {
        CHECK(ssd1306_init_failure_should_log(now) == false);
    }
    CHECK(ssd1306_init_failure_take_suppressed() == 11U);
    CHECK(ssd1306_init_failure_should_log(SSD1306_INIT_FAIL_LOG_INTERVAL_MS) ==
          true);
    CHECK(ssd1306_init_failure_take_suppressed() == 0U);
}

static void test_success_rearms_first_log(void)
{
    ssd1306_note_init_success();

    CHECK(ssd1306_init_failure_should_log(0U) == true);
    CHECK(ssd1306_init_failure_should_log(5000U) == false);
    ssd1306_note_init_success();
    CHECK(ssd1306_init_failure_should_log(10000U) == true);
}

static void test_interval_wraparound(void)
{
    ssd1306_note_init_success();

    uint32_t start = 0xFFFFFF00U;
    uint32_t due = start + SSD1306_INIT_FAIL_LOG_INTERVAL_MS;
    CHECK(ssd1306_init_failure_should_log(start) == true);
    CHECK(ssd1306_init_failure_should_log(due - 1U) == false);
    CHECK(ssd1306_init_failure_should_log(due) == true);
}

int main(void)
{
    test_first_failure_logs();
    test_retries_suppressed_until_interval();
    test_success_rearms_first_log();
    test_interval_wraparound();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("all ssd1306 log policy tests passed\n");
    return 0;
}

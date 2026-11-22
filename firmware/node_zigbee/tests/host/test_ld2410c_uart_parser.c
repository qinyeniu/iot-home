#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fake_hal.h"

/*
 * 直接包含生产实现，测试静态状态机与解析函数，避免复制一份解析逻辑。
 * 该做法只用于主机测试；固件构建仍使用正常的组件依赖。
 */
#include "../../components/sensors/ld2410c_uart.c"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

/*
 * LD2410C 数据手册 V1.00 表 8/表 9/表 11：
 * 23 字节目标基本信息帧，数据区为 0x02 0xAA + 9 字节目标数据 + 0x55 0x00。
 */
static const uint8_t k_golden_frame[LD2410C_UART_FRAME_LEN] = {
    0xF4, 0xF3, 0xF2, 0xF1,   /* 帧头 */
    0x0D, 0x00,               /* 帧内数据长度 13 */
    0x02,                     /* 数据类型：目标基本信息 */
    0xAA,                     /* 数据区头 */
    0x03,                     /* 目标状态：运动 + 静止 */
    0x96, 0x00,               /* 运动距离 150 cm */
    0x3C,                     /* 运动能量 60 */
    0x50, 0x00,               /* 静止距离 80 cm */
    0x2D,                     /* 静止能量 45 */
    0x96, 0x00,               /* 探测距离 150 cm */
    0x55, 0x00,               /* 数据区尾 + 校验 */
    0xF8, 0xF7, 0xF6, 0xF5,   /* 帧尾 */
};

static void reset_parser(void)
{
    memset(&s_parser, 0, sizeof(s_parser));
    s_parser.state = LD2410C_STATE_WAIT_HEAD0;
    s_parser_valid = true;
    s_uart_installed = true;
    s_ring_head = 0;
    s_ring_tail = 0;
}

static int feed(const uint8_t *bytes, size_t len)
{
    int frames = 0;

    for (size_t i = 0; i < len; ++i) {
        if (ld2410c_uart_feed_byte(bytes[i])) {
            ++frames;
        }
    }
    return frames;
}

static void test_datasheet_layout_constants(void)
{
    CHECK(LD2410C_UART_FRAME_BODY_LEN == 15);
    CHECK(LD2410C_UART_FRAME_LEN == 23);
    CHECK(LD2410C_UART_OFF_TARGET_STATE == 8);
    CHECK(LD2410C_UART_OFF_MOVING_DIST == 9);
    CHECK(LD2410C_UART_OFF_MOVING_ENERGY == 11);
    CHECK(LD2410C_UART_OFF_STATIC_DIST == 12);
    CHECK(LD2410C_UART_OFF_STATIC_ENERGY == 14);
    CHECK(LD2410C_UART_OFF_DETECT_DIST == 15);
}

static void test_golden_frame_parses(void)
{
    reset_parser();

    CHECK(feed(k_golden_frame, sizeof(k_golden_frame)) == 1);
    CHECK(s_parser.len == LD2410C_UART_FRAME_LEN);
    CHECK(memcmp(s_parser.buf, k_golden_frame, sizeof(k_golden_frame)) == 0);

    ld2410c_sample_t sample;
    ld2410c_uart_parse_frame(s_parser.buf, &sample);

    CHECK(sample.present);
    CHECK(sample.target_state == 3);
    CHECK(sample.moving_dist_cm == 150);
    CHECK(sample.moving_energy == 60);
    CHECK(sample.static_dist_cm == 80);
    CHECK(sample.static_energy == 45);
    CHECK(sample.detect_dist_cm == 150);
}

static void test_noise_prefix_and_partial_frame(void)
{
    static const uint8_t noise[] = {0x00, 0xF4, 0x7F, 0x55, 0x00};
    reset_parser();

    CHECK(feed(noise, sizeof(noise)) == 0);
    CHECK(feed(k_golden_frame, 10) == 0);
    CHECK(feed(k_golden_frame + 10, sizeof(k_golden_frame) - 10) == 1);
    CHECK(s_parser.len == LD2410C_UART_FRAME_LEN);
}

static void test_bad_tail_resynchronizes(void)
{
    uint8_t broken[LD2410C_UART_FRAME_LEN];

    memcpy(broken, k_golden_frame, sizeof(broken));
    broken[sizeof(broken) - 1] = 0x00;

    reset_parser();
    CHECK(feed(broken, sizeof(broken)) == 0);
    CHECK(feed(k_golden_frame, sizeof(k_golden_frame)) == 1);
    CHECK(s_parser.len == LD2410C_UART_FRAME_LEN);
}

static void test_false_head_does_not_swallow_next_frame(void)
{
    static const uint8_t false_head[] = {0xF4};

    reset_parser();
    CHECK(feed(false_head, sizeof(false_head)) == 0);
    CHECK(feed(k_golden_frame, sizeof(k_golden_frame)) == 1);
    CHECK(s_parser.len == LD2410C_UART_FRAME_LEN);
}

static void test_truncated_tail_head_resynchronizes(void)
{
    uint8_t truncated[LD2410C_UART_FRAME_LEN - 1];

    /* 模拟串口丢字节：上一帧缺最后一个尾字节，下一帧帧头落到 TAIL3。 */
    memcpy(truncated, k_golden_frame, sizeof(truncated));

    reset_parser();
    CHECK(feed(truncated, sizeof(truncated)) == 0);
    CHECK(feed(k_golden_frame, sizeof(k_golden_frame)) == 1);
    CHECK(s_parser.len == LD2410C_UART_FRAME_LEN);
}

static void test_timeout_drops_partial_frame(void)
{
    ld2410c_sample_t sample = {0};

    reset_parser();
    CHECK(feed(k_golden_frame, 10) == 0);
    CHECK(s_parser.len == 10);

    fake_hal_reset_ticks();
    CHECK(ld2410c_uart_read(&sample, 5) == ESP_ERR_TIMEOUT);
    CHECK(s_parser.len == 0);
    CHECK(s_parser.state == LD2410C_STATE_WAIT_HEAD0);

    /* 超时后必须能重新同步到下一帧，而不是把半帧和整帧拼在一起。 */
    CHECK(feed(k_golden_frame, sizeof(k_golden_frame)) == 1);
}

static void test_invalid_header_is_not_a_sample(void)
{
    uint8_t invalid[LD2410C_UART_FRAME_LEN];
    ld2410c_sample_t sample;

    memcpy(invalid, k_golden_frame, sizeof(invalid));
    invalid[0] = 0x00;
    memset(&sample, 0xFF, sizeof(sample));

    ld2410c_uart_parse_frame(invalid, &sample);
    CHECK(!sample.present);
    CHECK(sample.target_state == 0);
    CHECK(sample.moving_dist_cm == 0);
    CHECK(sample.static_dist_cm == 0);
    CHECK(sample.detect_dist_cm == 0);
}

static void test_read_timeout_has_bound(void)
{
    ld2410c_sample_t sample = {0};

    reset_parser();
    fake_hal_reset_ticks();
    CHECK(ld2410c_uart_read(&sample, 5) == ESP_ERR_TIMEOUT);
    CHECK(!sample.present);
}

static void test_invalid_arguments(void)
{
    CHECK(ld2410c_uart_init(-1, LD2410C_UART_RX_PIN_DEFAULT) ==
          ESP_ERR_INVALID_ARG);
    CHECK(ld2410c_uart_read(NULL, 5) == ESP_ERR_INVALID_ARG);
}

int main(void)
{
    test_datasheet_layout_constants();
    test_golden_frame_parses();
    test_noise_prefix_and_partial_frame();
    test_bad_tail_resynchronizes();
    test_false_head_does_not_swallow_next_frame();
    test_truncated_tail_head_resynchronizes();
    test_timeout_drops_partial_frame();
    test_invalid_header_is_not_a_sample();
    test_read_timeout_has_bound();
    test_invalid_arguments();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }

    printf("ld2410c_uart_parser: all checks passed\n");
    return 0;
}

#include <stdio.h>
#include <string.h>

#include "iot_sensor_ld2410c.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static const uint8_t k_basic_frame[23] = {
    0xF4, 0xF3, 0xF2, 0xF1,
    0x0D, 0x00,
    0x02, 0xAA,
    0x03,
    0x96, 0x00,
    0x3C,
    0x50, 0x00,
    0x2D,
    0x96, 0x00,
    0x55, 0x00,
    0xF8, 0xF7, 0xF6, 0xF5,
};

static const uint8_t k_engineering_frame[45] = {
    0xF4, 0xF3, 0xF2, 0xF1,
    0x23, 0x00,
    0x01, 0xAA,
    0x03,
    0x1E, 0x00,
    0x3C,
    0x00, 0x00,
    0x39,
    0x00, 0x00,
    0x08, 0x08, 0x3C, 0x22, 0x05, 0x03, 0x03, 0x04, 0x03, 0x06, 0x05,
    0x00, 0x00, 0x39, 0x10, 0x13, 0x06, 0x06, 0x08, 0x04, 0x03, 0x05,
    0x55, 0x00,
    0xF8, 0xF7, 0xF6, 0xF5,
};

static int feed(iot_ld2410c_parser_t *parser, const uint8_t *data,
                size_t len)
{
    int frames = 0;

    for (size_t i = 0; i < len; ++i) {
        if (iot_ld2410c_parser_feed(parser, data[i])) {
            ++frames;
        }
    }
    return frames;
}

static void test_constants(void)
{
    CHECK(IOT_LD2410C_BODY_LEN_BASIC == 13);
    CHECK(IOT_LD2410C_BODY_LEN_ENGINEERING == 35);
    CHECK(IOT_LD2410C_MAX_FRAME_LEN == 66);
}

static void test_basic_frame(void)
{
    iot_ld2410c_sample_t sample;

    memset(&sample, 0xFF, sizeof(sample));
    CHECK(iot_ld2410c_decode_frame(k_basic_frame, sizeof(k_basic_frame),
                                   &sample) == IOT_SENSOR_OK);
    CHECK(sample.present);
    CHECK(sample.target_state == 3);
    CHECK(sample.moving_dist_cm == 150);
    CHECK(sample.moving_energy == 60);
    CHECK(sample.static_dist_cm == 80);
    CHECK(sample.static_energy == 45);
    CHECK(sample.detect_dist_cm == 150);
    CHECK(!sample.gpio_fallback);
}

static void test_engineering_frame(void)
{
    iot_ld2410c_sample_t sample;

    CHECK(iot_ld2410c_decode_frame(k_engineering_frame,
                                   sizeof(k_engineering_frame),
                                   &sample) == IOT_SENSOR_OK);
    CHECK(sample.present);
    CHECK(sample.target_state == 3);
    CHECK(sample.moving_dist_cm == 30);
    CHECK(sample.moving_energy == 0x3C);
    CHECK(sample.static_dist_cm == 0);
    CHECK(sample.static_energy == 0x39);
    CHECK(sample.detect_dist_cm == 0);
}

static void test_parser_byte_by_byte(void)
{
    iot_ld2410c_parser_t parser;

    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, k_basic_frame, sizeof(k_basic_frame)) == 1);
    CHECK(parser.len == sizeof(k_basic_frame));
    CHECK(parser.frames_ok == 1);
    CHECK(memcmp(parser.buf, k_basic_frame, sizeof(k_basic_frame)) == 0);

    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, k_engineering_frame,
               sizeof(k_engineering_frame)) == 1);
    CHECK(parser.len == sizeof(k_engineering_frame));
}

static void test_noise_and_partial(void)
{
    static const uint8_t noise[] = {0x00, 0xF4, 0x7F, 0x55, 0x00};
    iot_ld2410c_parser_t parser;

    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, noise, sizeof(noise)) == 0);
    CHECK(feed(&parser, k_basic_frame, 10) == 0);
    CHECK(feed(&parser, k_basic_frame + 10,
               sizeof(k_basic_frame) - 10) == 1);
    CHECK(parser.len == sizeof(k_basic_frame));
}

static void test_bad_tail_resync(void)
{
    uint8_t broken[sizeof(k_basic_frame)];
    iot_ld2410c_parser_t parser;

    memcpy(broken, k_basic_frame, sizeof(broken));
    broken[sizeof(broken) - 1] = 0x00;
    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, broken, sizeof(broken)) == 0);
    CHECK(parser.frames_discarded == 1);
    CHECK(feed(&parser, k_basic_frame, sizeof(k_basic_frame)) == 1);
}

static void test_header_and_tail_error_paths(void)
{
    static const uint8_t bad_head1[] = {0xF4, 0xF4};
    static const uint8_t bad_head2[] = {0xF4, 0xF3, 0x00};
    static const uint8_t bad_head3[] = {0xF4, 0xF3, 0xF2, 0x00};
    uint8_t broken[sizeof(k_basic_frame)];
    iot_ld2410c_parser_t parser;

    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, bad_head1, sizeof(bad_head1)) == 0);
    CHECK(feed(&parser, k_basic_frame, sizeof(k_basic_frame)) == 1);

    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, bad_head2, sizeof(bad_head2)) == 0);
    CHECK(feed(&parser, k_basic_frame, sizeof(k_basic_frame)) == 1);

    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, bad_head3, sizeof(bad_head3)) == 0);
    CHECK(feed(&parser, k_basic_frame, sizeof(k_basic_frame)) == 1);

    for (size_t offset = 19; offset <= 21; ++offset) {
        memcpy(broken, k_basic_frame, sizeof(broken));
        broken[offset] = 0x00;
        iot_ld2410c_parser_reset(&parser);
        CHECK(feed(&parser, broken, sizeof(broken)) == 0);
        CHECK(parser.frames_discarded == 1);
        CHECK(feed(&parser, k_basic_frame, sizeof(k_basic_frame)) == 1);
    }
}

static void test_decode_end_tail_errors(void)
{
    uint8_t broken[sizeof(k_basic_frame)];
    iot_ld2410c_sample_t sample;

    for (size_t offset = 19; offset < sizeof(k_basic_frame); ++offset) {
        memcpy(broken, k_basic_frame, sizeof(broken));
        broken[offset] = 0x00;
        CHECK(iot_ld2410c_decode_frame(broken, sizeof(broken), &sample) ==
              IOT_SENSOR_ERR_PROTOCOL);
    }
}

static void test_variable_and_max_body_lengths(void)
{
    uint8_t frame[24];
    uint8_t max_frame[IOT_LD2410C_MAX_FRAME_LEN];
    iot_ld2410c_parser_t parser;
    iot_ld2410c_sample_t sample;

    memcpy(frame, k_basic_frame, 17);
    frame[4] = 14;
    frame[5] = 0;
    frame[17] = 0x00;
    frame[18] = 0x55;
    frame[19] = 0x00;
    frame[20] = 0xF8;
    frame[21] = 0xF7;
    frame[22] = 0xF6;
    frame[23] = 0xF5;
    CHECK(iot_ld2410c_decode_frame(frame, sizeof(frame), &sample) ==
          IOT_SENSOR_OK);
    CHECK(sample.moving_dist_cm == 150);

    memset(max_frame, 0, sizeof(max_frame));
    memcpy(max_frame, k_basic_frame, 17);
    max_frame[4] = IOT_LD2410C_MAX_BODY_LEN;
    max_frame[5] = 0;
    max_frame[60] = 0x55;
    max_frame[61] = 0x00;
    max_frame[62] = 0xF8;
    max_frame[63] = 0xF7;
    max_frame[64] = 0xF6;
    max_frame[65] = 0xF5;
    CHECK(iot_ld2410c_decode_frame(max_frame, sizeof(max_frame), &sample) ==
          IOT_SENSOR_OK);
    CHECK(sample.target_state == 3);

    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, max_frame, sizeof(max_frame)) == 1);
    CHECK(parser.len == sizeof(max_frame));
}

static void test_oversized_length_resync(void)
{
    uint8_t bad[8] = {0xF4, 0xF3, 0xF2, 0xF1, 0x40, 0x00, 0x02, 0xAA};
    iot_ld2410c_parser_t parser;

    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, bad, sizeof(bad)) == 0);
    CHECK(parser.frames_discarded == 1);
    CHECK(feed(&parser, k_basic_frame, sizeof(k_basic_frame)) == 1);
}

static void test_invalid_frames_do_not_touch_output(void)
{
    uint8_t broken[sizeof(k_basic_frame)];
    iot_ld2410c_sample_t sample;
    iot_ld2410c_sample_t sentinel;

    memset(&sentinel, 0x5A, sizeof(sentinel));

    memcpy(broken, k_basic_frame, sizeof(broken));
    broken[0] = 0x00;
    sample = sentinel;
    CHECK(iot_ld2410c_decode_frame(broken, sizeof(broken), &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(memcmp(&sample, &sentinel, sizeof(sample)) == 0);

    for (size_t offset = 1; offset <= 3; ++offset) {
        memcpy(broken, k_basic_frame, sizeof(broken));
        broken[offset] = 0x00;
        sample = sentinel;
        CHECK(iot_ld2410c_decode_frame(broken, sizeof(broken), &sample) ==
              IOT_SENSOR_ERR_PROTOCOL);
        CHECK(memcmp(&sample, &sentinel, sizeof(sample)) == 0);
    }

    memcpy(broken, k_basic_frame, sizeof(broken));
    broken[4] = 0x0B;
    sample = sentinel;
    CHECK(iot_ld2410c_decode_frame(broken, sizeof(broken), &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(memcmp(&sample, &sentinel, sizeof(sample)) == 0);

    memcpy(broken, k_basic_frame, sizeof(broken));
    broken[6] = 0x03;
    sample = sentinel;
    CHECK(iot_ld2410c_decode_frame(broken, sizeof(broken), &sample) ==
          IOT_SENSOR_ERR_UNSUPPORTED);
    CHECK(memcmp(&sample, &sentinel, sizeof(sample)) == 0);

    memcpy(broken, k_basic_frame, sizeof(broken));
    broken[7] = 0x00;
    sample = sentinel;
    CHECK(iot_ld2410c_decode_frame(broken, sizeof(broken), &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(memcmp(&sample, &sentinel, sizeof(sample)) == 0);

    memcpy(broken, k_basic_frame, sizeof(broken));
    broken[17] = 0x00;
    sample = sentinel;
    CHECK(iot_ld2410c_decode_frame(broken, sizeof(broken), &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(memcmp(&sample, &sentinel, sizeof(sample)) == 0);

    memcpy(broken, k_basic_frame, sizeof(broken));
    broken[18] = 0x01;
    sample = sentinel;
    CHECK(iot_ld2410c_decode_frame(broken, sizeof(broken), &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(memcmp(&sample, &sentinel, sizeof(sample)) == 0);

    memcpy(broken, k_basic_frame, sizeof(broken));
    broken[8] = 0x04;
    sample = sentinel;
    CHECK(iot_ld2410c_decode_frame(broken, sizeof(broken), &sample) ==
          IOT_SENSOR_ERR_RANGE);
    CHECK(memcmp(&sample, &sentinel, sizeof(sample)) == 0);

    CHECK(iot_ld2410c_decode_frame(k_basic_frame,
                                   sizeof(k_basic_frame) - 1,
                                   &sample) == IOT_SENSOR_ERR_PROTOCOL);
    CHECK(iot_ld2410c_decode_frame(NULL, sizeof(k_basic_frame), &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_ld2410c_decode_frame(k_basic_frame, sizeof(k_basic_frame),
                                   NULL) == IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_parser_overflow_is_bounded(void)
{
    iot_ld2410c_parser_t parser;
    uint8_t noise[128];

    memset(noise, 0xA5, sizeof(noise));
    iot_ld2410c_parser_reset(&parser);
    CHECK(feed(&parser, noise, sizeof(noise)) == 0);
    CHECK(parser.len <= sizeof(parser.buf));
    CHECK(parser.frames_ok == 0);
}

static void test_parser_null_safety(void)
{
    CHECK(!iot_ld2410c_parser_feed(NULL, 0xF4));
    iot_ld2410c_parser_reset(NULL);
}

int main(void)
{
    test_constants();
    test_basic_frame();
    test_engineering_frame();
    test_parser_byte_by_byte();
    test_noise_and_partial();
    test_bad_tail_resync();
    test_header_and_tail_error_paths();
    test_decode_end_tail_errors();
    test_variable_and_max_body_lengths();
    test_oversized_length_resync();
    test_invalid_frames_do_not_touch_output();
    test_parser_overflow_is_bounded();
    test_parser_null_safety();

    if (s_failures != 0) {
        printf("%d check(s) failed\n", s_failures);
        return 1;
    }
    printf("iot_sensor_ld2410c: all checks passed\n");
    return 0;
}

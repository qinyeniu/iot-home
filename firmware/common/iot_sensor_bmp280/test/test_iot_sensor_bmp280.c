#include <math.h>
#include <stdio.h>
#include <string.h>

#include "iot_sensor_bmp280.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

static bool near(float actual, float expected, float tolerance)
{
    return fabsf(actual - expected) <= tolerance;
}

static void put_u16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & 0xFFU);
    out[1] = (uint8_t)(value >> 8);
}

static void load_datasheet_calibration(uint8_t raw[IOT_BMP280_CALIBRATION_SIZE])
{
    put_u16(&raw[0], 27504U);
    put_u16(&raw[2], (uint16_t)26435);
    put_u16(&raw[4], (uint16_t)-1000);
    put_u16(&raw[6], 36477U);
    put_u16(&raw[8], (uint16_t)-10685);
    put_u16(&raw[10], 3024U);
    put_u16(&raw[12], 2855U);
    put_u16(&raw[14], 140U);
    put_u16(&raw[16], (uint16_t)-7);
    put_u16(&raw[18], 15500U);
    put_u16(&raw[20], (uint16_t)-14600);
    put_u16(&raw[22], 6000U);
}

static void encode_measurement(int32_t adc_pressure, int32_t adc_temperature,
                               uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE])
{
    raw[0] = (uint8_t)((adc_pressure >> 12) & 0xFF);
    raw[1] = (uint8_t)((adc_pressure >> 4) & 0xFF);
    raw[2] = (uint8_t)((adc_pressure & 0x0F) << 4);
    raw[3] = (uint8_t)((adc_temperature >> 12) & 0xFF);
    raw[4] = (uint8_t)((adc_temperature >> 4) & 0xFF);
    raw[5] = (uint8_t)((adc_temperature & 0x0F) << 4);
}

static iot_bmp280_calibration_t datasheet_calibration(void)
{
    uint8_t raw[IOT_BMP280_CALIBRATION_SIZE];
    iot_bmp280_calibration_t calibration;

    load_datasheet_calibration(raw);
    CHECK(iot_bmp280_decode_calibration(raw, &calibration) == IOT_SENSOR_OK);
    return calibration;
}

static void test_chip_id_accepts_expected_value(void)
{
    CHECK(iot_bmp280_validate_chip_id(IOT_BMP280_CHIP_ID) == IOT_SENSOR_OK);
}

static void test_chip_id_rejects_zero(void)
{
    CHECK(iot_bmp280_validate_chip_id(0x00U) == IOT_SENSOR_ERR_CHIP_ID);
}

static void test_chip_id_rejects_bme280_like_value(void)
{
    CHECK(iot_bmp280_validate_chip_id(0x60U) == IOT_SENSOR_ERR_CHIP_ID);
}

static void test_decode_calibration_fields(void)
{
    uint8_t raw[IOT_BMP280_CALIBRATION_SIZE];
    iot_bmp280_calibration_t calibration;

    memset(&calibration, 0, sizeof(calibration));
    load_datasheet_calibration(raw);
    CHECK(iot_bmp280_decode_calibration(raw, &calibration) == IOT_SENSOR_OK);
    CHECK(calibration.dig_t1 == 27504U);
    CHECK(calibration.dig_t2 == 26435);
    CHECK(calibration.dig_t3 == -1000);
    CHECK(calibration.dig_p1 == 36477U);
    CHECK(calibration.dig_p2 == -10685);
    CHECK(calibration.dig_p3 == 3024);
    CHECK(calibration.dig_p4 == 2855);
    CHECK(calibration.dig_p5 == 140);
    CHECK(calibration.dig_p6 == -7);
    CHECK(calibration.dig_p7 == 15500);
    CHECK(calibration.dig_p8 == -14600);
    CHECK(calibration.dig_p9 == 6000);
}

static void test_decode_calibration_rejects_null(void)
{
    uint8_t raw[IOT_BMP280_CALIBRATION_SIZE];
    iot_bmp280_calibration_t calibration;

    load_datasheet_calibration(raw);
    CHECK(iot_bmp280_decode_calibration(NULL, &calibration) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_decode_calibration(raw, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_decode_calibration(NULL, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_decode_calibration_rejects_zero_t1(void)
{
    uint8_t raw[IOT_BMP280_CALIBRATION_SIZE];
    iot_bmp280_calibration_t calibration;

    load_datasheet_calibration(raw);
    put_u16(&raw[0], 0U);
    memset(&calibration, 0xAA, sizeof(calibration));
    CHECK(iot_bmp280_decode_calibration(raw, &calibration) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(calibration.dig_t1 == 0xAAAAU);
}

static void test_decode_calibration_rejects_zero_p1(void)
{
    uint8_t raw[IOT_BMP280_CALIBRATION_SIZE];
    iot_bmp280_calibration_t calibration;

    load_datasheet_calibration(raw);
    put_u16(&raw[6], 0U);
    memset(&calibration, 0xAA, sizeof(calibration));
    CHECK(iot_bmp280_decode_calibration(raw, &calibration) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(calibration.dig_p1 == 0xAAAAU);
}

static void test_decode_calibration_rejects_erased_block(void)
{
    uint8_t raw[IOT_BMP280_CALIBRATION_SIZE];
    iot_bmp280_calibration_t calibration;

    memset(raw, 0xFF, sizeof(raw));
    memset(&calibration, 0xAA, sizeof(calibration));
    CHECK(iot_bmp280_decode_calibration(raw, &calibration) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(calibration.dig_t1 == 0xAAAAU);
}

static void test_decode_measurement_datasheet_vector(void)
{
    uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE];
    int32_t adc_pressure = -1;
    int32_t adc_temperature = -1;

    encode_measurement(415148, 519888, raw);
    CHECK(iot_bmp280_decode_measurement(raw, &adc_pressure,
                                        &adc_temperature) == IOT_SENSOR_OK);
    CHECK(adc_pressure == 415148);
    CHECK(adc_temperature == 519888);
}

static void test_decode_measurement_rejects_null(void)
{
    uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE] = {0};
    int32_t value = 0;

    CHECK(iot_bmp280_decode_measurement(NULL, &value, &value) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_decode_measurement(raw, NULL, &value) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_decode_measurement(raw, &value, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_decode_measurement_rejects_pressure_sentinel(void)
{
    uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE];
    int32_t adc_pressure = -1;
    int32_t adc_temperature = -1;

    encode_measurement(0xFFFFF, 519888, raw);
    CHECK(iot_bmp280_decode_measurement(raw, &adc_pressure,
                                        &adc_temperature) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(adc_pressure == -1);
    CHECK(adc_temperature == -1);
}

static void test_decode_measurement_rejects_temperature_sentinel(void)
{
    uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE];
    int32_t adc_pressure = -1;
    int32_t adc_temperature = -1;

    encode_measurement(415148, 0x80000, raw);
    CHECK(iot_bmp280_decode_measurement(raw, &adc_pressure,
                                        &adc_temperature) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(adc_pressure == -1);
    CHECK(adc_temperature == -1);
}

static void test_compensate_datasheet_vector(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample;

    CHECK(iot_bmp280_compensate(&calibration, 415148, 519888, &sample) ==
          IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, 25.08f, 0.005f));
    CHECK(near(sample.pressure_pa, 100653.25f, 0.5f));
}

static void test_compensate_negative_temperature(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample;

    CHECK(iot_bmp280_compensate(&calibration, 415148, 400000, &sample) ==
          IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, -12.64f, 0.005f));
    CHECK(near(sample.pressure_pa, 94916.30f, 0.5f));
}

static void test_compensate_rejects_null(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample;

    CHECK(iot_bmp280_compensate(NULL, 415148, 519888, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_compensate(&calibration, 415148, 519888, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

static void test_compensate_rejects_temperature_out_of_range(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    CHECK(iot_bmp280_compensate(&calibration, 415148, 0, &sample) ==
          IOT_SENSOR_ERR_RANGE);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_compensate_rejects_pressure_too_high(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    CHECK(iot_bmp280_compensate(&calibration, 0, 519888, &sample) ==
          IOT_SENSOR_ERR_RANGE);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_compensate_rejects_pressure_too_low(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    CHECK(iot_bmp280_compensate(&calibration, 900000, 519888, &sample) ==
          IOT_SENSOR_ERR_RANGE);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_compensate_rejects_zero_p1_defensively(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    calibration.dig_p1 = 0U;
    CHECK(iot_bmp280_compensate(&calibration, 415148, 519888, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_compensate_rejects_zero_t1_defensively(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    calibration.dig_t1 = 0U;
    CHECK(iot_bmp280_compensate(&calibration, 415148, 519888, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_compensate_rejects_pressure_sentinel(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    CHECK(iot_bmp280_compensate(&calibration, 0xFFFFF, 519888, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_compensate_rejects_temperature_sentinel(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    CHECK(iot_bmp280_compensate(&calibration, 415148, 0x80000, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_compensate_rejects_negative_adc_values(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    CHECK(iot_bmp280_compensate(&calibration, -1, 519888, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(iot_bmp280_compensate(&calibration, 415148, -1, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_compensate_rejects_adc_above_maximum(void)
{
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    CHECK(iot_bmp280_compensate(&calibration, 0x100000, 519888, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(iot_bmp280_compensate(&calibration, 415148, 0x100000, &sample) ==
          IOT_SENSOR_ERR_PROTOCOL);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_decode_frame_datasheet_vector(void)
{
    uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE];
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample;

    encode_measurement(415148, 519888, raw);
    CHECK(iot_bmp280_decode_frame(raw, &calibration, &sample) == IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, 25.08f, 0.005f));
    CHECK(near(sample.pressure_pa, 100653.25f, 0.5f));
}

static void test_decode_frame_accepts_positive_temperature_above_half_scale(void)
{
    uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE];
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    /* 现场帧 50 0e 00 82 07 00：温度 ADC=0x82070，高于 0x7FFFF 但仍在
     * 20 位量程内，对应约 29.06 C，不能被协议检查拒绝。 */
    encode_measurement(415148, 0x82070, raw);
    CHECK(iot_bmp280_decode_frame(raw, &calibration, &sample) ==
          IOT_SENSOR_OK);
    CHECK(near(sample.temperature_c, 29.06f, 0.05f));
    CHECK(near(sample.pressure_pa, 101266.43f, 0.5f));
}

static void test_decode_frame_propagates_sentinel(void)
{
    uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE];
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample = {123.0f, 456.0f};

    encode_measurement(0xFFFFF, 519888, raw);
    CHECK(iot_bmp280_decode_frame(raw, &calibration, &sample) ==
          IOT_SENSOR_ERR_NOT_READY);
    CHECK(sample.temperature_c == 123.0f);
    CHECK(sample.pressure_pa == 456.0f);
}

static void test_decode_frame_rejects_null(void)
{
    uint8_t raw[IOT_BMP280_MEASUREMENT_SIZE] = {0};
    iot_bmp280_calibration_t calibration = datasheet_calibration();
    iot_bmp280_sample_t sample;

    CHECK(iot_bmp280_decode_frame(NULL, &calibration, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_decode_frame(raw, NULL, &sample) ==
          IOT_SENSOR_ERR_INVALID_ARG);
    CHECK(iot_bmp280_decode_frame(raw, &calibration, NULL) ==
          IOT_SENSOR_ERR_INVALID_ARG);
}

int main(void)
{
    test_chip_id_accepts_expected_value();
    test_chip_id_rejects_zero();
    test_chip_id_rejects_bme280_like_value();
    test_decode_calibration_fields();
    test_decode_calibration_rejects_null();
    test_decode_calibration_rejects_zero_t1();
    test_decode_calibration_rejects_zero_p1();
    test_decode_calibration_rejects_erased_block();
    test_decode_measurement_datasheet_vector();
    test_decode_measurement_rejects_null();
    test_decode_measurement_rejects_pressure_sentinel();
    test_decode_measurement_rejects_temperature_sentinel();
    test_compensate_datasheet_vector();
    test_compensate_negative_temperature();
    test_compensate_rejects_null();
    test_compensate_rejects_temperature_out_of_range();
    test_compensate_rejects_pressure_too_high();
    test_compensate_rejects_pressure_too_low();
    test_compensate_rejects_zero_p1_defensively();
    test_compensate_rejects_zero_t1_defensively();
    test_compensate_rejects_pressure_sentinel();
    test_compensate_rejects_temperature_sentinel();
    test_compensate_rejects_negative_adc_values();
    test_compensate_rejects_adc_above_maximum();
    test_decode_frame_datasheet_vector();
    test_decode_frame_accepts_positive_temperature_above_half_scale();
    test_decode_frame_propagates_sentinel();
    test_decode_frame_rejects_null();

    if (s_failures != 0) {
        printf("%d BMP280 checks failed\n", s_failures);
        return 1;
    }
    printf("all BMP280 checks passed\n");
    return 0;
}

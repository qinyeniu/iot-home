#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_err.h"
#include "iot_actuator_core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_SERVO_PULSE_MIN_US_DEFAULT   500U
#define IOT_SERVO_PULSE_MAX_US_DEFAULT   2500U
#define IOT_SERVO_PULSE_SAFE_US_DEFAULT  1500U
#define IOT_SERVO_FREQ_HZ_DEFAULT        50U
#define IOT_SERVO_DUTY_RES_DEFAULT       LEDC_TIMER_14_BIT

typedef struct {
    gpio_num_t gpio;
    ledc_mode_t speed_mode;
    ledc_timer_t timer;
    ledc_channel_t channel;
    uint16_t min_pulse_us;  /* 0 表示使用 500 us */
    uint16_t max_pulse_us;  /* 0 表示使用 2500 us */
    uint16_t safe_pulse_us; /* 0 表示使用 1500 us */
    uint32_t freq_hz;       /* 0 表示使用 50 Hz */
    ledc_timer_bit_t duty_resolution; /* 0 表示 14 bit */
} iot_servo_config_t;

typedef struct {
    uint16_t commanded_pulse_us;
    uint16_t applied_pulse_us;
    uint16_t safe_pulse_us;
    uint32_t duty;
    bool accepted;
    bool confirmed;
    bool confirmation_supported;
    uint32_t move_count;
    uint32_t sequence;
    uint64_t last_change_us;
} iot_servo_state_t;

typedef struct iot_servo_device *iot_servo_handle_t;

uint16_t iot_servo_clamp_pulse_us(uint16_t pulse_us, uint16_t min_pulse_us,
                                  uint16_t max_pulse_us);
uint32_t iot_servo_pulse_to_duty(uint16_t pulse_us, uint32_t max_duty,
                                 uint32_t period_us);

esp_err_t iot_servo_init(const iot_servo_config_t *config,
                         iot_servo_handle_t *out);
esp_err_t iot_servo_set_pulse_us(iot_servo_handle_t handle,
                                 uint16_t pulse_us);
esp_err_t iot_servo_get_state(iot_servo_handle_t handle,
                              iot_servo_state_t *out);
esp_err_t iot_servo_get_health(iot_servo_handle_t handle,
                               iot_actuator_health_t *out);
esp_err_t iot_servo_deinit(iot_servo_handle_t handle);

#ifdef __cplusplus
}
#endif

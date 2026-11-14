#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_I2C_BUS_DEFAULT_TIMEOUT_MS 100
#define IOT_I2C_BUS_MAX_TIMEOUT_MS     1000
#define IOT_I2C_BUS_MIN_SCL_HZ          10000U
#define IOT_I2C_BUS_MAX_SCL_HZ          400000U
#define IOT_I2C_BUS_GLITCH_IGNORE_CNT   7U
#define IOT_I2C_BUS_MAX_RETRIES         5U

typedef struct {
    int port;
    int sda_gpio;
    int scl_gpio;
    uint32_t scl_speed_hz;
    uint8_t max_retries;
    bool enable_internal_pullup;
} iot_i2c_bus_config_t;

typedef struct {
    uint32_t init_ok;
    uint32_t init_fail;
    uint32_t deinit_ok;
    uint32_t deinit_fail;
    uint32_t probe_count;
    uint32_t probe_ok;
    uint32_t probe_nack;
    uint32_t probe_timeout;
    uint32_t probe_error;
    uint32_t write_count;
    uint32_t write_ok;
    uint32_t write_fail;
    uint32_t read_count;
    uint32_t read_ok;
    uint32_t read_fail;
    uint32_t read_retries;
    uint32_t write_read_count;
    uint32_t write_read_ok;
    uint32_t write_read_fail;
    uint32_t write_read_retries;
    uint32_t retries;
    uint32_t timeouts;
} iot_i2c_bus_stats_t;

typedef struct {
    bool initialized;
    bool bus_ready;
    esp_err_t last_error;
    iot_i2c_bus_stats_t stats;
} iot_i2c_bus_health_t;

typedef struct {
    i2c_master_bus_handle_t handle;
    iot_i2c_bus_config_t config;
    iot_i2c_bus_stats_t stats;
    esp_err_t last_error;
    bool initialized;
} iot_i2c_bus_t;

/*
 * 初始化总线。调用者必须先把 bus 清零；初始化失败时 bus 保持未初始化，
 * 不会发布部分可用的句柄。
 */
esp_err_t iot_i2c_bus_init(iot_i2c_bus_t *bus,
                           const iot_i2c_bus_config_t *config);

/*
 * 探测 7 位地址。timeout_ms 为 0 时使用默认值；NACK 返回
 * ESP_ERR_NOT_FOUND，总线超时返回 ESP_ERR_TIMEOUT，两者分别统计。
 */
esp_err_t iot_i2c_bus_probe(iot_i2c_bus_t *bus, uint8_t address,
                            int timeout_ms);

/*
 * 写操作只执行一次。I2C 写命令可能触发测量或状态切换，超时后重发可能造成
 * 重复动作，因此这里不做自动重试。
 */
esp_err_t iot_i2c_bus_write(iot_i2c_bus_t *bus,
                            i2c_master_dev_handle_t dev,
                            const uint8_t *data, size_t len, int timeout_ms);

/* 读操作仅对 ESP_ERR_TIMEOUT 做有界重试，次数来自 config.max_retries。 */
esp_err_t iot_i2c_bus_read(iot_i2c_bus_t *bus,
                           i2c_master_dev_handle_t dev,
                           uint8_t *data, size_t len, int timeout_ms);

/*
 * 写寄存器地址后读取数据。重试只针对超时，写入阶段必须保持幂等；
 * 非幂等命令请使用 iot_i2c_bus_write()。
 */
esp_err_t iot_i2c_bus_write_read(iot_i2c_bus_t *bus,
                                 i2c_master_dev_handle_t dev,
                                 const uint8_t *write_data,
                                 size_t write_len, uint8_t *read_data,
                                 size_t read_len, int timeout_ms);

/* 释放总线。未初始化时返回 ESP_OK；删除失败时保留句柄供重试。 */
esp_err_t iot_i2c_bus_deinit(iot_i2c_bus_t *bus);

esp_err_t iot_i2c_bus_get_health(const iot_i2c_bus_t *bus,
                                 iot_i2c_bus_health_t *health);

#ifdef __cplusplus
}
#endif

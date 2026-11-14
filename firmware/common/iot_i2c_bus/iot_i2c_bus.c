#include "iot_i2c_bus.h"

#include <string.h>

static bool iot_i2c_bus_config_valid(const iot_i2c_bus_config_t *config)
{
    if (config->port < -1) {
        return false;
    }
    if (config->sda_gpio < 0 || config->scl_gpio < 0 ||
        config->sda_gpio == config->scl_gpio) {
        return false;
    }
    if (config->scl_speed_hz < IOT_I2C_BUS_MIN_SCL_HZ ||
        config->scl_speed_hz > IOT_I2C_BUS_MAX_SCL_HZ) {
        return false;
    }
    if (config->max_retries > IOT_I2C_BUS_MAX_RETRIES) {
        return false;
    }
    return true;
}

static bool iot_i2c_bus_ready(const iot_i2c_bus_t *bus)
{
    return bus->initialized && bus->handle != NULL;
}

static esp_err_t iot_i2c_bus_lock_internal(iot_i2c_bus_t *bus)
{
    return iot_i2c_bus_lock(bus, IOT_I2C_BUS_DEFAULT_LOCK_TIMEOUT_MS);
}

static void iot_i2c_bus_unlock_internal(iot_i2c_bus_t *bus)
{
    (void)iot_i2c_bus_unlock(bus);
}

static void iot_i2c_bus_fill_hal_config(
    const iot_i2c_bus_config_t *config,
    i2c_master_bus_config_t *hal_config)
{
    memset(hal_config, 0, sizeof(*hal_config));
    hal_config->i2c_port = (i2c_port_num_t)config->port;
    hal_config->sda_io_num = (gpio_num_t)config->sda_gpio;
    hal_config->scl_io_num = (gpio_num_t)config->scl_gpio;
    hal_config->clk_source = I2C_CLK_SRC_DEFAULT;
    hal_config->glitch_ignore_cnt = IOT_I2C_BUS_GLITCH_IGNORE_CNT;
    hal_config->intr_priority = 0;
    hal_config->trans_queue_depth = 0;
    hal_config->flags.enable_internal_pullup =
        config->enable_internal_pullup ? 1U : 0U;
    hal_config->flags.allow_pd = 0;
}

static int iot_i2c_bus_find_device(const iot_i2c_bus_t *bus,
                                   i2c_master_dev_handle_t device)
{
    uint8_t i;

    for (i = 0U; i < bus->device_count; ++i) {
        if (bus->devices[i] == device) {
            return (int)i;
        }
    }
    return -1;
}

static esp_err_t iot_i2c_bus_io_validate(iot_i2c_bus_t *bus,
                                         i2c_master_dev_handle_t dev,
                                         int timeout_ms,
                                         int *effective_timeout)
{
    if (bus == NULL || dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!iot_i2c_bus_ready(bus)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (timeout_ms < 0 || timeout_ms > IOT_I2C_BUS_MAX_TIMEOUT_MS) {
        return ESP_ERR_INVALID_ARG;
    }

    *effective_timeout = timeout_ms == 0
                             ? IOT_I2C_BUS_DEFAULT_TIMEOUT_MS
                             : timeout_ms;
    return ESP_OK;
}

esp_err_t iot_i2c_bus_init(iot_i2c_bus_t *bus,
                           const iot_i2c_bus_config_t *config)
{
    i2c_master_bus_config_t hal_config = {0};
    i2c_master_bus_handle_t handle = NULL;
    SemaphoreHandle_t lock;
    esp_err_t err;

    if (bus == NULL || config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (bus->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    memset(bus, 0, sizeof(*bus));
    bus->config = *config;
    if (!iot_i2c_bus_config_valid(config)) {
        ++bus->stats.init_fail;
        bus->last_error = ESP_ERR_INVALID_ARG;
        return ESP_ERR_INVALID_ARG;
    }

    lock = xSemaphoreCreateRecursiveMutex();
    if (lock == NULL) {
        ++bus->stats.init_fail;
        bus->last_error = ESP_ERR_NO_MEM;
        return ESP_ERR_NO_MEM;
    }

    iot_i2c_bus_fill_hal_config(config, &hal_config);

    err = i2c_new_master_bus(&hal_config, &handle);
    if (err == ESP_OK && handle == NULL) {
        err = ESP_FAIL;
    }
    if (err != ESP_OK) {
        vSemaphoreDelete(lock);
        ++bus->stats.init_fail;
        bus->last_error = err;
        return err;
    }

    bus->handle = handle;
    bus->lock = lock;
    bus->owns_handle = true;
    bus->initialized = true;
    ++bus->stats.init_ok;
    bus->last_error = ESP_OK;
    return ESP_OK;
}

esp_err_t iot_i2c_bus_attach(iot_i2c_bus_t *bus,
                             i2c_master_bus_handle_t handle,
                             const iot_i2c_bus_config_t *config)
{
    SemaphoreHandle_t lock;

    if (bus == NULL || handle == NULL || config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (bus->initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    memset(bus, 0, sizeof(*bus));
    bus->config = *config;
    if (!iot_i2c_bus_config_valid(config)) {
        ++bus->stats.init_fail;
        bus->last_error = ESP_ERR_INVALID_ARG;
        return ESP_ERR_INVALID_ARG;
    }

    lock = xSemaphoreCreateRecursiveMutex();
    if (lock == NULL) {
        ++bus->stats.init_fail;
        bus->last_error = ESP_ERR_NO_MEM;
        return ESP_ERR_NO_MEM;
    }

    bus->handle = handle;
    bus->lock = lock;
    bus->owns_handle = false;
    bus->initialized = true;
    ++bus->stats.init_ok;
    bus->last_error = ESP_OK;
    return ESP_OK;
}

esp_err_t iot_i2c_bus_probe(iot_i2c_bus_t *bus, uint8_t address,
                            int timeout_ms)
{
    esp_err_t err;

    if (bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!iot_i2c_bus_ready(bus)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (address > 0x7FU) {
        return ESP_ERR_INVALID_ARG;
    }
    if (timeout_ms < 0 || timeout_ms > IOT_I2C_BUS_MAX_TIMEOUT_MS) {
        return ESP_ERR_INVALID_ARG;
    }
    if (timeout_ms == 0) {
        timeout_ms = IOT_I2C_BUS_DEFAULT_TIMEOUT_MS;
    }

    err = iot_i2c_bus_lock_internal(bus);
    if (err != ESP_OK) {
        return err;
    }

    ++bus->stats.probe_count;
    err = i2c_master_probe(bus->handle, address, timeout_ms);
    if (err == ESP_OK) {
        ++bus->stats.probe_ok;
    } else if (err == ESP_ERR_NOT_FOUND) {
        ++bus->stats.probe_nack;
    } else if (err == ESP_ERR_TIMEOUT) {
        ++bus->stats.probe_timeout;
    } else {
        ++bus->stats.probe_error;
    }
    bus->last_error = err;
    iot_i2c_bus_unlock_internal(bus);
    return err;
}

esp_err_t iot_i2c_bus_write(iot_i2c_bus_t *bus,
                            i2c_master_dev_handle_t dev,
                            const uint8_t *data, size_t len, int timeout_ms)
{
    int effective_timeout;
    esp_err_t err;

    err = iot_i2c_bus_io_validate(bus, dev, timeout_ms, &effective_timeout);
    if (err != ESP_OK) {
        return err;
    }
    if (data == NULL || len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    err = iot_i2c_bus_lock_internal(bus);
    if (err != ESP_OK) {
        return err;
    }

    ++bus->stats.write_count;
    err = i2c_master_transmit(dev, data, len, effective_timeout);
    if (err == ESP_OK) {
        ++bus->stats.write_ok;
    } else {
        ++bus->stats.write_fail;
    }
    if (err == ESP_ERR_TIMEOUT) {
        ++bus->stats.timeouts;
    }
    bus->last_error = err;
    iot_i2c_bus_unlock_internal(bus);
    return err;
}

esp_err_t iot_i2c_bus_read(iot_i2c_bus_t *bus,
                           i2c_master_dev_handle_t dev,
                           uint8_t *data, size_t len, int timeout_ms)
{
    int effective_timeout;
    uint32_t retries = 0U;
    esp_err_t err;

    err = iot_i2c_bus_io_validate(bus, dev, timeout_ms, &effective_timeout);
    if (err != ESP_OK) {
        return err;
    }
    if (data == NULL || len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    err = iot_i2c_bus_lock_internal(bus);
    if (err != ESP_OK) {
        return err;
    }

    ++bus->stats.read_count;
    for (;;) {
        err = i2c_master_receive(dev, data, len, effective_timeout);
        if (err == ESP_ERR_TIMEOUT) {
            ++bus->stats.timeouts;
        }
        if (err != ESP_ERR_TIMEOUT || retries >= bus->config.max_retries) {
            break;
        }
        ++retries;
        ++bus->stats.read_retries;
        ++bus->stats.retries;
    }

    if (err == ESP_OK) {
        ++bus->stats.read_ok;
    } else {
        ++bus->stats.read_fail;
    }
    bus->last_error = err;
    iot_i2c_bus_unlock_internal(bus);
    return err;
}

esp_err_t iot_i2c_bus_write_read(iot_i2c_bus_t *bus,
                                 i2c_master_dev_handle_t dev,
                                 const uint8_t *write_data,
                                 size_t write_len, uint8_t *read_data,
                                 size_t read_len, int timeout_ms)
{
    int effective_timeout;
    uint32_t retries = 0U;
    esp_err_t err;

    err = iot_i2c_bus_io_validate(bus, dev, timeout_ms, &effective_timeout);
    if (err != ESP_OK) {
        return err;
    }
    if (write_data == NULL || write_len == 0U ||
        read_data == NULL || read_len == 0U) {
        return ESP_ERR_INVALID_ARG;
    }

    err = iot_i2c_bus_lock_internal(bus);
    if (err != ESP_OK) {
        return err;
    }

    ++bus->stats.write_read_count;
    for (;;) {
        err = i2c_master_transmit_receive(dev, write_data, write_len,
                                          read_data, read_len,
                                          effective_timeout);
        if (err == ESP_ERR_TIMEOUT) {
            ++bus->stats.timeouts;
        }
        if (err != ESP_ERR_TIMEOUT || retries >= bus->config.max_retries) {
            break;
        }
        ++retries;
        ++bus->stats.write_read_retries;
        ++bus->stats.retries;
    }

    if (err == ESP_OK) {
        ++bus->stats.write_read_ok;
    } else {
        ++bus->stats.write_read_fail;
    }
    bus->last_error = err;
    iot_i2c_bus_unlock_internal(bus);
    return err;
}

esp_err_t iot_i2c_bus_add_device(iot_i2c_bus_t *bus,
                                 const i2c_device_config_t *config,
                                 i2c_master_dev_handle_t *device)
{
    i2c_master_dev_handle_t handle = NULL;
    esp_err_t err;

    if (bus == NULL || config == NULL || device == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *device = NULL;
    if (!iot_i2c_bus_ready(bus)) {
        return ESP_ERR_INVALID_STATE;
    }

    err = iot_i2c_bus_lock_internal(bus);
    if (err != ESP_OK) {
        return err;
    }

    if (config->dev_addr_length != I2C_ADDR_BIT_LEN_7 ||
        config->device_address > 0x7FU ||
        config->scl_speed_hz < IOT_I2C_BUS_MIN_SCL_HZ ||
        config->scl_speed_hz > IOT_I2C_BUS_MAX_SCL_HZ) {
        ++bus->stats.device_add_fail;
        bus->last_error = ESP_ERR_INVALID_ARG;
        iot_i2c_bus_unlock_internal(bus);
        return ESP_ERR_INVALID_ARG;
    }
    if (bus->device_count >= IOT_I2C_BUS_MAX_DEVICES) {
        ++bus->stats.device_add_fail;
        bus->last_error = ESP_ERR_NO_MEM;
        iot_i2c_bus_unlock_internal(bus);
        return ESP_ERR_NO_MEM;
    }

    err = i2c_master_bus_add_device(bus->handle, config, &handle);
    if (err == ESP_OK && handle == NULL) {
        err = ESP_FAIL;
    }
    if (err != ESP_OK) {
        ++bus->stats.device_add_fail;
        bus->last_error = err;
        iot_i2c_bus_unlock_internal(bus);
        return err;
    }

    bus->devices[bus->device_count] = handle;
    ++bus->device_count;
    *device = handle;
    ++bus->stats.device_add_ok;
    bus->last_error = ESP_OK;
    iot_i2c_bus_unlock_internal(bus);
    return ESP_OK;
}

esp_err_t iot_i2c_bus_remove_device(iot_i2c_bus_t *bus,
                                    i2c_master_dev_handle_t device)
{
    int index;
    uint8_t i;
    esp_err_t err;

    if (bus == NULL || device == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!iot_i2c_bus_ready(bus)) {
        return ESP_ERR_INVALID_STATE;
    }

    err = iot_i2c_bus_lock_internal(bus);
    if (err != ESP_OK) {
        return err;
    }

    index = iot_i2c_bus_find_device(bus, device);
    if (index < 0) {
        ++bus->stats.device_remove_fail;
        bus->last_error = ESP_ERR_NOT_FOUND;
        iot_i2c_bus_unlock_internal(bus);
        return ESP_ERR_NOT_FOUND;
    }

    err = i2c_master_bus_rm_device(device);
    if (err != ESP_OK) {
        ++bus->stats.device_remove_fail;
        bus->last_error = err;
        iot_i2c_bus_unlock_internal(bus);
        return err;
    }

    for (i = (uint8_t)index; (uint8_t)(i + 1U) < bus->device_count; ++i) {
        bus->devices[i] = bus->devices[i + 1U];
    }
    --bus->device_count;
    bus->devices[bus->device_count] = NULL;
    ++bus->stats.device_remove_ok;
    bus->last_error = ESP_OK;
    iot_i2c_bus_unlock_internal(bus);
    return ESP_OK;
}

esp_err_t iot_i2c_bus_reset(iot_i2c_bus_t *bus)
{
    esp_err_t err;

    if (bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!iot_i2c_bus_ready(bus)) {
        return ESP_ERR_INVALID_STATE;
    }

    err = iot_i2c_bus_lock_internal(bus);
    if (err != ESP_OK) {
        return err;
    }

    err = i2c_master_bus_reset(bus->handle);
    if (err == ESP_OK) {
        ++bus->stats.reset_ok;
    } else {
        ++bus->stats.reset_fail;
    }
    bus->last_error = err;
    iot_i2c_bus_unlock_internal(bus);
    return err;
}

esp_err_t iot_i2c_bus_rebuild(iot_i2c_bus_t *bus)
{
    i2c_master_bus_config_t hal_config;
    i2c_master_bus_handle_t handle = NULL;
    esp_err_t err;

    if (bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!iot_i2c_bus_ready(bus)) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!bus->owns_handle) {
        ++bus->stats.rebuild_fail;
        bus->last_error = ESP_ERR_NOT_SUPPORTED;
        return ESP_ERR_NOT_SUPPORTED;
    }

    err = iot_i2c_bus_lock_internal(bus);
    if (err != ESP_OK) {
        return err;
    }

    if (bus->device_count != 0U) {
        ++bus->stats.rebuild_fail;
        bus->last_error = ESP_ERR_INVALID_STATE;
        iot_i2c_bus_unlock_internal(bus);
        return ESP_ERR_INVALID_STATE;
    }

    err = i2c_del_master_bus(bus->handle);
    if (err != ESP_OK) {
        ++bus->stats.rebuild_fail;
        bus->last_error = err;
        iot_i2c_bus_unlock_internal(bus);
        return err;
    }

    bus->handle = NULL;
    bus->initialized = false;
    iot_i2c_bus_fill_hal_config(&bus->config, &hal_config);
    err = i2c_new_master_bus(&hal_config, &handle);
    if (err == ESP_OK && handle == NULL) {
        err = ESP_FAIL;
    }
    if (err != ESP_OK) {
        ++bus->stats.rebuild_fail;
        bus->last_error = err;
        iot_i2c_bus_unlock_internal(bus);
        return err;
    }

    bus->handle = handle;
    bus->initialized = true;
    ++bus->stats.rebuild_ok;
    bus->last_error = ESP_OK;
    iot_i2c_bus_unlock_internal(bus);
    return ESP_OK;
}

esp_err_t iot_i2c_bus_lock(iot_i2c_bus_t *bus, int timeout_ms)
{
    if (bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (timeout_ms < 0 || timeout_ms > IOT_I2C_BUS_MAX_TIMEOUT_MS) {
        return ESP_ERR_INVALID_ARG;
    }
    if (bus->lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (timeout_ms == 0) {
        timeout_ms = IOT_I2C_BUS_DEFAULT_LOCK_TIMEOUT_MS;
    }

    if (xSemaphoreTakeRecursive(bus->lock,
                                pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        ++bus->stats.lock_timeouts;
        bus->last_error = ESP_ERR_TIMEOUT;
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

esp_err_t iot_i2c_bus_unlock(iot_i2c_bus_t *bus)
{
    if (bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (bus->lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreGiveRecursive(bus->lock) != pdTRUE) {
        bus->last_error = ESP_ERR_INVALID_STATE;
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}

esp_err_t iot_i2c_bus_deinit(iot_i2c_bus_t *bus)
{
    SemaphoreHandle_t lock;
    esp_err_t err;

    if (bus == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (bus->handle == NULL) {
        if (bus->lock != NULL) {
            vSemaphoreDelete(bus->lock);
            bus->lock = NULL;
        }
        bus->owns_handle = false;
        bus->initialized = false;
        bus->device_count = 0U;
        memset(bus->devices, 0, sizeof(bus->devices));
        return ESP_OK;
    }

    err = iot_i2c_bus_lock_internal(bus);
    if (err != ESP_OK) {
        return err;
    }

    while (bus->device_count > 0U) {
        i2c_master_dev_handle_t device =
            bus->devices[bus->device_count - 1U];

        err = i2c_master_bus_rm_device(device);
        if (err != ESP_OK) {
            ++bus->stats.device_remove_fail;
            ++bus->stats.deinit_fail;
            bus->last_error = err;
            iot_i2c_bus_unlock_internal(bus);
            return err;
        }
        --bus->device_count;
        bus->devices[bus->device_count] = NULL;
        ++bus->stats.device_remove_ok;
    }

    if (bus->owns_handle) {
        err = i2c_del_master_bus(bus->handle);
        if (err != ESP_OK) {
            ++bus->stats.deinit_fail;
            bus->last_error = err;
            iot_i2c_bus_unlock_internal(bus);
            return err;
        }
    }

    lock = bus->lock;
    bus->handle = NULL;
    bus->owns_handle = false;
    bus->initialized = false;
    ++bus->stats.deinit_ok;
    bus->last_error = ESP_OK;
    iot_i2c_bus_unlock_internal(bus);
    vSemaphoreDelete(lock);
    bus->lock = NULL;
    return ESP_OK;
}

esp_err_t iot_i2c_bus_get_health(const iot_i2c_bus_t *bus,
                                 iot_i2c_bus_health_t *health)
{
    iot_i2c_bus_t *mutable_bus = (iot_i2c_bus_t *)bus;
    esp_err_t err;

    if (bus == NULL || health == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    err = iot_i2c_bus_lock_internal(mutable_bus);
    if (err != ESP_OK) {
        return err;
    }
    memset(health, 0, sizeof(*health));
    health->initialized = bus->initialized;
    health->bus_ready = iot_i2c_bus_ready(bus);
    health->device_count = bus->device_count;
    health->last_error = bus->last_error;
    health->stats = bus->stats;
    iot_i2c_bus_unlock_internal(mutable_bus);
    return ESP_OK;
}

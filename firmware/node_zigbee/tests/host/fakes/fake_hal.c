#include "driver/uart.h"
#include "esp_err.h"
#include "freertos/task.h"

static TickType_t s_fake_ticks;
static uint8_t s_uart_rx[1024];
static size_t s_uart_head;
static size_t s_uart_tail;
static int s_uart_read_error;
static int s_uart_install_error;
static int s_uart_param_error;
static int s_uart_pin_error;

void fake_hal_reset_ticks(void)
{
    s_fake_ticks = 0;
}

void fake_uart_reset(void)
{
    s_uart_head = 0;
    s_uart_tail = 0;
    s_uart_read_error = 0;
    s_uart_install_error = 0;
    s_uart_param_error = 0;
    s_uart_pin_error = 0;
}

void fake_uart_inject(const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; ++i) {
        size_t next = (s_uart_head + 1U) % sizeof(s_uart_rx);
        if (next == s_uart_tail) {
            s_uart_tail = (s_uart_tail + 1U) % sizeof(s_uart_rx);
        }
        s_uart_rx[s_uart_head] = data[i];
        s_uart_head = next;
    }
}

void fake_uart_set_read_error(int error)
{
    s_uart_read_error = error;
}

void fake_uart_set_install_error(int error)
{
    s_uart_install_error = error;
}

void fake_uart_set_param_error(int error)
{
    s_uart_param_error = error;
}

void fake_uart_set_pin_error(int error)
{
    s_uart_pin_error = error;
}

TickType_t xTaskGetTickCount(void)
{
    return s_fake_ticks++;
}

void vTaskDelay(TickType_t ticks)
{
    s_fake_ticks += ticks;
}

esp_err_t uart_driver_install(uart_port_t uart_num, int rx_buffer_size,
                              int tx_buffer_size, int queue_size,
                              QueueHandle_t *uart_queue, int intr_alloc_flags)
{
    (void)uart_num;
    (void)rx_buffer_size;
    (void)tx_buffer_size;
    (void)queue_size;
    (void)uart_queue;
    (void)intr_alloc_flags;
    return s_uart_install_error;
}

esp_err_t uart_driver_delete(uart_port_t uart_num)
{
    (void)uart_num;
    return ESP_OK;
}

esp_err_t uart_param_config(uart_port_t uart_num,
                            const uart_config_t *uart_config)
{
    (void)uart_num;
    (void)uart_config;
    return s_uart_param_error;
}

esp_err_t uart_set_pin(uart_port_t uart_num, int tx_io_num, int rx_io_num,
                       int rts_io_num, int cts_io_num)
{
    (void)uart_num;
    (void)tx_io_num;
    (void)rx_io_num;
    (void)rts_io_num;
    (void)cts_io_num;
    return s_uart_pin_error;
}

int uart_read_bytes(uart_port_t uart_num, void *buf, uint32_t length,
                    TickType_t ticks_to_wait)
{
    uint8_t *dst = (uint8_t *)buf;
    uint32_t count = 0;

    (void)uart_num;
    (void)ticks_to_wait;

    if (s_uart_read_error != 0) {
        return s_uart_read_error;
    }
    while (count < length && s_uart_tail != s_uart_head) {
        dst[count++] = s_uart_rx[s_uart_tail];
        s_uart_tail = (s_uart_tail + 1U) % sizeof(s_uart_rx);
    }
    return (int)count;
}

const char *esp_err_to_name(esp_err_t err)
{
    switch (err) {
    case ESP_OK:
        return "ESP_OK";
    case ESP_FAIL:
        return "ESP_FAIL";
    case ESP_ERR_NO_MEM:
        return "ESP_ERR_NO_MEM";
    case ESP_ERR_INVALID_ARG:
        return "ESP_ERR_INVALID_ARG";
    case ESP_ERR_INVALID_STATE:
        return "ESP_ERR_INVALID_STATE";
    case ESP_ERR_INVALID_SIZE:
        return "ESP_ERR_INVALID_SIZE";
    case ESP_ERR_NOT_FOUND:
        return "ESP_ERR_NOT_FOUND";
    case ESP_ERR_NOT_SUPPORTED:
        return "ESP_ERR_NOT_SUPPORTED";
    case ESP_ERR_TIMEOUT:
        return "ESP_ERR_TIMEOUT";
    case ESP_ERR_INVALID_RESPONSE:
        return "ESP_ERR_INVALID_RESPONSE";
    case ESP_ERR_INVALID_CRC:
        return "ESP_ERR_INVALID_CRC";
    default:
        return "ESP_ERR_UNKNOWN";
    }
}

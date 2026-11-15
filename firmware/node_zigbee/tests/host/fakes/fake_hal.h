#pragma once

#include <stddef.h>
#include <stdint.h>

/* 主机测试专用：重置 fake FreeRTOS tick，保证超时测试可重复。 */
void fake_hal_reset_ticks(void);

/* 主机测试专用：UART 注入与错误注入。 */
void fake_uart_reset(void);
void fake_uart_inject(const uint8_t *data, size_t len);
void fake_uart_set_read_error(int error);
void fake_uart_set_install_error(int error);
void fake_uart_set_param_error(int error);
void fake_uart_set_pin_error(int error);

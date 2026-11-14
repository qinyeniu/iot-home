#pragma once

/* 主机测试专用：重置 fake FreeRTOS tick，保证超时测试可重复。 */
void fake_hal_reset_ticks(void);

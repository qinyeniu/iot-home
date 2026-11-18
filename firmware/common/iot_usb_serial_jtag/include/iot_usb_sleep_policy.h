#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 显式 light sleep 的决策结果，便于日志说明为什么保持唤醒。 */
typedef enum {
    IOT_USB_SLEEP_ALLOWED = 0,
    IOT_USB_SLEEP_SKIP_DEBUG,
    IOT_USB_SLEEP_SKIP_HOST,
} iot_usb_sleep_decision_t;

/*
 * USB Serial/JTAG 在 light sleep 期间及唤醒后都不可用，因此只要调试模式
 * 打开或 USB 主机在线，就必须跳过显式 light sleep，避免控制台失联。
 */
iot_usb_sleep_decision_t iot_usb_sleep_decide(bool debug_mode,
                                              bool usb_host_connected);

#ifdef __cplusplus
}
#endif

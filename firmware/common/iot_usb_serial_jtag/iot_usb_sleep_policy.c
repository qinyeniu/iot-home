#include "iot_usb_sleep_policy.h"

iot_usb_sleep_decision_t iot_usb_sleep_decide(bool debug_mode,
                                              bool usb_host_connected)
{
    if (debug_mode) {
        return IOT_USB_SLEEP_SKIP_DEBUG;
    }
    if (usb_host_connected) {
        return IOT_USB_SLEEP_SKIP_HOST;
    }
    return IOT_USB_SLEEP_ALLOWED;
}

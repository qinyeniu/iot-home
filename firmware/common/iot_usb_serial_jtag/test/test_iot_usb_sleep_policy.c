#include <stdio.h>

#include "iot_usb_sleep_policy.h"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

int main(void)
{
    CHECK(iot_usb_sleep_decide(false, false) == IOT_USB_SLEEP_ALLOWED);
    CHECK(iot_usb_sleep_decide(true, false) == IOT_USB_SLEEP_SKIP_DEBUG);
    CHECK(iot_usb_sleep_decide(false, true) == IOT_USB_SLEEP_SKIP_HOST);
    CHECK(iot_usb_sleep_decide(true, true) == IOT_USB_SLEEP_SKIP_DEBUG);

    if (s_failures != 0) {
        printf("%d USB sleep policy checks failed\n", s_failures);
        return 1;
    }
    printf("all USB sleep policy checks passed\n");
    return 0;
}

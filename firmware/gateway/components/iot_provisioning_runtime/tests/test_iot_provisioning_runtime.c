#include "iot_provisioning_runtime.h"

#include <stdio.h>

static int s_failures;

#define CHECK(condition) do {                                         \
    if (!(condition)) {                                               \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,    \
               __LINE__);                                             \
        ++s_failures;                                                 \
    }                                                                 \
} while (0)

static void test_start_before_init_is_rejected(void)
{
    CHECK(iot_provisioning_runtime_start() == ESP_ERR_INVALID_STATE);
}

int main(void)
{
    test_start_before_init_is_rejected();
    return s_failures == 0 ? 0 : 1;
}

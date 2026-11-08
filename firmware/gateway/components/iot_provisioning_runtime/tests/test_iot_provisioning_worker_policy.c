#include "iot_provisioning_runtime_worker_policy.h"

#include <stdio.h>

static int s_failures;

#define CHECK(condition) do {                                         \
    if (!(condition)) {                                               \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,    \
               __LINE__);                                             \
        ++s_failures;                                                 \
    }                                                                 \
} while (0)

static void test_events_are_rejected_after_owner_release(void)
{
    iot_wifi_owner_state_t owner;
    iot_prov_command_t wifi_event;
    iot_prov_command_t timer_tick;

    CHECK(iot_wifi_owner_init(&owner) == IOT_WIFI_OWNER_OK);
    CHECK(iot_wifi_owner_acquire(&owner, "tmp-0001", 7U) ==
          IOT_WIFI_OWNER_OK);
    CHECK(iot_prov_make_wifi_event("tmp-0001", 7U,
                                    IOT_PROV_WIFI_EVENT_GOT_IP,
                                    &wifi_event) == IOT_PROV_COMMAND_OK);
    CHECK(iot_prov_make_timer_tick(7U, &timer_tick) ==
          IOT_PROV_COMMAND_OK);

    CHECK(iot_provisioning_runtime_command_is_current(
              &wifi_event, &owner, "tmp-0001", 7U));
    CHECK(iot_provisioning_runtime_command_is_current(
              &timer_tick, &owner, "tmp-0001", 7U));

    CHECK(iot_wifi_owner_release(&owner, 7U) == IOT_WIFI_OWNER_OK);
    CHECK(!iot_provisioning_runtime_command_is_current(
              &wifi_event, &owner, "tmp-0001", 7U));
    CHECK(!iot_provisioning_runtime_command_is_current(
              &timer_tick, &owner, "tmp-0001", 7U));
}

static void test_external_start_requires_normal_owner(void)
{
    iot_wifi_owner_state_t owner;
    iot_prov_command_t start;

    CHECK(iot_wifi_owner_init(&owner) == IOT_WIFI_OWNER_OK);
    CHECK(iot_prov_make_start_test("tmp-0002", 0U, &start) ==
          IOT_PROV_COMMAND_OK);
    CHECK(iot_provisioning_runtime_command_is_current(
              &start, &owner, "", 0U));

    CHECK(iot_wifi_owner_acquire(&owner, "tmp-0001", 1U) ==
          IOT_WIFI_OWNER_OK);
    CHECK(!iot_provisioning_runtime_command_is_current(
              &start, &owner, "tmp-0001", 1U));
}

int main(void)
{
    test_events_are_rejected_after_owner_release();
    test_external_start_requires_normal_owner();
    return s_failures == 0 ? 0 : 1;
}

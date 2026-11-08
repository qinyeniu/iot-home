#pragma once

#include "esp_err.h"
#include "iot_provisioning_session.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t iot_provisioning_runtime_worker_start(void);
esp_err_t iot_provisioning_runtime_worker_stop(void);

iot_prov_error_t iot_provisioning_runtime_worker_enqueue_test(
    const char *test_id,
    void *context);

iot_prov_error_t iot_provisioning_runtime_worker_cancel_test(
    const char *test_id,
    void *context);

#ifdef __cplusplus
}
#endif

#pragma once

#include "esp_err.h"
#include "iot_provisioning_http.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t iot_provisioning_runtime_commit_init(void);
esp_err_t iot_provisioning_runtime_commit_stop(void);

iot_http_commit_result_t iot_provisioning_runtime_commit_handler(
    const iot_prov_bundle_t *bundle,
    void *context);

#ifdef __cplusplus
}
#endif

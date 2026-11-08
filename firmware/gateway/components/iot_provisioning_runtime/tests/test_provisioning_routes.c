#include "iot_provisioning_http.h"

#include <stdio.h>
#include <string.h>

static int s_failures;

#define CHECK(condition) do {                                         \
    if (!(condition)) {                                               \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,    \
               __LINE__);                                             \
        ++s_failures;                                                 \
    }                                                                 \
} while (0)

static bool test_id_generator(char *test_id, size_t capacity, void *context)
{
    unsigned int *counter = context;
    const int written = snprintf(test_id, capacity, "tmp-test%04u",
                                 ++(*counter));

    return written > 0 && (size_t)written < capacity;
}

static iot_http_commit_result_t commit_success(
    const iot_prov_bundle_t *bundle,
    void *context)
{
    const iot_http_commit_result_t result = {
        .code = IOT_PROV_OK,
        .field = IOT_PROV_FIELD_NONE,
    };

    (void)bundle;
    (void)context;
    return result;
}

static iot_http_request_t make_request(const char *method, const char *path,
                                       const char *content_type,
                                       const char *body, uint32_t now_ms)
{
    iot_http_request_t request;

    memset(&request, 0, sizeof(request));
    request.method = method;
    request.path = path;
    request.content_type = content_type;
    request.body = body;
    request.now_ms = now_ms;
    if (body != NULL) {
        request.body_len = strlen(body);
    }
    return request;
}

static const char *valid_body(void)
{
    return "{"
           "\"wifi_ssid\":\"HomeWiFi\","
           "\"wifi_password\":\"password123\","
           "\"open_network\":false,"
           "\"mqtt_host\":\"mqtt.example.com\","
           "\"mqtt_port\":1883,"
           "\"mqtt_tls\":false,"
           "\"mqtt_username\":\"gateway\","
           "\"mqtt_password\":\"mqtt-secret\","
           "\"gateway_id\":\"gw-001\""
           "}";
}

static void init_adapter(iot_http_adapter_t *adapter, unsigned int *counter)
{
    CHECK(iot_http_adapter_init(
              adapter, "IoT-Home-3F9A", "mvp-1", test_id_generator,
              counter, commit_success, NULL) == IOT_PROV_OK);
}

static void test_status_test_and_commit_routes(void)
{
    iot_http_adapter_t adapter;
    iot_http_response_t response;
    iot_http_request_t status_request = make_request(
        "GET", "/api/provision/status", NULL, NULL, 100U);
    iot_http_request_t test_request = make_request(
        "POST", "/api/provision/test", "application/json", valid_body(),
        101U);
    iot_http_request_t commit_request = make_request(
        "POST", "/api/provision/commit", "application/json",
        "{\"test_id\":\"tmp-test0001\"}", 104U);
    iot_prov_session_t *session;
    unsigned int counter = 0U;

    init_adapter(&adapter, &counter);
    session = iot_http_adapter_session(&adapter);
    CHECK(session != NULL);

    CHECK(iot_http_dispatch(&adapter, &status_request, &response) ==
          IOT_PROV_OK);
    CHECK(response.status_code == 200);
    CHECK(strstr(response.body, "\"state\":\"waiting\"") != NULL);

    CHECK(iot_http_dispatch(&adapter, &test_request, &response) ==
          IOT_PROV_OK);
    CHECK(response.status_code == 202);
    CHECK(strstr(response.body, "\"test_id\":\"tmp-test0001\"") != NULL);
    CHECK(strstr(response.body, "password123") == NULL);
    CHECK(strstr(response.body, "mqtt-secret") == NULL);

    CHECK(iot_prov_start_queued(session, "tmp-test0001", 102U) ==
          IOT_PROV_OK);
    CHECK(iot_prov_note_wifi_result(session, "tmp-test0001", 102U, true,
                                    IOT_PROV_OK,
                                    IOT_PROV_FIELD_NONE) == IOT_PROV_OK);
    CHECK(iot_prov_note_mqtt_result(session, "tmp-test0001", 103U, true,
                                    IOT_PROV_OK,
                                    IOT_PROV_FIELD_NONE) == IOT_PROV_OK);

    CHECK(iot_http_dispatch(&adapter, &commit_request, &response) ==
          IOT_PROV_OK);
    CHECK(response.status_code == 200);
    CHECK(strstr(response.body, "\"state\":\"committed\"") != NULL);
}

static void test_cancel_route(void)
{
    iot_http_adapter_t adapter;
    iot_http_response_t response;
    iot_http_request_t test_request = make_request(
        "POST", "/api/provision/test", "application/json", valid_body(),
        200U);
    iot_http_request_t cancel_request = make_request(
        "POST", "/api/provision/cancel", NULL, NULL, 201U);
    unsigned int counter = 10U;

    init_adapter(&adapter, &counter);
    CHECK(iot_http_dispatch(&adapter, &test_request, &response) ==
          IOT_PROV_OK);
    CHECK(response.status_code == 202);
    CHECK(iot_http_dispatch(&adapter, &cancel_request, &response) ==
          IOT_PROV_OK);
    CHECK(response.status_code == 200);
    CHECK(strstr(response.body, "\"state\":\"waiting\"") != NULL);
}

int main(void)
{
    test_status_test_and_commit_routes();
    test_cancel_route();
    return s_failures == 0 ? 0 : 1;
}

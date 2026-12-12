#include "iot_provisioning_runtime_http.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#include "iot_provisioning_http.h"
#include "lwip/sockets.h"

extern const uint8_t iot_provisioning_page_html_start[]
    asm("_binary_iot_provisioning_page_html_start");
extern const uint8_t iot_provisioning_page_html_end[]
    asm("_binary_iot_provisioning_page_html_end");

static httpd_handle_t s_server;
static iot_http_adapter_t s_adapter;
static esp_netif_t *s_ap_netif;
static StaticSemaphore_t s_lock_buffer;
static SemaphoreHandle_t s_lock;

// The page is ~18 KB while the SoftAP TCP send window is ~5.7 KB; sending it
// in one call fills the socket buffer and fails with EAGAIN (errno 11), which
// shows up as a half-loaded page in the browser. Stream it in small chunks.
#define PAGE_CHUNK_SIZE 1024

static bool generate_test_id(char *test_id, size_t capacity, void *context)
{
    (void)context;
    const int written = snprintf(
        test_id, capacity, "tmp-%08lx%08lx",
        (unsigned long)esp_random(), (unsigned long)esp_random());
    return written > 0 && (size_t)written < capacity;
}

static esp_err_t bind_socket_to_ap(httpd_handle_t server, int sockfd)
{
    struct ifreq interface = {0};
    esp_err_t ret;

    (void)server;
    if (s_ap_netif == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    ret = esp_netif_get_netif_impl_name(s_ap_netif, interface.ifr_name);
    if (ret != ESP_OK) {
        return ret;
    }
    if (setsockopt(sockfd, SOL_SOCKET, SO_BINDTODEVICE, &interface,
                   sizeof(interface)) != 0) {
        return ESP_FAIL;
    }
    return ESP_OK;
}

static esp_err_t send_page(httpd_req_t *request)
{
    const size_t length =
        (size_t)(iot_provisioning_page_html_end -
                 iot_provisioning_page_html_start);
    const char *page = (const char *)iot_provisioning_page_html_start;
    esp_err_t err;

    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");

    for (size_t offset = 0U; offset < length; ) {
        size_t chunk = length - offset;
        if (chunk > PAGE_CHUNK_SIZE) {
            chunk = PAGE_CHUNK_SIZE;
        }
        err = httpd_resp_send_chunk(request, page + offset, (ssize_t)chunk);
        if (err != ESP_OK) {
            return err;
        }
        offset += chunk;
    }

    return httpd_resp_send_chunk(request, NULL, 0);
}

// Android/iOS/Windows probe for internet access right after joining a network.
// Answering 404 (or 204 without the expected body) makes phones conclude the
// network is broken and silently switch back to cellular, which looks like the
// SoftAP dropping the station. Redirect every probe to the setup page so the
// phone treats this as a captive portal and keeps the association.
static esp_err_t captive_portal_handler(httpd_req_t *request)
{
    char location[32] = "http://192.168.4.1/";
    esp_netif_ip_info_t ip = {0};

    if (s_ap_netif != NULL &&
        esp_netif_get_ip_info(s_ap_netif, &ip) == ESP_OK) {
        snprintf(location, sizeof(location), "http://" IPSTR "/",
                 IP2STR(&ip.ip));
    }

    httpd_resp_set_status(request, "302 Found");
    httpd_resp_set_hdr(request, "Location", location);
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_type(request, "text/plain");
    return httpd_resp_send(request, "", 0);
}

static const char *response_status_text(uint16_t status_code)
{
    switch (status_code) {
    case 200:
        return "200 OK";
    case 202:
        return "202 Accepted";
    case 400:
        return "400 Bad Request";
    case 404:
        return "404 Not Found";
    case 405:
        return "405 Method Not Allowed";
    case 409:
        return "409 Conflict";
    case 413:
        return "413 Content Too Large";
    case 415:
        return "415 Unsupported Media Type";
    case 429:
        return "429 Too Many Requests";
    case 501:
        return "501 Not Implemented";
    case 503:
        return "503 Service Unavailable";
    default:
        return "500 Internal Server Error";
    }
}

static esp_err_t send_adapter_response(httpd_req_t *request,
                                       const iot_http_response_t *response)
{
    httpd_resp_set_status(request, response_status_text(response->status_code));
    httpd_resp_set_type(request, response->content_type != NULL
                                    ? response->content_type
                                    : "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, response->body,
                           (ssize_t)response->body_len);
}

static esp_err_t send_json_error(httpd_req_t *request,
                                 const char *status,
                                 const char *body)
{
    httpd_resp_set_status(request, status);
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, body, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t read_request_body(httpd_req_t *request, char **body)
{
    char *buffer;
    size_t received = 0U;

    *body = NULL;
    if (request->content_len == 0U ||
        request->content_len > IOT_HTTP_MAX_BODY) {
        return ESP_OK;
    }

    buffer = malloc(request->content_len + 1U);
    if (buffer == NULL) {
        return ESP_ERR_NO_MEM;
    }
    while (received < request->content_len) {
        const int result = httpd_req_recv(
            request, buffer + received, request->content_len - received);
        if (result <= 0) {
            memset(buffer, 0, request->content_len + 1U);
            free(buffer);
            return result == HTTPD_SOCK_ERR_TIMEOUT ? ESP_ERR_TIMEOUT
                                                    : ESP_FAIL;
        }
        received += (size_t)result;
    }
    buffer[request->content_len] = '\0';
    *body = buffer;
    return ESP_OK;
}

static const char *method_name(int method)
{
    switch (method) {
    case HTTP_GET:
        return "GET";
    case HTTP_POST:
        return "POST";
    default:
        return "UNKNOWN";
    }
}

static void read_content_type(httpd_req_t *request, char *content_type,
                              size_t capacity)
{
    const size_t header_length =
        httpd_req_get_hdr_value_len(request, "Content-Type");

    content_type[0] = '\0';
    if (header_length > 0U && header_length < capacity) {
        if (httpd_req_get_hdr_value_str(request, "Content-Type", content_type,
                                        capacity) != ESP_OK) {
            content_type[0] = '\0';
        }
    }
}

static esp_err_t api_handler(httpd_req_t *request)
{
    iot_http_request_t adapter_request;
    iot_http_response_t adapter_response;
    char content_type[96];
    char *body = NULL;
    esp_err_t ret;

    memset(&adapter_request, 0, sizeof(adapter_request));
    read_content_type(request, content_type, sizeof(content_type));
    adapter_request.method = method_name(request->method);
    adapter_request.path = request->uri;
    adapter_request.content_type =
        content_type[0] != '\0' ? content_type : NULL;
    adapter_request.body_len = request->content_len;
    adapter_request.now_ms =
        (uint32_t)(esp_timer_get_time() / 1000LL);

    ret = read_request_body(request, &body);
    if (ret != ESP_OK) {
        return send_json_error(
            request, "400 Bad Request",
            "{\"state\":\"error\",\"errors\":[{\"code\":"
            "\"REQUEST_BODY_READ_FAILED\",\"field\":\"\"}]}");
    }
    adapter_request.body = body;

    if (!iot_provisioning_runtime_http_lock()) {
        if (body != NULL) {
            memset(body, 0, request->content_len + 1U);
            free(body);
        }
        return send_json_error(
            request, "500 Internal Server Error",
            "{\"state\":\"error\",\"errors\":[{\"code\":"
            "\"INTERNAL_ERROR\",\"field\":\"\"}]}");
    }
    const iot_prov_error_t dispatch_result = iot_http_dispatch(
        &s_adapter, &adapter_request, &adapter_response);
    iot_provisioning_runtime_http_unlock();

    if (dispatch_result != IOT_PROV_OK) {
        if (body != NULL) {
            memset(body, 0, request->content_len + 1U);
            free(body);
        }
        return send_json_error(
            request, "500 Internal Server Error",
            "{\"state\":\"error\",\"errors\":[{\"code\":"
            "\"INTERNAL_ERROR\",\"field\":\"\"}]}");
    }

    if (body != NULL) {
        memset(body, 0, request->content_len + 1U);
        free(body);
    }
    return send_adapter_response(request, &adapter_response);
}

static esp_err_t register_routes(void)
{
    static const httpd_uri_t root_route = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = send_page,
        .user_ctx = NULL,
    };
    static const httpd_uri_t api_routes[] = {
        {
            .uri = "/api/provision/status",
            .method = HTTP_ANY,
            .handler = api_handler,
            .user_ctx = NULL,
        },
        {
            .uri = "/api/provision/test",
            .method = HTTP_ANY,
            .handler = api_handler,
            .user_ctx = NULL,
        },
        {
            .uri = "/api/provision/commit",
            .method = HTTP_ANY,
            .handler = api_handler,
            .user_ctx = NULL,
        },
        {
            .uri = "/api/provision/cancel",
            .method = HTTP_ANY,
            .handler = api_handler,
            .user_ctx = NULL,
        },
    };
    static const httpd_uri_t portal_routes[] = {
        {
            .uri = "/generate_204",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL,
        },
        {
            .uri = "/gen_204",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL,
        },
        {
            .uri = "/hotspot-detect.html",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL,
        },
        {
            .uri = "/library/test/success.html",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL,
        },
        {
            .uri = "/connecttest.txt",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL,
        },
        {
            .uri = "/ncsi.txt",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL,
        },
    };
    esp_err_t ret = httpd_register_uri_handler(s_server, &root_route);

    if (ret != ESP_OK) {
        return ret;
    }
    for (size_t i = 0U; i < sizeof(api_routes) / sizeof(api_routes[0]); ++i) {
        ret = httpd_register_uri_handler(s_server, &api_routes[i]);
        if (ret != ESP_OK) {
            return ret;
        }
    }
    for (size_t i = 0U; i < sizeof(portal_routes) / sizeof(portal_routes[0]); ++i) {
        ret = httpd_register_uri_handler(s_server, &portal_routes[i]);
        if (ret != ESP_OK) {
            return ret;
        }
    }
    return ESP_OK;
}

esp_err_t iot_provisioning_runtime_http_start(
    const char *ap_ssid,
    const char *firmware_version,
    esp_netif_t *ap_netif,
    iot_http_test_enqueued_handler_t enqueue_handler,
    iot_http_cancel_handler_t cancel_handler,
    void *command_context,
    iot_http_commit_handler_t commit_handler,
    void *commit_context)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    esp_err_t ret;

    if (ap_ssid == NULL || firmware_version == NULL || ap_netif == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_server != NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateRecursiveMutexStatic(&s_lock_buffer);
        if (s_lock == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    ret = iot_http_adapter_init(&s_adapter, ap_ssid, firmware_version,
                                generate_test_id, NULL, commit_handler,
                                commit_context) ==
                  IOT_PROV_OK
              ? ESP_OK
              : ESP_FAIL;
    if (ret != ESP_OK) {
        return ret;
    }
    if (iot_http_set_test_handlers(&s_adapter, enqueue_handler,
                                   cancel_handler, command_context) !=
        IOT_PROV_OK) {
        memset(&s_adapter, 0, sizeof(s_adapter));
        return ESP_FAIL;
    }

    s_ap_netif = ap_netif;
    config.stack_size = 6144;
    config.max_uri_handlers = 16;
    config.lru_purge_enable = true;
    config.send_wait_timeout = 15;
    config.recv_wait_timeout = 15;
    config.open_fn = bind_socket_to_ap;

    ret = httpd_start(&s_server, &config);
    if (ret != ESP_OK) {
        s_server = NULL;
        s_ap_netif = NULL;
        memset(&s_adapter, 0, sizeof(s_adapter));
        return ret;
    }

    ret = register_routes();
    if (ret != ESP_OK) {
        (void)iot_provisioning_runtime_http_stop();
    }
    return ret;
}

esp_err_t iot_provisioning_runtime_http_stop(void)
{
    esp_err_t ret = ESP_OK;

    if (s_server != NULL) {
        ret = httpd_stop(s_server);
        s_server = NULL;
    }
    s_ap_netif = NULL;
    if (iot_provisioning_runtime_http_lock()) {
        memset(&s_adapter, 0, sizeof(s_adapter));
        iot_provisioning_runtime_http_unlock();
    }
    return ret;
}

iot_http_adapter_t *iot_provisioning_runtime_http_adapter(void)
{
    return s_adapter.initialized ? &s_adapter : NULL;
}

bool iot_provisioning_runtime_http_lock(void)
{
    return s_lock != NULL &&
           xSemaphoreTakeRecursive(s_lock, portMAX_DELAY) == pdTRUE;
}

void iot_provisioning_runtime_http_unlock(void)
{
    if (s_lock != NULL) {
        (void)xSemaphoreGiveRecursive(s_lock);
    }
}

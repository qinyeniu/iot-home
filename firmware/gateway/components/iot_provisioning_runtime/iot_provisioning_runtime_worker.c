#include "iot_provisioning_runtime_worker.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_event.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "iot_provisioning_command.h"
#include "iot_provisioning_http.h"
#include "iot_provisioning_recovery_quiesce.h"
#include "iot_provisioning_runtime_http.h"
#include "iot_provisioning_runtime_mqtt.h"
#include "iot_provisioning_runtime_worker_policy.h"
#include "iot_provisioning_session.h"
#include "iot_provisioning_wifi_event.h"
#include "iot_provisioning_wifi_owner.h"
#include "iot_provisioning_wifi_phase.h"

#define PROVISIONING_WIFI_TIMEOUT_MS 20000U
#define PROVISIONING_MQTT_TIMEOUT_MS 20000U
#define PROVISIONING_TIMER_PERIOD_US 1000000LL
#define PROVISIONING_WORKER_STACK    6144U
#define PROVISIONING_WORKER_PRIORITY 4U

static iot_prov_command_t s_queue_items[IOT_PROV_COMMAND_QUEUE_CAPACITY];
static StaticQueue_t s_queue_buffer;
static QueueHandle_t s_queue;
static StaticSemaphore_t s_exit_buffer;
static SemaphoreHandle_t s_exit_sem;
static TaskHandle_t s_task;

static iot_wifi_owner_state_t s_owner;
static iot_recovery_quiesce_t s_quiesce;
static iot_prov_wifi_phase_state_t s_phase;
static uint32_t s_owner_generation;
static char s_active_test_id[IOT_PROV_TEST_ID_MAX_LEN + 1];
static uint32_t s_test_deadline_ms;
static bool s_wifi_passed;
static uint32_t s_mqtt_deadline_ms;
static bool s_mqtt_testing;
static bool s_accepting;
static bool s_stopping;

static wifi_config_t s_original_sta_config;
static bool s_original_sta_valid;
static bool s_candidate_active;

static esp_timer_handle_t s_timer;
static bool s_timer_running;
static esp_event_handler_instance_t s_wifi_handler;
static esp_event_handler_instance_t s_ip_handler;
static bool s_wifi_handler_registered;
static bool s_ip_handler_registered;

static uint32_t worker_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static void clear_wifi_test_config(iot_prov_wifi_test_config_t *config)
{
    volatile unsigned char *p = (volatile unsigned char *)config;

    if (config == NULL) {
        return;
    }
    for (size_t i = 0U; i < sizeof(*config); ++i) {
        p[i] = 0U;
    }
}

static void clear_wifi_driver_config(wifi_config_t *config)
{
    volatile unsigned char *p = (volatile unsigned char *)config;

    if (config == NULL) {
        return;
    }
    for (size_t i = 0U; i < sizeof(*config); ++i) {
        p[i] = 0U;
    }
}

static void clear_mqtt_test_config(iot_prov_mqtt_test_config_t *config)
{
    volatile unsigned char *p = (volatile unsigned char *)config;

    if (config == NULL) {
        return;
    }
    for (size_t i = 0U; i < sizeof(*config); ++i) {
        p[i] = 0U;
    }
}

static bool post_command(const iot_prov_command_t *command,
                         TickType_t wait_ticks)
{
    if (s_queue == NULL) {
        return false;
    }
    return xQueueSend(s_queue, command, wait_ticks) == pdTRUE;
}

static void stop_test_timer(void)
{
    if (s_timer_running && s_timer != NULL) {
        (void)esp_timer_stop(s_timer);
        s_timer_running = false;
    }
}

static void timer_callback(void *arg)
{
    iot_prov_command_t command;

    (void)arg;
    if (!iot_provisioning_runtime_http_lock()) {
        return;
    }
    if (s_accepting && s_owner_generation != 0U &&
        iot_wifi_owner_is_provision(&s_owner) &&
        iot_prov_make_timer_tick(s_owner_generation, &command) ==
            IOT_PROV_COMMAND_OK) {
        (void)post_command(&command, 0);
    }
    iot_provisioning_runtime_http_unlock();
}

static bool note_wifi_failure(const char *test_id, iot_prov_error_t error)
{
    const uint32_t now_ms = worker_now_ms();
    iot_http_adapter_t *adapter = iot_provisioning_runtime_http_adapter();
    iot_prov_field_t field = IOT_PROV_FIELD_NONE;
    iot_prov_error_t result;

    if (adapter == NULL || test_id == NULL) {
        return false;
    }
    if (!iot_provisioning_runtime_http_lock()) {
        return false;
    }
    if (error == IOT_PROV_ERR_WIFI_AUTH_FAILED) {
        field = IOT_PROV_FIELD_WIFI_PASSWORD;
    } else if (error == IOT_PROV_ERR_WIFI_ASSOC_TIMEOUT) {
        field = IOT_PROV_FIELD_WIFI_SSID;
    }
    result = iot_prov_note_wifi_result(
        iot_http_adapter_session(adapter), test_id, now_ms, false, error,
        field);
    iot_provisioning_runtime_http_unlock();
    return result == IOT_PROV_OK;
}

static bool note_mqtt_failure(const char *test_id, iot_prov_error_t error)
{
    const uint32_t now_ms = worker_now_ms();
    iot_http_adapter_t *adapter = iot_provisioning_runtime_http_adapter();
    iot_prov_error_t result;

    if (adapter == NULL || test_id == NULL) {
        return false;
    }
    if (!iot_provisioning_runtime_http_lock()) {
        return false;
    }
    result = iot_prov_note_mqtt_result(
        iot_http_adapter_session(adapter), test_id, now_ms, false, error,
        IOT_PROV_FIELD_MQTT_HOST);
    iot_provisioning_runtime_http_unlock();
    return result == IOT_PROV_OK;
}

static void restore_sta_config(void)
{
    (void)esp_wifi_disconnect();

    if (s_original_sta_valid &&
        s_original_sta_config.sta.ssid[0] != '\0') {
        if (esp_wifi_set_config(WIFI_IF_STA, &s_original_sta_config) ==
            ESP_OK) {
            (void)esp_wifi_connect();
        }
    } else {
        wifi_config_t empty_config = {0};

        (void)esp_wifi_set_config(WIFI_IF_STA, &empty_config);
        clear_wifi_driver_config(&empty_config);
    }

    clear_wifi_driver_config(&s_original_sta_config);
    s_original_sta_valid = false;
}

static void release_provision_state(bool cancel_session)
{
    iot_http_adapter_t *adapter = iot_provisioning_runtime_http_adapter();
    bool restore_candidate;

    (void)iot_provisioning_runtime_mqtt_stop();
    stop_test_timer();
    if (iot_provisioning_runtime_http_lock()) {
        if (cancel_session && adapter != NULL && adapter->initialized) {
            (void)iot_prov_cancel(iot_http_adapter_session(adapter), NULL,
                                  worker_now_ms());
        }
        if (iot_wifi_owner_is_provision(&s_owner)) {
            (void)iot_wifi_owner_release(&s_owner, s_owner_generation);
        }
        (void)iot_recovery_quiesce_reset(&s_quiesce);
        (void)iot_prov_wifi_phase_apply(
            &s_phase, IOT_PROV_WIFI_PHASE_EVENT_RESET);
        memset(s_active_test_id, 0, sizeof(s_active_test_id));
        s_test_deadline_ms = 0U;
        s_wifi_passed = false;
        s_mqtt_deadline_ms = 0U;
        s_mqtt_testing = false;
        restore_candidate = s_candidate_active;
        s_candidate_active = false;
        iot_provisioning_runtime_http_unlock();
    } else {
        restore_candidate = false;
    }

    if (restore_candidate) {
        restore_sta_config();
    }
}

static void mqtt_event_callback(iot_prov_mqtt_event_t event, void *context)
{
    iot_prov_command_t command;

    (void)context;
    if (!iot_provisioning_runtime_http_lock()) {
        return;
    }
    if (s_mqtt_testing && iot_wifi_owner_is_provision(&s_owner) &&
        iot_prov_make_mqtt_event(s_active_test_id, s_owner_generation, event,
                                  &command) == IOT_PROV_COMMAND_OK) {
        (void)post_command(&command, pdMS_TO_TICKS(10));
    }
    iot_provisioning_runtime_http_unlock();
}

static void start_mqtt_test(const char *test_id)
{
    iot_prov_mqtt_test_config_t config;
    iot_http_adapter_t *adapter = iot_provisioning_runtime_http_adapter();
    esp_err_t ret;

    memset(&config, 0, sizeof(config));
    if (adapter == NULL || test_id == NULL) {
        return;
    }
    if (!iot_provisioning_runtime_http_lock()) {
        return;
    }
    ret = iot_prov_copy_mqtt_test_config(
              iot_http_adapter_session(adapter), test_id, worker_now_ms(),
              &config) == IOT_PROV_OK
              ? ESP_OK
              : ESP_FAIL;
    if (ret == ESP_OK) {
        s_mqtt_testing = true;
        s_mqtt_deadline_ms = worker_now_ms() + PROVISIONING_MQTT_TIMEOUT_MS;
    }
    iot_provisioning_runtime_http_unlock();

    if (ret == ESP_OK) {
        ret = iot_provisioning_runtime_mqtt_start(
            &config, mqtt_event_callback, NULL);
    }
    clear_mqtt_test_config(&config);
    if (ret != ESP_OK) {
        if (iot_provisioning_runtime_http_lock()) {
            s_mqtt_testing = false;
            s_mqtt_deadline_ms = 0U;
            iot_provisioning_runtime_http_unlock();
        }
        note_mqtt_failure(
            test_id, ret == ESP_ERR_NOT_SUPPORTED
                         ? IOT_PROV_ERR_TLS_NOT_CONFIGURED
                         : IOT_PROV_ERR_MQTT_CONNECT_FAILED);
        release_provision_state(false);
    }
}

static void handle_start_test(const iot_prov_command_t *command)
{
    iot_prov_wifi_test_config_t candidate;
    wifi_config_t sta_config = {0};
    iot_http_adapter_t *adapter = iot_provisioning_runtime_http_adapter();
    iot_prov_session_t *session;
    esp_err_t ret = ESP_OK;
    uint32_t generation = 0U;
    bool owner_ready = false;
    bool session_started = false;

    if (adapter == NULL) {
        return;
    }
    memset(&candidate, 0, sizeof(candidate));
    if (!iot_provisioning_runtime_http_lock()) {
        return;
    }
    session = iot_http_adapter_session(adapter);
    if (iot_prov_copy_wifi_test_config(
            session, command->test_id, worker_now_ms(), &candidate) !=
            IOT_PROV_OK ||
        iot_prov_start_queued(session, command->test_id,
                              worker_now_ms()) != IOT_PROV_OK) {
        iot_provisioning_runtime_http_unlock();
        clear_wifi_test_config(&candidate);
        return;
    }
    session_started = true;

    generation = ++s_owner_generation;
    if (generation == 0U) {
        generation = ++s_owner_generation;
    }
    if (iot_recovery_quiesce_request(&s_quiesce, generation) !=
            IOT_RECOVERY_QUIESCE_OK ||
        iot_wifi_owner_acquire(&s_owner, command->test_id, generation) !=
            IOT_WIFI_OWNER_OK) {
        iot_provisioning_runtime_http_unlock();
        note_wifi_failure(command->test_id, IOT_PROV_ERR_INTERNAL);
        clear_wifi_test_config(&candidate);
        release_provision_state(false);
        return;
    }
    owner_ready = true;
    s_candidate_active = true;
    s_owner_generation = generation;
    (void)snprintf(s_active_test_id, sizeof(s_active_test_id), "%s",
                   command->test_id);
    (void)iot_prov_wifi_phase_init(&s_phase);
    (void)iot_prov_wifi_phase_apply(
        &s_phase, IOT_PROV_WIFI_PHASE_EVENT_CONNECT_REQUESTED);
    s_test_deadline_ms = worker_now_ms() + PROVISIONING_WIFI_TIMEOUT_MS;
    s_wifi_passed = false;
    iot_provisioning_runtime_http_unlock();

    if (!owner_ready || !session_started) {
        clear_wifi_test_config(&candidate);
        return;
    }

    memset(&s_original_sta_config, 0, sizeof(s_original_sta_config));
    s_original_sta_valid =
        esp_wifi_get_config(WIFI_IF_STA, &s_original_sta_config) == ESP_OK &&
        s_original_sta_config.sta.ssid[0] != '\0';

    sta_config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    sta_config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    sta_config.sta.threshold.rssi = -127;
    sta_config.sta.threshold.authmode =
        candidate.password[0] != '\0' ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    sta_config.sta.pmf_cfg.required = false;
    strlcpy((char *)sta_config.sta.ssid, candidate.ssid,
            sizeof(sta_config.sta.ssid));
    strlcpy((char *)sta_config.sta.password, candidate.password,
            sizeof(sta_config.sta.password));
    clear_wifi_test_config(&candidate);

    ret = esp_wifi_set_config(WIFI_IF_STA, &sta_config);
    clear_wifi_driver_config(&sta_config);
    if (ret == ESP_OK) {
        ret = esp_wifi_connect();
    }
    if (ret != ESP_OK) {
        note_wifi_failure(command->test_id, IOT_PROV_ERR_INTERNAL);
        release_provision_state(false);
        return;
    }

    if (s_timer != NULL) {
        (void)esp_timer_stop(s_timer);
        ret = esp_timer_start_periodic(s_timer,
                                       PROVISIONING_TIMER_PERIOD_US);
        s_timer_running = ret == ESP_OK;
    }
    if (!s_timer_running) {
        note_wifi_failure(command->test_id, IOT_PROV_ERR_INTERNAL);
        release_provision_state(false);
    }
}

static void handle_wifi_event(const iot_prov_command_t *command)
{
    iot_prov_error_t timeout_error;
    bool finished = false;

    if (!iot_provisioning_runtime_http_lock()) {
        return;
    }
    if (!iot_wifi_owner_event_is_current(
            &s_owner, command->test_id, command->owner_generation)) {
        iot_provisioning_runtime_http_unlock();
        return;
    }

    switch (command->wifi_event) {
    case IOT_PROV_WIFI_EVENT_CONNECTED:
        (void)iot_prov_wifi_phase_apply(
            &s_phase, IOT_PROV_WIFI_PHASE_EVENT_ASSOCIATED);
        break;

    case IOT_PROV_WIFI_EVENT_GOT_IP:
        if (iot_prov_wifi_phase_get(&s_phase) !=
            IOT_PROV_WIFI_PHASE_FINISHED) {
            if (iot_prov_wifi_phase_apply(
                    &s_phase, IOT_PROV_WIFI_PHASE_EVENT_GOT_IP) !=
                IOT_PROV_WIFI_PHASE_OK) {
                (void)iot_prov_wifi_phase_apply(
                    &s_phase, IOT_PROV_WIFI_PHASE_EVENT_ASSOCIATED);
                (void)iot_prov_wifi_phase_apply(
                    &s_phase, IOT_PROV_WIFI_PHASE_EVENT_GOT_IP);
            }
        }
        s_wifi_passed = true;
        finished = true;
        break;

    case IOT_PROV_WIFI_EVENT_DISCONNECTED:
    {
        bool noted;

        timeout_error = command->wifi_error != IOT_PROV_OK
                            ? command->wifi_error
                            : IOT_PROV_ERR_INTERNAL;
        iot_provisioning_runtime_http_unlock();
        noted = note_wifi_failure(command->test_id, timeout_error);
        release_provision_state(!noted);
        return;
    }

    case IOT_PROV_WIFI_EVENT_NONE:
        break;
    }

    if (finished) {
        iot_http_adapter_t *adapter =
            iot_provisioning_runtime_http_adapter();

        if (adapter != NULL) {
            (void)iot_prov_note_wifi_result(
                iot_http_adapter_session(adapter), command->test_id,
                worker_now_ms(), true, IOT_PROV_OK,
                IOT_PROV_FIELD_NONE);
        }
    }
    iot_provisioning_runtime_http_unlock();

    if (finished) {
        start_mqtt_test(command->test_id);
    }
}

static void handle_mqtt_event(const iot_prov_command_t *command)
{
    iot_http_adapter_t *adapter = iot_provisioning_runtime_http_adapter();

    if (!iot_provisioning_runtime_http_lock()) {
        return;
    }
    if (!iot_wifi_owner_event_is_current(
            &s_owner, command->test_id, command->owner_generation)) {
        iot_provisioning_runtime_http_unlock();
        return;
    }

    if (command->mqtt_event == IOT_PROV_MQTT_EVENT_CONNECTED) {
        if (adapter != NULL) {
            (void)iot_prov_note_mqtt_result(
                iot_http_adapter_session(adapter), command->test_id,
                worker_now_ms(), true, IOT_PROV_OK,
                IOT_PROV_FIELD_NONE);
        }
        s_mqtt_testing = false;
        s_mqtt_deadline_ms = 0U;
        iot_provisioning_runtime_http_unlock();
        (void)iot_provisioning_runtime_mqtt_stop();
        return;
    }

    iot_provisioning_runtime_http_unlock();
    {
        const bool noted = note_mqtt_failure(
            command->test_id, IOT_PROV_ERR_MQTT_CONNECT_FAILED);

        release_provision_state(!noted);
    }
}

static void handle_timer_tick(void)
{
    iot_prov_error_t timeout_error;
    char test_id[IOT_PROV_TEST_ID_MAX_LEN + 1];

    if (s_mqtt_testing) {
        char test_id[IOT_PROV_TEST_ID_MAX_LEN + 1];

        if (worker_now_ms() < s_mqtt_deadline_ms) {
            return;
        }
        if (!iot_provisioning_runtime_http_lock()) {
            return;
        }
        (void)snprintf(test_id, sizeof(test_id), "%s", s_active_test_id);
        iot_provisioning_runtime_http_unlock();
        if (test_id[0] != '\0') {
            const bool noted = note_mqtt_failure(
                test_id, IOT_PROV_ERR_MQTT_CONNECT_FAILED);

            release_provision_state(!noted);
        }
        return;
    }
    if (s_wifi_passed) {
        iot_http_adapter_t *adapter =
            iot_provisioning_runtime_http_adapter();
        iot_prov_status_t status;
        bool release_session = false;

        if (adapter == NULL) {
            return;
        }
        if (!iot_provisioning_runtime_http_lock()) {
            return;
        }
        if (iot_prov_get_status(iot_http_adapter_session(adapter),
                                worker_now_ms(), &status) == IOT_PROV_OK &&
            (status.state == IOT_PROV_STATE_WAITING ||
             status.state == IOT_PROV_STATE_TEST_FAILED ||
             status.state == IOT_PROV_STATE_ERROR)) {
            release_session = true;
        }
        iot_provisioning_runtime_http_unlock();
        if (release_session) {
            release_provision_state(false);
        }
        return;
    }
    if (worker_now_ms() < s_test_deadline_ms) {
        return;
    }
    if (!iot_provisioning_runtime_http_lock()) {
        return;
    }
    timeout_error = iot_prov_wifi_phase_timeout_error(&s_phase);
    (void)snprintf(test_id, sizeof(test_id), "%s", s_active_test_id);
    iot_provisioning_runtime_http_unlock();

    if (test_id[0] == '\0' || timeout_error == IOT_PROV_ERR_INVALID_STATE) {
        return;
    }
    {
        const bool noted = note_wifi_failure(test_id, timeout_error);

        release_provision_state(!noted);
    }
}

iot_prov_error_t iot_provisioning_runtime_worker_enqueue_test(
    const char *test_id,
    void *context)
{
    iot_prov_command_t command;

    (void)context;
    if (!s_accepting || s_queue == NULL || test_id == NULL) {
        return IOT_PROV_ERR_INVALID_STATE;
    }
    if (iot_prov_make_start_test(test_id, 0U, &command) !=
        IOT_PROV_COMMAND_OK) {
        return IOT_PROV_ERR_INTERNAL;
    }
    return post_command(&command, pdMS_TO_TICKS(10))
               ? IOT_PROV_OK
               : IOT_PROV_ERR_QUEUE_FULL;
}

iot_prov_error_t iot_provisioning_runtime_worker_cancel_test(
    const char *test_id,
    void *context)
{
    iot_prov_command_t command;
    uint32_t generation = 0U;

    (void)context;
    if (!s_accepting || s_queue == NULL) {
        return IOT_PROV_ERR_INVALID_STATE;
    }
    if (iot_provisioning_runtime_http_lock()) {
        if (iot_wifi_owner_is_provision(&s_owner)) {
            generation = s_owner_generation;
        }
        iot_provisioning_runtime_http_unlock();
    }
    if (iot_prov_make_cancel_test(test_id, generation, &command) !=
        IOT_PROV_COMMAND_OK) {
        return IOT_PROV_ERR_INTERNAL;
    }

    (void)xQueueReset(s_queue);
    return post_command(&command, pdMS_TO_TICKS(10))
               ? IOT_PROV_OK
               : IOT_PROV_ERR_QUEUE_FULL;
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    iot_prov_wifi_input_t input;
    iot_prov_wifi_event_output_t output;

    (void)arg;
    if (event_base != WIFI_EVENT) {
        return;
    }
    memset(&input, 0, sizeof(input));
    if (event_id == WIFI_EVENT_STA_CONNECTED) {
        input.type = IOT_PROV_WIFI_INPUT_CONNECTED;
    } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = event_data;

        input.type = IOT_PROV_WIFI_INPUT_DISCONNECTED;
        input.reason = (uint8_t)event->reason;
    } else {
        return;
    }

    if (!iot_provisioning_runtime_http_lock()) {
        return;
    }
    if (iot_wifi_owner_is_provision(&s_owner) &&
        iot_prov_wifi_event_build(s_active_test_id, s_owner_generation,
                                   &input, &output) ==
            IOT_PROV_WIFI_EVENT_ADAPTER_OK) {
        (void)post_command(&output.command, pdMS_TO_TICKS(10));
    }
    iot_provisioning_runtime_http_unlock();
}

static void ip_event_handler(void *arg, esp_event_base_t event_base,
                             int32_t event_id, void *event_data)
{
    iot_prov_wifi_input_t input = {
        .type = IOT_PROV_WIFI_INPUT_GOT_IP,
    };
    iot_prov_wifi_event_output_t output;

    (void)arg;
    (void)event_data;
    if (event_base != IP_EVENT || event_id != IP_EVENT_STA_GOT_IP) {
        return;
    }
    if (!iot_provisioning_runtime_http_lock()) {
        return;
    }
    if (iot_wifi_owner_is_provision(&s_owner) &&
        iot_prov_wifi_event_build(s_active_test_id, s_owner_generation,
                                   &input, &output) ==
            IOT_PROV_WIFI_EVENT_ADAPTER_OK) {
        (void)post_command(&output.command, pdMS_TO_TICKS(10));
    }
    iot_provisioning_runtime_http_unlock();
}

static void worker_task(void *arg)
{
    iot_prov_command_t command;

    (void)arg;
    for (;;) {
        bool stopping;
        bool current;

        if (xQueueReceive(s_queue, &command, portMAX_DELAY) != pdTRUE) {
            break;
        }
        if (!iot_provisioning_runtime_http_lock()) {
            memset(&command, 0, sizeof(command));
            break;
        }
        stopping = s_stopping;
        current = iot_provisioning_runtime_command_is_current(
            &command, &s_owner, s_active_test_id, s_owner_generation);
        iot_provisioning_runtime_http_unlock();

        if (stopping) {
            memset(&command, 0, sizeof(command));
            break;
        }
        if (!current) {
            memset(&command, 0, sizeof(command));
            continue;
        }

        switch (command.type) {
        case IOT_PROV_COMMAND_START_TEST:
            handle_start_test(&command);
            break;

        case IOT_PROV_COMMAND_CANCEL_TEST:
            release_provision_state(false);
            break;

        case IOT_PROV_COMMAND_WIFI_EVENT:
            handle_wifi_event(&command);
            break;

        case IOT_PROV_COMMAND_MQTT_EVENT:
            handle_mqtt_event(&command);
            break;

        case IOT_PROV_COMMAND_TIMER_TICK:
            handle_timer_tick();
            break;
        }
        memset(&command, 0, sizeof(command));
    }

    release_provision_state(s_stopping);
    s_task = NULL;
    (void)xSemaphoreGive(s_exit_sem);
    vTaskDelete(NULL);
}

esp_err_t iot_provisioning_runtime_worker_start(void)
{
    iot_http_adapter_t *adapter = iot_provisioning_runtime_http_adapter();
    esp_err_t ret;

    if (adapter == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_task != NULL || s_queue != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (iot_wifi_owner_init(&s_owner) != IOT_WIFI_OWNER_OK ||
        iot_recovery_quiesce_init(&s_quiesce) != IOT_RECOVERY_QUIESCE_OK ||
        iot_prov_wifi_phase_init(&s_phase) != IOT_PROV_WIFI_PHASE_OK) {
        return ESP_FAIL;
    }
    s_owner_generation = 0U;
    s_candidate_active = false;
    s_original_sta_valid = false;
    s_wifi_passed = false;
    s_mqtt_testing = false;
    s_mqtt_deadline_ms = 0U;
    s_timer_running = false;
    memset(s_active_test_id, 0, sizeof(s_active_test_id));
    memset(&s_original_sta_config, 0, sizeof(s_original_sta_config));

    s_queue = xQueueCreateStatic(
        IOT_PROV_COMMAND_QUEUE_CAPACITY, sizeof(iot_prov_command_t),
        (uint8_t *)s_queue_items, &s_queue_buffer);
    if (s_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (s_exit_sem == NULL) {
        s_exit_sem = xSemaphoreCreateBinaryStatic(&s_exit_buffer);
        if (s_exit_sem == NULL) {
            vQueueDelete(s_queue);
            s_queue = NULL;
            return ESP_ERR_NO_MEM;
        }
    }
    (void)xSemaphoreTake(s_exit_sem, 0);

    const esp_timer_create_args_t timer_args = {
        .callback = timer_callback,
        .arg = NULL,
        .name = "prov_timer",
    };
    ret = esp_timer_create(&timer_args, &s_timer);
    if (ret != ESP_OK) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        return ret;
    }

    ret = esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL,
        &s_wifi_handler);
    if (ret != ESP_OK) {
        goto fail;
    }
    s_wifi_handler_registered = true;

    ret = esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, ip_event_handler, NULL,
        &s_ip_handler);
    if (ret != ESP_OK) {
        goto fail;
    }
    s_ip_handler_registered = true;

    s_stopping = false;
    s_accepting = true;
    if (xTaskCreate(worker_task, "prov_worker", PROVISIONING_WORKER_STACK,
                    NULL, PROVISIONING_WORKER_PRIORITY, &s_task) != pdPASS) {
        s_accepting = false;
        ret = ESP_ERR_NO_MEM;
        goto fail;
    }
    return ESP_OK;

fail:
    s_accepting = false;
    if (s_ip_handler_registered) {
        (void)esp_event_handler_instance_unregister(
            IP_EVENT, IP_EVENT_STA_GOT_IP, s_ip_handler);
        s_ip_handler_registered = false;
    }
    if (s_wifi_handler_registered) {
        (void)esp_event_handler_instance_unregister(
            WIFI_EVENT, ESP_EVENT_ANY_ID, s_wifi_handler);
        s_wifi_handler_registered = false;
    }
    if (s_timer != NULL) {
        (void)esp_timer_delete(s_timer);
        s_timer = NULL;
    }
    vQueueDelete(s_queue);
    s_queue = NULL;
    return ret;
}

esp_err_t iot_provisioning_runtime_worker_stop(void)
{
    iot_prov_command_t stop_command;
    esp_err_t ret = ESP_OK;

    if (s_task == NULL && s_queue == NULL) {
        return ESP_OK;
    }
    if (iot_provisioning_runtime_http_lock()) {
        s_accepting = false;
        s_stopping = true;
        iot_provisioning_runtime_http_unlock();
    }

    stop_test_timer();
    if (s_ip_handler_registered) {
        (void)esp_event_handler_instance_unregister(
            IP_EVENT, IP_EVENT_STA_GOT_IP, s_ip_handler);
        s_ip_handler_registered = false;
    }
    if (s_wifi_handler_registered) {
        (void)esp_event_handler_instance_unregister(
            WIFI_EVENT, ESP_EVENT_ANY_ID, s_wifi_handler);
        s_wifi_handler_registered = false;
    }

    if (s_queue != NULL) {
        (void)xQueueReset(s_queue);
    }
    if (iot_prov_make_cancel_test(NULL, 0U, &stop_command) ==
        IOT_PROV_COMMAND_OK) {
        (void)post_command(&stop_command, pdMS_TO_TICKS(10));
    }
    if (s_exit_sem != NULL &&
        xSemaphoreTake(s_exit_sem, pdMS_TO_TICKS(5000)) != pdTRUE) {
        if (s_task != NULL) {
            vTaskDelete(s_task);
            s_task = NULL;
        }
        release_provision_state(true);
        ret = ESP_ERR_TIMEOUT;
    }

    if (s_timer != NULL) {
        (void)esp_timer_delete(s_timer);
        s_timer = NULL;
    }
    if (s_queue != NULL) {
        vQueueDelete(s_queue);
        s_queue = NULL;
    }
    s_stopping = false;
    s_accepting = false;
    return ret;
}

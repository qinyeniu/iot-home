#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "host_test_support.h"
#include "iot_rule_engine.h"

#define MAX_CAPTURED 32
#define MAX_PAYLOAD 1536

#define COND_TEMP_GT30 \
    "{\"all\":[{\"type\":\"metric\",\"device\":\"zb-941c\"," \
    "\"metric\":\"temperature\",\"operator\":\"gt\",\"value\":30}]}"
#define ACT_ON_ZB9F70 \
    "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"}]"

static int s_failures;

#define CHECK(condition) do {                                           \
    if (!(condition)) {                                                 \
        printf("CHECK failed: %s (%s:%d)\n", #condition, __FILE__,      \
               __LINE__);                                               \
        ++s_failures;                                                   \
    }                                                                   \
} while (0)

typedef struct {
    char topic[24];
    char payload[MAX_PAYLOAD];
} captured_publish_t;

static captured_publish_t s_pubs[MAX_CAPTURED];
static int s_pub_count;

static int s_cmd_count;
static bool s_cmd_result = true;
static uint16_t s_cmd_addr;
static char s_cmd_name[32];
static char s_cmd_payload[256];
static bool s_cmd_payload_null = true;
static char s_cmd_order[8][16];
static int s_cmd_order_count;

static iot_rule_metric_snapshot_t s_snapshot;
static uint16_t s_snapshot_addr;
static bool s_snapshot_valid;

static void capture_publish(const char *topic, const char *payload,
                            bool retained)
{
    (void)retained;
    if (s_pub_count >= MAX_CAPTURED) {
        return;
    }
    captured_publish_t *slot = &s_pubs[s_pub_count++];
    snprintf(slot->topic, sizeof(slot->topic), "%s", topic);
    snprintf(slot->payload, sizeof(slot->payload), "%s", payload);
}

static bool capture_command(uint16_t addr, const char *command,
                            const char *payload_json)
{
    s_cmd_count++;
    if (s_cmd_order_count < 8) {
        snprintf(s_cmd_order[s_cmd_order_count], sizeof(s_cmd_order[0]),
                 "%s", command);
        s_cmd_order_count++;
    }
    s_cmd_addr = addr;
    snprintf(s_cmd_name, sizeof(s_cmd_name), "%s", command);
    s_cmd_payload_null = payload_json == NULL;
    snprintf(s_cmd_payload, sizeof(s_cmd_payload), "%s",
             payload_json != NULL ? payload_json : "");
    return s_cmd_result;
}

static bool capture_metric(uint16_t addr, iot_rule_metric_snapshot_t *out)
{
    if (!s_snapshot_valid || addr != s_snapshot_addr) {
        return false;
    }
    *out = s_snapshot;
    return true;
}

static void reset_capture(void)
{
    memset(s_pubs, 0, sizeof(s_pubs));
    s_pub_count = 0;
    s_cmd_count = 0;
    s_cmd_result = true;
    s_cmd_addr = 0;
    s_cmd_name[0] = '\0';
    s_cmd_payload[0] = '\0';
    s_cmd_payload_null = true;
    memset(s_cmd_order, 0, sizeof(s_cmd_order));
    s_cmd_order_count = 0;
    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_snapshot_addr = 0;
    s_snapshot_valid = false;
}

static void engine_boot(void)
{
    host_test_reset();
    reset_capture();
    iot_rule_engine_callbacks_t callbacks = {
        .mqtt_publish = capture_publish,
        .command_exec = capture_command,
        .metric_get = capture_metric,
    };
    CHECK(iot_rule_engine_init(&callbacks) == ESP_OK);
}

static void engine_reload(void)
{
    iot_rule_engine_callbacks_t callbacks = {
        .mqtt_publish = capture_publish,
        .command_exec = capture_command,
        .metric_get = capture_metric,
    };
    CHECK(iot_rule_engine_init(&callbacks) == ESP_OK);
}

static void send_rule(const char *op, const char *rule_id, int version,
                      bool enabled, const char *conditions,
                      const char *actions)
{
    char buffer[1024];
    snprintf(buffer, sizeof(buffer),
             "{\"data\":{\"op\":\"%s\",\"rule\":{\"rule_id\":\"%s\","
             "\"version\":%d,\"enabled\":%s,\"priority\":0,"
             "\"scope\":\"gateway\",\"target\":\"gw-001\","
             "\"conditions\":%s,\"actions\":%s}}}",
             op, rule_id, version, enabled ? "true" : "false",
             conditions, actions);
    iot_rule_engine_handle_rule_set(buffer);
}

static void send_rule_priority(const char *rule_id, int priority,
                               const char *command)
{
    char actions[160];
    char buffer[1024];
    snprintf(actions, sizeof(actions),
             "[{\"type\":\"command\",\"device\":\"zb-9f70\","
             "\"command\":\"%s\"}]", command);
    snprintf(buffer, sizeof(buffer),
             "{\"data\":{\"op\":\"upsert\",\"rule\":{\"rule_id\":\"%s\","
             "\"version\":1,\"enabled\":true,\"priority\":%d,"
             "\"scope\":\"gateway\",\"target\":\"gw-001\","
             "\"conditions\":%s,\"actions\":%s}}}",
             rule_id, priority, COND_TEMP_GT30, actions);
    iot_rule_engine_handle_rule_set(buffer);
}

static void seed_rule_nvs(const char *key, const char *rule_id, int version)
{
    char json[512];
    snprintf(json, sizeof(json),
             "{\"rule_id\":\"%s\",\"version\":%d,\"enabled\":true,"
             "\"priority\":0,\"scope\":\"gateway\",\"target\":\"gw-001\","
             "\"conditions\":%s,\"actions\":%s}",
             rule_id, version, COND_TEMP_GT30, ACT_ON_ZB9F70);
    host_test_nvs_seed(key, json);
}

static void send_metric_rule(const char *rule_id, const char *metric,
                             const char *operator, double value)
{
    char conditions[192];
    char buffer[640];
    snprintf(conditions, sizeof(conditions),
             "{\"all\":[{\"type\":\"metric\",\"device\":\"zb-941c\","
             "\"metric\":\"%s\",\"operator\":\"%s\",\"value\":%g}]}",
             metric, operator, value);
    snprintf(buffer, sizeof(buffer),
             "{\"data\":{\"op\":\"upsert\",\"rule\":{\"rule_id\":\"%s\","
             "\"version\":1,\"enabled\":true,\"priority\":0,"
             "\"scope\":\"gateway\",\"target\":\"gw-001\","
             "\"conditions\":%s,\"actions\":%s}}}",
             rule_id, conditions, ACT_ON_ZB9F70);
    iot_rule_engine_handle_rule_set(buffer);
}

static const captured_publish_t *find_publish(const char *topic)
{
    for (int i = s_pub_count - 1; i >= 0; --i) {
        if (strcmp(s_pubs[i].topic, topic) == 0) {
            return &s_pubs[i];
        }
    }
    return NULL;
}

static int count_publish(const char *topic)
{
    int count = 0;
    for (int i = 0; i < s_pub_count; ++i) {
        if (strcmp(s_pubs[i].topic, topic) == 0) {
            count++;
        }
    }
    return count;
}

static cJSON *publish_json(const char *topic)
{
    const captured_publish_t *publish = find_publish(topic);
    if (publish == NULL) {
        return NULL;
    }
    return cJSON_Parse(publish->payload);
}

static void expect_ack(const char *expected_status)
{
    cJSON *ack = publish_json("rule/ack");
    CHECK(ack != NULL);
    if (ack == NULL) {
        return;
    }
    const cJSON *status = cJSON_GetObjectItem(ack, "status");
    CHECK(cJSON_IsString(status));
    if (cJSON_IsString(status)) {
        CHECK(strcmp(status->valuestring, expected_status) == 0);
    }
    cJSON_Delete(ack);
}

static void set_temperature(uint16_t addr, float value)
{
    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_snapshot.addr = addr;
    s_snapshot.temperature = value;
    s_snapshot_addr = addr;
    s_snapshot_valid = true;
}

static void test_init_requires_callbacks(void)
{
    host_test_reset();
    CHECK(iot_rule_engine_init(NULL) == ESP_ERR_INVALID_ARG);
}

static void test_empty_store(void)
{
    engine_boot();
    CHECK(iot_rule_engine_ready());
    CHECK(iot_rule_engine_count() == 0);
    CHECK(host_test_nvs_key_count() == 0);
}

static void test_upsert_and_first_fire(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-temp", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);

    CHECK(iot_rule_engine_count() == 1);
    CHECK(host_test_nvs_key_count() == 1);
    expect_ack(IOT_RULE_ACK_ACTIVE);

    set_temperature(0x941c, 31.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(s_cmd_count == 1);
    CHECK(s_cmd_addr == 0x9f70);
    CHECK(strcmp(s_cmd_name, "on") == 0);
    CHECK(s_cmd_payload_null);

    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *status = cJSON_GetObjectItem(event, "status");
        const cJSON *condition =
            cJSON_GetObjectItem(event, "trigger_condition");
        const cJSON *metric =
            condition != NULL ? cJSON_GetObjectItem(condition, "metric")
                              : NULL;
        const cJSON *results = cJSON_GetObjectItem(event, "results");
        const cJSON *first =
            results != NULL ? cJSON_GetArrayItem(results, 0) : NULL;
        const cJSON *accepted =
            first != NULL ? cJSON_GetObjectItem(first, "accepted") : NULL;

        CHECK(cJSON_IsString(status) &&
              strcmp(status->valuestring, "dispatched") == 0);
        CHECK(cJSON_IsString(metric) &&
              strcmp(metric->valuestring, "temperature") == 0);
        CHECK(cJSON_IsTrue(accepted));
        cJSON_Delete(event);
    }

    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);

    host_test_set_now_ms(31000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);
}

static void test_below_threshold_does_not_fire(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-cool", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);

    set_temperature(0x941c, 20.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);
    CHECK(count_publish("rule_event") == 0);
}

static void test_payload_is_forwarded(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-relay", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\","
        "\"command\":\"relay\",\"payload\":{\"value\":1}}]");

    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(s_cmd_count == 1);
    CHECK(strcmp(s_cmd_name, "relay") == 0);
    CHECK(!s_cmd_payload_null);
    CHECK(strcmp(s_cmd_payload, "{\"value\":1}") == 0);
}

static void test_partial_when_one_action_rejected(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-mixed", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\","
        "\"command\":\"relay\",\"payload\":{\"value\":1}},"
        "{\"type\":\"alert\",\"level\":\"warn\",\"message\":\"hot\"}]");

    s_cmd_result = false;
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(s_cmd_count == 1);
    CHECK(count_publish("alert") == 1);
    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *status = cJSON_GetObjectItem(event, "status");
        const cJSON *results = cJSON_GetObjectItem(event, "results");
        CHECK(cJSON_IsString(status) &&
              strcmp(status->valuestring, "partial") == 0);
        CHECK(cJSON_GetArraySize(results) == 2);
        cJSON_Delete(event);
    }
}

static void test_any_condition_reports_first_match(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-any", 1, true,
        "{\"any\":["
        "{\"type\":\"metric\",\"device\":\"zb-941c\","
        "\"metric\":\"temperature\",\"operator\":\"gt\",\"value\":100},"
        "{\"type\":\"metric\",\"device\":\"zb-941c\","
        "\"metric\":\"humidity\",\"operator\":\"gt\",\"value\":50}]}",
        ACT_ON_ZB9F70);

    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_snapshot.addr = 0x941c;
    s_snapshot.temperature = 20.0f;
    s_snapshot.humidity = 60.0f;
    s_snapshot_addr = 0x941c;
    s_snapshot_valid = true;
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(s_cmd_count == 1);
    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *condition =
            cJSON_GetObjectItem(event, "trigger_condition");
        const cJSON *metric =
            condition != NULL ? cJSON_GetObjectItem(condition, "metric")
                              : NULL;
        CHECK(cJSON_IsString(metric) &&
              strcmp(metric->valuestring, "humidity") == 0);
        cJSON_Delete(event);
    }
}

static void test_disable_and_enable(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-toggle", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    send_rule(IOT_RULE_OP_DISABLE, "rule-toggle", 1, false,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    expect_ack("disabled");

    set_temperature(0x941c, 40.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);

    send_rule(IOT_RULE_OP_ENABLE, "rule-toggle", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    expect_ack(IOT_RULE_ACK_ACTIVE);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
}

static void test_delete(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-del", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    CHECK(iot_rule_engine_count() == 1);

    send_rule(IOT_RULE_OP_DELETE, "rule-del", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    expect_ack(IOT_RULE_ACK_DELETED);
    CHECK(iot_rule_engine_count() == 0);
    CHECK(host_test_nvs_key_count() == 0);

    set_temperature(0x941c, 40.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);
}

static void test_delete_minimal_payload_without_memory_slot(void)
{
    engine_boot();
    seed_rule_nvs("rule_5", "rule-ghost", 2);
    CHECK(iot_rule_engine_count() == 0);
    CHECK(host_test_nvs_key_count() == 1);
    reset_capture();

    iot_rule_engine_handle_rule_set(
        "{\"data\":{\"op\":\"delete\",\"rule\":{\"rule_id\":\"rule-ghost\","
        "\"version\":2}}}");

    expect_ack(IOT_RULE_ACK_DELETED);
    CHECK(iot_rule_engine_count() == 0);
    CHECK(host_test_nvs_key_count() == 0);
}

static void test_delete_removes_duplicate_rule_copies(void)
{
    host_test_reset();
    reset_capture();
    seed_rule_nvs("rule_0", "rule-dup", 1);
    seed_rule_nvs("rule_3", "rule-dup", 2);
    engine_reload();

    CHECK(iot_rule_engine_count() == 1);
    CHECK(host_test_nvs_key_count() == 1);

    send_rule(IOT_RULE_OP_DELETE, "rule-dup", 2, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    expect_ack(IOT_RULE_ACK_DELETED);
    CHECK(iot_rule_engine_count() == 0);
    CHECK(host_test_nvs_key_count() == 0);
}

static void test_duplicate_rules_do_not_double_fire(void)
{
    host_test_reset();
    reset_capture();
    seed_rule_nvs("rule_0", "rule-dupfire", 1);
    seed_rule_nvs("rule_4", "rule-dupfire", 1);
    engine_reload();

    CHECK(iot_rule_engine_count() == 1);
    set_temperature(0x941c, 40.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
}

static void test_delete_nvs_error_reports_error(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-nvserr", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    CHECK(host_test_nvs_key_count() == 1);
    reset_capture();

    host_test_nvs_fail_erase(1);
    send_rule(IOT_RULE_OP_DELETE, "rule-nvserr", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    expect_ack(IOT_RULE_ACK_ERROR);
    CHECK(iot_rule_engine_count() == 0);
    CHECK(host_test_nvs_key_count() == 1);
}

static void test_version_conflict(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-ver", 2, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    send_rule(IOT_RULE_OP_UPSERT, "rule-ver", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);

    expect_ack(IOT_RULE_ACK_CONFLICT);
    CHECK(iot_rule_engine_count() == 1);
    CHECK(host_test_nvs_key_count() == 1);
}

static void test_cache_limit(void)
{
    engine_boot();
    char rule_id[32];
    for (int i = 0; i < IOT_RULE_MAX_RULES; ++i) {
        snprintf(rule_id, sizeof(rule_id), "rule-%02d", i);
        send_rule(IOT_RULE_OP_UPSERT, rule_id, 1, true,
                  COND_TEMP_GT30, ACT_ON_ZB9F70);
    }
    CHECK(iot_rule_engine_count() == IOT_RULE_MAX_RULES);

    send_rule(IOT_RULE_OP_UPSERT, "rule-overflow", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    expect_ack(IOT_RULE_ACK_ERROR);
    CHECK(iot_rule_engine_count() == IOT_RULE_MAX_RULES);
}

static void test_persistence_across_reload(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-persist", 3, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    CHECK(host_test_nvs_key_count() == 1);

    reset_capture();
    engine_reload();
    CHECK(iot_rule_engine_count() == 1);

    set_temperature(0x941c, 33.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
}

static void test_clear_all(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-clear", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);
    CHECK(iot_rule_engine_count() == 1);

    CHECK(iot_rule_engine_clear_all() == ESP_OK);
    CHECK(iot_rule_engine_count() == 0);
    CHECK(host_test_nvs_key_count() == 0);
}

static void test_invalid_rule_set_is_ignored(void)
{
    engine_boot();
    iot_rule_engine_handle_rule_set(NULL);
    iot_rule_engine_handle_rule_set("{not-json");
    iot_rule_engine_handle_rule_set("{\"data\":{\"op\":\"upsert\"}}");
    iot_rule_engine_handle_rule_set(
        "{\"data\":{\"op\":\"upsert\",\"rule\":{\"rule_id\":\"x\"}}}");

    CHECK(iot_rule_engine_count() == 0);
    CHECK(count_publish("rule/ack") == 0);
}

static void test_empty_all_never_matches(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-empty", 1, true,
              "{\"all\":[]}", ACT_ON_ZB9F70);

    set_temperature(0x941c, 99.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);
}

static void test_onoff_requires_valid_flag(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-onoff", 1, true,
        "{\"all\":[{\"type\":\"metric\",\"device\":\"zb-941c\","
        "\"metric\":\"on_off\",\"operator\":\"eq\",\"value\":1}]}",
        ACT_ON_ZB9F70);

    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_snapshot.addr = 0x941c;
    s_snapshot.onoff = 1;
    s_snapshot.onoff_valid = 0;
    s_snapshot_addr = 0x941c;
    s_snapshot_valid = true;
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);

    s_snapshot.onoff_valid = 1;
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
}

static void test_device_status_condition(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-online", 1, true,
        "{\"all\":[{\"type\":\"device_status\",\"device\":\"zb-941c\"}]}",
        ACT_ON_ZB9F70);

    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);

    set_temperature(0x941c, 20.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
}

static void test_all_metric_kinds(void)
{
    engine_boot();
    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_snapshot.addr = 0x941c;
    s_snapshot.temperature = 25.0f;
    s_snapshot.humidity = 50.0f;
    s_snapshot.lux = 300.0f;
    s_snapshot.pressure = 1013.0f;
    s_snapshot.eco2_ppm = 800;
    s_snapshot.tvoc_ppb = 200;
    s_snapshot.occupancy = 1;
    s_snapshot.radar_state = 1;
    s_snapshot_addr = 0x941c;
    s_snapshot_valid = true;

    send_metric_rule("rule-lux", IOT_RULE_METRIC_LUX, "gt", 100);
    send_metric_rule("rule-press", IOT_RULE_METRIC_PRESSURE, "gt", 1000);
    send_metric_rule("rule-eco2", IOT_RULE_METRIC_ECO2, "gt", 500);
    send_metric_rule("rule-tvoc", IOT_RULE_METRIC_TVOC, "gt", 100);
    send_metric_rule("rule-occ", IOT_RULE_METRIC_OCCUPANCY, "gt", 0);
    send_metric_rule("rule-radar", IOT_RULE_METRIC_RADAR, "gt", 0);
    CHECK(iot_rule_engine_count() == 6);

    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 6);
}

static void test_comparison_operators(void)
{
    engine_boot();
    set_temperature(0x941c, 30.0f);
    send_metric_rule("rule-cmp-eq", IOT_RULE_METRIC_TEMP, "eq", 30);
    send_metric_rule("rule-cmp-ne", IOT_RULE_METRIC_TEMP, "ne", 31);
    send_metric_rule("rule-cmp-ge", IOT_RULE_METRIC_TEMP, "ge", 30);
    send_metric_rule("rule-cmp-lt", IOT_RULE_METRIC_TEMP, "lt", 31);
    send_metric_rule("rule-cmp-le", IOT_RULE_METRIC_TEMP, "le", 30);
    send_rule(IOT_RULE_OP_UPSERT, "rule-cmp-default", 1, true,
              "{\"all\":[{\"device\":\"zb-941c\","
              "\"metric\":\"temperature\",\"value\":30}]}",
              ACT_ON_ZB9F70);
    send_rule(IOT_RULE_OP_UPSERT, "rule-time", 1, true,
              "{\"all\":[{\"type\":\"time_window\"}]}",
              ACT_ON_ZB9F70);
    send_rule(IOT_RULE_OP_UPSERT, "rule-nometric", 1, true,
              "{\"all\":[{\"type\":\"metric\",\"device\":\"zb-941c\","
              "\"operator\":\"gt\",\"value\":1}]}",
              ACT_ON_ZB9F70);
    CHECK(iot_rule_engine_count() == 8);

    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 6);
}

static void test_priority_orders_actions(void)
{
    engine_boot();
    send_rule_priority("rule-low", 10, "off");
    send_rule_priority("rule-high", 100, "on");

    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(s_cmd_count == 2);
    CHECK(s_cmd_order_count == 2);
    CHECK(strcmp(s_cmd_order[0], "on") == 0);
    CHECK(strcmp(s_cmd_order[1], "off") == 0);
}

static void test_full_device_id_is_accepted(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-full-id", 1, true,
        "{\"all\":[{\"type\":\"metric\",\"device\":\"gw-001-zb-941c\","
        "\"metric\":\"temperature\",\"operator\":\"gt\",\"value\":30}]}",
        "[{\"type\":\"command\",\"device\":\"gw-001-zb-9f70\","
        "\"command\":\"on\"}]");

    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
    CHECK(s_cmd_addr == 0x9f70);
}

static void test_trigger_device_uses_condition_device(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-trigger-device", 1, true,
              COND_TEMP_GT30, ACT_ON_ZB9F70);

    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x9f70);

    CHECK(s_cmd_count == 1);
    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *trigger = cJSON_GetObjectItem(event, "trigger_device");
        CHECK(cJSON_IsString(trigger) &&
              strcmp(trigger->valuestring, "zb-941c") == 0);
        cJSON_Delete(event);
    }
}

static void test_malformed_device_id_is_rejected(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-bad-cond", 1, true,
        "{\"all\":[{\"type\":\"metric\",\"device\":\"xzb-941c\","
        "\"metric\":\"temperature\",\"operator\":\"gt\",\"value\":30}]}",
        ACT_ON_ZB9F70);
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);
    CHECK(count_publish("rule_event") == 0);

    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-bad-action", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f7\","
        "\"command\":\"on\"}]");
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);
}

static void test_delay_defers_following_command_once(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-once", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(s_cmd_count == 1);
    CHECK(s_cmd_order_count == 1);
    CHECK(strcmp(s_cmd_order[0], "on") == 0);
    CHECK(count_publish("rule_event") == 1);

    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *status = cJSON_GetObjectItem(event, "status");
        const cJSON *deferred = cJSON_GetObjectItem(event, "deferred_actions");
        const cJSON *actions = cJSON_GetObjectItem(event, "actions");
        const cJSON *results = cJSON_GetObjectItem(event, "results");
        const cJSON *delay_result =
            results != NULL ? cJSON_GetArrayItem(results, 1) : NULL;
        const cJSON *accepted =
            delay_result != NULL
                ? cJSON_GetObjectItem(delay_result, "accepted")
                : NULL;
        CHECK(cJSON_IsString(status) &&
              strcmp(status->valuestring, "dispatched") == 0);
        CHECK(cJSON_IsNumber(deferred) && deferred->valueint == 1);
        CHECK(cJSON_GetArraySize(actions) == 2);
        CHECK(cJSON_GetArraySize(results) == 2);
        CHECK(cJSON_IsTrue(accepted));
        cJSON_Delete(event);
    }

    host_test_advance_ms(59999);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 1);

    host_test_advance_ms(1);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
    CHECK(s_cmd_order_count == 2);
    CHECK(strcmp(s_cmd_order[1], "off") == 0);
    CHECK(count_publish("rule_event") == 2);

    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
}

static void test_pending_safe_off_survives_reboot(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-reboot-safe", 1, true,
        COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
    CHECK(host_test_nvs_key_count() == 3);

    engine_reload();
    iot_rule_engine_tick();

    CHECK(s_cmd_count == 2);
    CHECK(strcmp(s_cmd_name, "off") == 0);
    CHECK(host_test_nvs_key_count() == 2);

    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
}

static void test_pending_unsafe_command_not_replayed_after_reboot(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-reboot-unsafe", 1, true,
        COND_TEMP_GT30,
        "[{\"type\":\"alert\",\"level\":\"info\",\"message\":\"start\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);
    CHECK(host_test_nvs_key_count() == 3);

    engine_reload();
    iot_rule_engine_tick();

    CHECK(s_cmd_count == 0);
    CHECK(host_test_nvs_key_count() == 2);
}

static void test_recovered_off_retries_until_accepted(void)
{
    engine_boot();
    host_test_nvs_seed(
        "dly_0",
        "{\"rule_id\":\"rule-off-retry\",\"version\":1,"
        "\"trigger_addr\":40000,"
        "\"actions\":[{\"type\":\"command\",\"device\":\"zb-9f70\","
        "\"command\":\"off\",\"payload\":{}}]}");
    s_cmd_result = false;

    engine_reload();
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 1);
    CHECK(strcmp(s_cmd_name, "off") == 0);
    CHECK(host_test_nvs_key_count() == 1);

    host_test_advance_ms(29999);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 1);

    host_test_advance_ms(1);
    s_cmd_result = true;
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
    CHECK(host_test_nvs_key_count() == 0);

    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
}

static void test_delayed_persist_failure_is_reported(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-persist-fail", 1, true,
        COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    char key[16];
    char value[8];
    for (int i = 0; i < 23; ++i) {
        snprintf(key, sizeof(key), "fill%02d", i);
        snprintf(value, sizeof(value), "x");
        host_test_nvs_seed(key, value);
    }

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(s_cmd_count == 1);
    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *results = cJSON_GetObjectItem(event, "results");
        const cJSON *delay_result =
            results != NULL ? cJSON_GetArrayItem(results, 1) : NULL;
        const cJSON *error =
            delay_result != NULL
                ? cJSON_GetObjectItem(delay_result, "error")
                : NULL;
        CHECK(cJSON_IsString(error) &&
              strcmp(error->valuestring, "persist_failed") == 0);
        cJSON_Delete(event);
    }

    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 1);
}

static void test_corrupted_delayed_entry_is_dropped(void)
{
    engine_boot();
    host_test_nvs_seed("dly_0", "not-json");

    engine_reload();
    CHECK(host_test_nvs_key_count() == 0);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 0);
}

static void test_recovered_alert_only_chain_is_applied(void)
{
    engine_boot();
    host_test_nvs_seed(
        "dly_0",
        "{\"rule_id\":\"rule-alert-recover\",\"version\":2,"
        "\"trigger_addr\":40000,"
        "\"actions\":[{\"type\":\"alert\",\"level\":\"warn\","
        "\"message\":\"recovered\"}]}");

    engine_reload();
    CHECK(host_test_nvs_key_count() == 1);
    iot_rule_engine_tick();

    CHECK(s_cmd_count == 0);
    CHECK(count_publish("alert") == 1);
    CHECK(host_test_nvs_key_count() == 0);
}

static void test_malformed_recovered_actions_are_dropped(void)
{
    engine_boot();
    host_test_nvs_seed(
        "dly_0",
        "{\"rule_id\":\"rule-bad-action\",\"version\":1,"
        "\"trigger_addr\":40000,\"actions\":[42]}");
    host_test_nvs_seed(
        "dly_1",
        "{\"rule_id\":\"rule-nested-delay\",\"version\":1,"
        "\"trigger_addr\":40000,"
        "\"actions\":[{\"type\":\"delay\",\"delay_ms\":1}]}");

    engine_reload();
    CHECK(host_test_nvs_key_count() == 0);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 0);
    CHECK(count_publish("alert") == 0);
}

static void test_clear_all_erases_pending_delay(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-clear", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
    CHECK(host_test_nvs_key_count() == 3);

    CHECK(iot_rule_engine_clear_all() == ESP_OK);
    CHECK(host_test_nvs_key_count() == 0);
    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 1);
}

static void test_invalid_delay_is_rejected(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-invalid", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"delay\",\"delay_ms\":0},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(s_cmd_count == 0);
    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *status = cJSON_GetObjectItem(event, "status");
        const cJSON *results = cJSON_GetObjectItem(event, "results");
        const cJSON *delay_result =
            results != NULL ? cJSON_GetArrayItem(results, 0) : NULL;
        const cJSON *accepted =
            delay_result != NULL
                ? cJSON_GetObjectItem(delay_result, "accepted")
                : NULL;
        const cJSON *error =
            delay_result != NULL
                ? cJSON_GetObjectItem(delay_result, "error")
                : NULL;
        CHECK(cJSON_IsString(status) &&
              strcmp(status->valuestring, "failed") == 0);
        CHECK(cJSON_IsFalse(accepted));
        CHECK(cJSON_IsString(error) &&
              strcmp(error->valuestring, "invalid_delay") == 0);
        cJSON_Delete(event);
    }

    host_test_advance_ms(3600000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 0);
}

static void test_pending_delay_suppresses_retrigger(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-dedupe", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);

    host_test_advance_ms(30000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
    CHECK(count_publish("rule_event") == 1);

    host_test_advance_ms(30000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
    CHECK(strcmp(s_cmd_order[1], "off") == 0);
}

static void test_delayed_rule_requires_clear_before_retrigger(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-rearm", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
    CHECK(strcmp(s_cmd_order[0], "on") == 0);

    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
    CHECK(strcmp(s_cmd_order[1], "off") == 0);

    /* Condition still true: delayed rule must stay latched. */
    host_test_advance_ms(3600000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);

    /* Condition clears: re-arm, but do not fire in the same cycle. */
    set_temperature(0x941c, 25.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);

    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 3);
    CHECK(strcmp(s_cmd_order[2], "on") == 0);
}

static void test_rearm_latch_survives_reboot(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-rearm-reboot", 1, true,
        COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
    CHECK(host_test_nvs_key_count() == 2);

    engine_reload();
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);

    set_temperature(0x941c, 25.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);
    CHECK(host_test_nvs_key_count() == 1);

    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 3);
}

static void test_identical_rule_replay_preserves_rearm_latch(void)
{
    engine_boot();
    const char *actions =
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]";
    send_rule(IOT_RULE_OP_UPSERT, "rule-delay-rearm-replay", 1, true,
              COND_TEMP_GT30, actions);

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
    CHECK(host_test_nvs_key_count() == 2);

    engine_reload();
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);

    send_rule(IOT_RULE_OP_UPSERT, "rule-delay-rearm-replay", 1, true,
              COND_TEMP_GT30, actions);
    expect_ack(IOT_RULE_ACK_ACTIVE);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);
    CHECK(host_test_nvs_key_count() == 2);

    set_temperature(0x941c, 25.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(host_test_nvs_key_count() == 1);
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 3);
}

static void test_reordered_rule_replay_preserves_rearm_latch(void)
{
    engine_boot();
    const char *actions =
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]";
    send_rule(IOT_RULE_OP_UPSERT, "rule-delay-rearm-replay-order", 1, true,
              COND_TEMP_GT30, actions);

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
    CHECK(host_test_nvs_key_count() == 2);

    engine_reload();
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);

    iot_rule_engine_handle_rule_set(
        "{\"data\":{\"op\":\"upsert\",\"rule\":{"
        "\"actions\":["
        "{\"command\":\"on\",\"type\":\"command\",\"device\":\"zb-9f70\"},"
        "{\"delay_ms\":60000,\"type\":\"delay\"},"
        "{\"device\":\"zb-9f70\",\"type\":\"command\",\"command\":\"off\"}],"
        "\"conditions\":{\"all\":[{\"value\":30,\"operator\":\"gt\","
        "\"metric\":\"temperature\",\"device\":\"zb-941c\","
        "\"type\":\"metric\"}]},"
        "\"target\":\"gw-001\",\"scope\":\"gateway\",\"priority\":0,"
        "\"enabled\":true,\"version\":1,"
        "\"rule_id\":\"rule-delay-rearm-replay-order\","
        "\"timezone\":null}}}");
    expect_ack(IOT_RULE_ACK_ACTIVE);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);
    CHECK(host_test_nvs_key_count() == 2);

    set_temperature(0x941c, 25.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(host_test_nvs_key_count() == 1);
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 3);
}

static void test_delete_erases_rearm_latch(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-rearm-delete", 1, true,
        COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(host_test_nvs_key_count() == 2);

    send_rule(IOT_RULE_OP_DELETE, "rule-delay-rearm-delete", 1, true,
              COND_TEMP_GT30, "[]");
    CHECK(host_test_nvs_key_count() == 0);
}

static void test_delete_reports_rearm_latch_nvs_error(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-rearm-delete-err", 1, true,
        COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(host_test_nvs_key_count() == 2);
    reset_capture();

    host_test_nvs_fail_erase_after(1);
    send_rule(IOT_RULE_OP_DELETE, "rule-delay-rearm-delete-err", 1, true,
              COND_TEMP_GT30, "[]");
    expect_ack(IOT_RULE_ACK_ERROR);
    CHECK(iot_rule_engine_count() == 0);
    CHECK(host_test_nvs_key_count() == 1);
}

static void test_upsert_erases_rearm_latch(void)
{
    engine_boot();
    const char *actions =
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]";
    send_rule(IOT_RULE_OP_UPSERT, "rule-delay-rearm-upsert", 1, true,
              COND_TEMP_GT30, actions);

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(host_test_nvs_key_count() == 2);

    send_rule(IOT_RULE_OP_UPSERT, "rule-delay-rearm-upsert", 2, true,
              COND_TEMP_GT30, actions);
    CHECK(host_test_nvs_key_count() == 1);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 3);
}

static void test_upsert_reports_rearm_latch_nvs_error(void)
{
    engine_boot();
    const char *actions =
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]";
    send_rule(IOT_RULE_OP_UPSERT, "rule-delay-rearm-upsert-err", 1, true,
              COND_TEMP_GT30, actions);

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(host_test_nvs_key_count() == 2);
    reset_capture();

    host_test_nvs_fail_erase(1);
    send_rule(IOT_RULE_OP_UPSERT, "rule-delay-rearm-upsert-err", 2, true,
              COND_TEMP_GT30, actions);
    expect_ack(IOT_RULE_ACK_ERROR);
    CHECK(iot_rule_engine_count() == 1);
    CHECK(host_test_nvs_key_count() == 2);
}

static void test_corrupt_and_orphan_rearm_keys_are_erased(void)
{
    host_test_reset();
    reset_capture();
    seed_rule_nvs("rule_0", "rule-latch-load", 1);
    host_test_nvs_seed("arm_0", "0");
    host_test_nvs_seed("arm_1", "not-1");
    host_test_nvs_seed("arm_5", "1");
    engine_reload();

    CHECK(iot_rule_engine_count() == 1);
    CHECK(host_test_nvs_key_count() == 1);
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
}

static void test_duplicate_rule_migrates_rearm_latch(void)
{
    host_test_reset();
    reset_capture();
    seed_rule_nvs("rule_0", "rule-dup-latch", 1);
    seed_rule_nvs("rule_3", "rule-dup-latch", 2);
    host_test_nvs_seed("arm_3", "1");
    engine_reload();

    CHECK(iot_rule_engine_count() == 1);
    CHECK(host_test_nvs_key_count() == 2);
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 0);

    set_temperature(0x941c, 25.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(host_test_nvs_key_count() == 1);
    set_temperature(0x941c, 35.0f);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
}

static void test_rearm_latch_persist_failure_keeps_memory_latch(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-rearm-full", 1, true,
        COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");
    char key[16];
    for (int i = 0; i < 22; ++i) {
        snprintf(key, sizeof(key), "fill%02d", i);
        host_test_nvs_seed(key, "x");
    }

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);
    CHECK(host_test_nvs_key_count() == 24);

    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);
}

static void test_non_delayed_rule_still_refires(void)
{
    engine_boot();
    send_rule(IOT_RULE_OP_UPSERT, "rule-level", 1, true, COND_TEMP_GT30,
              ACT_ON_ZB9F70);

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);

    host_test_advance_ms(30000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 2);
}

static void test_disable_cancels_pending_delay(void)
{
    engine_boot();
    const char *actions =
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]";
    send_rule(IOT_RULE_OP_UPSERT, "rule-delay-disable", 1, true,
              COND_TEMP_GT30, actions);

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);

    send_rule(IOT_RULE_OP_DISABLE, "rule-delay-disable", 2, false,
              COND_TEMP_GT30, actions);
    expect_ack("disabled");

    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 1);
}

static void test_delay_queue_limit_reports_error(void)
{
    engine_boot();
    const char *actions =
        "[{\"type\":\"delay\",\"delay_ms\":60000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]";
    for (int i = 0; i < 5; ++i) {
        char rule_id[24];
        snprintf(rule_id, sizeof(rule_id), "rule-queue-%d", i);
        send_rule(IOT_RULE_OP_UPSERT, rule_id, 1, true, COND_TEMP_GT30,
                  actions);
    }

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(count_publish("rule_event") == 5);
    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *rule_id = cJSON_GetObjectItem(event, "rule_id");
        const cJSON *status = cJSON_GetObjectItem(event, "status");
        const cJSON *results = cJSON_GetObjectItem(event, "results");
        const cJSON *delay_result =
            results != NULL ? cJSON_GetArrayItem(results, 0) : NULL;
        const cJSON *accepted =
            delay_result != NULL
                ? cJSON_GetObjectItem(delay_result, "accepted")
                : NULL;
        const cJSON *error =
            delay_result != NULL
                ? cJSON_GetObjectItem(delay_result, "error")
                : NULL;
        CHECK(cJSON_IsString(rule_id) &&
              strcmp(rule_id->valuestring, "rule-queue-4") == 0);
        CHECK(cJSON_IsString(status) &&
              strcmp(status->valuestring, "failed") == 0);
        CHECK(cJSON_IsFalse(accepted));
        CHECK(cJSON_IsString(error) &&
              strcmp(error->valuestring, "queue_full") == 0);
        cJSON_Delete(event);
    }

    host_test_advance_ms(60000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 4);

    iot_rule_engine_tick();
    CHECK(s_cmd_count == 4);
}

static void test_delayed_command_rejection_is_reported(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-reject", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":1000},"
        "{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"off\"}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);
    CHECK(s_cmd_count == 1);

    s_cmd_result = false;
    host_test_advance_ms(1000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 2);

    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *status = cJSON_GetObjectItem(event, "status");
        const cJSON *results = cJSON_GetObjectItem(event, "results");
        const cJSON *result =
            results != NULL ? cJSON_GetArrayItem(results, 0) : NULL;
        const cJSON *accepted =
            result != NULL ? cJSON_GetObjectItem(result, "accepted") : NULL;
        CHECK(cJSON_IsString(status) &&
              strcmp(status->valuestring, "failed") == 0);
        CHECK(cJSON_IsFalse(accepted));
        cJSON_Delete(event);
    }
}

static void test_delay_as_last_action_is_noop(void)
{
    engine_boot();
    send_rule(
        IOT_RULE_OP_UPSERT, "rule-delay-last", 1, true, COND_TEMP_GT30,
        "[{\"type\":\"command\",\"device\":\"zb-9f70\",\"command\":\"on\"},"
        "{\"type\":\"delay\",\"delay_ms\":1000}]");

    set_temperature(0x941c, 35.0f);
    host_test_set_now_ms(1000);
    iot_rule_engine_on_telemetry(0x941c);

    CHECK(s_cmd_count == 1);
    CHECK(strcmp(s_cmd_order[0], "on") == 0);
    cJSON *event = publish_json("rule_event");
    CHECK(event != NULL);
    if (event != NULL) {
        const cJSON *status = cJSON_GetObjectItem(event, "status");
        const cJSON *deferred = cJSON_GetObjectItem(event, "deferred_actions");
        CHECK(cJSON_IsString(status) &&
              strcmp(status->valuestring, "dispatched") == 0);
        CHECK(deferred == NULL);
        cJSON_Delete(event);
    }

    host_test_advance_ms(1000);
    iot_rule_engine_tick();
    CHECK(s_cmd_count == 1);
}

int main(void)
{
    test_init_requires_callbacks();
    test_empty_store();
    test_upsert_and_first_fire();
    test_below_threshold_does_not_fire();
    test_payload_is_forwarded();
    test_partial_when_one_action_rejected();
    test_any_condition_reports_first_match();
    test_disable_and_enable();
    test_delete();
    test_delete_minimal_payload_without_memory_slot();
    test_delete_removes_duplicate_rule_copies();
    test_duplicate_rules_do_not_double_fire();
    test_delete_nvs_error_reports_error();
    test_version_conflict();
    test_cache_limit();
    test_persistence_across_reload();
    test_clear_all();
    test_invalid_rule_set_is_ignored();
    test_empty_all_never_matches();
    test_onoff_requires_valid_flag();
    test_device_status_condition();
    test_all_metric_kinds();
    test_comparison_operators();
    test_priority_orders_actions();
    test_full_device_id_is_accepted();
    test_trigger_device_uses_condition_device();
    test_malformed_device_id_is_rejected();
    test_delay_defers_following_command_once();
    test_pending_safe_off_survives_reboot();
    test_recovered_off_retries_until_accepted();
    test_pending_unsafe_command_not_replayed_after_reboot();
    test_delayed_persist_failure_is_reported();
    test_corrupted_delayed_entry_is_dropped();
    test_recovered_alert_only_chain_is_applied();
    test_malformed_recovered_actions_are_dropped();
    test_clear_all_erases_pending_delay();
    test_invalid_delay_is_rejected();
    test_pending_delay_suppresses_retrigger();
    test_delayed_rule_requires_clear_before_retrigger();
    test_rearm_latch_survives_reboot();
    test_identical_rule_replay_preserves_rearm_latch();
    test_reordered_rule_replay_preserves_rearm_latch();
    test_delete_erases_rearm_latch();
    test_delete_reports_rearm_latch_nvs_error();
    test_upsert_erases_rearm_latch();
    test_upsert_reports_rearm_latch_nvs_error();
    test_corrupt_and_orphan_rearm_keys_are_erased();
    test_duplicate_rule_migrates_rearm_latch();
    test_rearm_latch_persist_failure_keeps_memory_latch();
    test_non_delayed_rule_still_refires();
    test_disable_cancels_pending_delay();
    test_delay_queue_limit_reports_error();
    test_delayed_command_rejection_is_reported();
    test_delay_as_last_action_is_noop();

    if (s_failures != 0) {
        printf("%d checks failed\n", s_failures);
        return 1;
    }
    printf("all rule engine checks passed\n");
    return 0;
}

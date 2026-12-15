/*
 * IoT-Home gateway rule engine implementation.
 *
 * Storage: each cached rule is a JSON string stored under gwrules/rule_{i}.
 * Evaluation: on every telemetry update, enabled rules are scanned and their
 * conditions are matched against the latest node snapshot.
 *
 * The engine is single-threaded: all public functions are called from
 * zb_forward_task(), so no locking is required.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "cJSON.h"

#include "iot_rule_engine.h"

#define IOT_RULE_TAG "rule-engine"

/* NVS key prefix + index suffix. */
#define IOT_RULE_NVS_KEY_PREFIX   "rule_"
#define IOT_RULE_NVS_KEY_MAX_LEN  8
#define IOT_RULE_DELAYED_NVS_KEY_PREFIX "dly_"
#define IOT_RULE_DELAYED_NVS_KEY_MAX_LEN 8
#define IOT_RULE_LATCH_NVS_KEY_PREFIX "arm_"
#define IOT_RULE_LATCH_NVS_KEY_MAX_LEN 8

/* Cooldown between identical rule firings (ms). */
#define IOT_RULE_COOLDOWN_MS      30000

/* Bounded delayed-action queue. One pending chain per rule at most. */
#define IOT_RULE_MAX_DELAYED       4
#define IOT_RULE_MAX_DELAY_MS      86400000U
#define IOT_RULE_RETRY_MS          30000U

/* Internal cached rule entry. */
typedef struct {
    bool used;
    char json[IOT_RULE_MAX_JSON_LEN + 1];
    /* Parsed scalar fields kept in sync with json for fast evaluation. */
    char rule_id[64];
    uint32_t version;
    bool enabled;
    int32_t priority;
    char scope[16];
    char target[64];
    /* Cooldown tracking. */
    bool last_fired_valid;
    uint32_t last_fired_ms;
    /* Delayed chains fire once per condition episode. */
    bool wait_for_clear;
} iot_rule_entry_t;

typedef struct {
    bool used;
    char rule_id[64];
    uint32_t version;
    uint16_t trigger_addr;
    uint32_t due_ms;
    char actions_json[IOT_RULE_MAX_JSON_LEN + 1];
    bool recovered;
} iot_rule_delayed_t;

static const char *TAG = IOT_RULE_TAG;

static bool s_ready = false;
static iot_rule_engine_callbacks_t s_cb;
static iot_rule_entry_t s_rules[IOT_RULE_MAX_RULES];
static iot_rule_delayed_t s_delayed[IOT_RULE_MAX_DELAYED];
static portMUX_TYPE s_delayed_lock = portMUX_INITIALIZER_UNLOCKED;

/* ----------------------- NVS helpers ----------------------- */

static void rule_nvs_key(uint8_t index, char *out, size_t size)
{
    snprintf(out, size, "%s%u", IOT_RULE_NVS_KEY_PREFIX, (unsigned)index);
}

static void rule_latch_nvs_key(uint8_t index, char *out, size_t size)
{
    snprintf(out, size, "%s%u", IOT_RULE_LATCH_NVS_KEY_PREFIX,
             (unsigned)index);
}

static esp_err_t rule_nvs_save(const iot_rule_entry_t *rule, uint8_t index)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(IOT_RULE_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    char key[IOT_RULE_NVS_KEY_MAX_LEN];
    rule_nvs_key(index, key, sizeof(key));
    if (rule->used) {
        err = nvs_set_str(handle, key, rule->json);
    } else {
        err = nvs_erase_key(handle, key);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
    }
    if (err == ESP_OK) {
        char latch_key[IOT_RULE_LATCH_NVS_KEY_MAX_LEN];
        rule_latch_nvs_key(index, latch_key, sizeof(latch_key));
        err = nvs_erase_key(handle, latch_key);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

static void rule_nvs_load_all(void)
{
    nvs_handle_t handle;
    if (nvs_open(IOT_RULE_NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
        char key[IOT_RULE_NVS_KEY_MAX_LEN];
        rule_nvs_key(i, key, sizeof(key));
        size_t len = 0;
        if (nvs_get_str(handle, key, NULL, &len) == ESP_OK &&
            len > 0 && len <= IOT_RULE_MAX_JSON_LEN) {
            if (nvs_get_str(handle, key, s_rules[i].json, &len) == ESP_OK) {
                s_rules[i].used = true;
                s_rules[i].json[len] = '\0';
            }
        }
    }
    nvs_close(handle);
}

static esp_err_t rule_latch_nvs_save(uint8_t index, bool latched)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(IOT_RULE_NVS_NAMESPACE, NVS_READWRITE,
                             &handle);
    if (err != ESP_OK) {
        return err;
    }
    char key[IOT_RULE_LATCH_NVS_KEY_MAX_LEN];
    rule_latch_nvs_key(index, key, sizeof(key));
    if (latched) {
        err = nvs_set_str(handle, key, "1");
    } else {
        err = nvs_erase_key(handle, key);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

static void rule_latch_nvs_load_all(void)
{
    nvs_handle_t handle;
    if (nvs_open(IOT_RULE_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    bool dirty = false;
    for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
        char key[IOT_RULE_LATCH_NVS_KEY_MAX_LEN];
        rule_latch_nvs_key(i, key, sizeof(key));
        size_t len = 0;
        if (nvs_get_str(handle, key, NULL, &len) != ESP_OK) {
            continue;
        }
        char value[2];
        size_t value_len = sizeof(value);
        const bool valid =
            s_rules[i].used && len == 2 &&
            nvs_get_str(handle, key, value, &value_len) == ESP_OK &&
            value_len == 2 && value[0] == '1' && value[1] == '\0';
        if (!valid) {
            (void)nvs_erase_key(handle, key);
            dirty = true;
            continue;
        }
        s_rules[i].wait_for_clear = true;
    }
    if (dirty) {
        (void)nvs_commit(handle);
    }
    nvs_close(handle);
}

static void rule_latch_set(iot_rule_entry_t *rule, uint8_t index,
                           bool latched)
{
    rule->wait_for_clear = latched;
    esp_err_t err = rule_latch_nvs_save(index, latched);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "rule re-arm latch save failed: slot %u latched=%d (%s)",
                 (unsigned)index, (int)latched, esp_err_to_name(err));
    }
}

static bool rule_action_is_safe_after_reboot(const cJSON *action)
{
    if (!cJSON_IsObject(action)) {
        return false;
    }
    const cJSON *type = cJSON_GetObjectItem(action, "type");
    if (cJSON_IsString(type) && strcmp(type->valuestring, "alert") == 0) {
        return true;
    }
    if (type != NULL &&
        (!cJSON_IsString(type) ||
         strcmp(type->valuestring, "command") != 0)) {
        return false;
    }
    const cJSON *command = cJSON_GetObjectItem(action, "command");
    return cJSON_IsString(command) &&
           strcmp(command->valuestring, "off") == 0;
}

static bool rule_actions_all_safe_after_reboot(const cJSON *actions)
{
    const int count = cJSON_GetArraySize(actions);
    if (count <= 0) {
        return false;
    }
    for (int i = 0; i < count; ++i) {
        if (!rule_action_is_safe_after_reboot(
                cJSON_GetArrayItem(actions, i))) {
            return false;
        }
    }
    return true;
}

static void rule_delayed_nvs_key(uint8_t index, char *out, size_t size)
{
    snprintf(out, size, "%s%u", IOT_RULE_DELAYED_NVS_KEY_PREFIX,
             (unsigned)index);
}

static esp_err_t rule_delayed_nvs_save(uint8_t index,
                                       const iot_rule_delayed_t *job)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(IOT_RULE_NVS_NAMESPACE, NVS_READWRITE,
                             &handle);
    if (err != ESP_OK) {
        return err;
    }
    char key[IOT_RULE_DELAYED_NVS_KEY_MAX_LEN];
    rule_delayed_nvs_key(index, key, sizeof(key));
    if (job == NULL || !job->used) {
        err = nvs_erase_key(handle, key);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
    } else {
        cJSON *root = cJSON_CreateObject();
        cJSON *actions = cJSON_Parse(job->actions_json);
        if (root == NULL || !cJSON_IsArray(actions)) {
            cJSON_Delete(root);
            cJSON_Delete(actions);
            nvs_close(handle);
            return ESP_ERR_NO_MEM;
        }
        cJSON_AddStringToObject(root, "rule_id", job->rule_id);
        cJSON_AddNumberToObject(root, "version", job->version);
        cJSON_AddNumberToObject(root, "trigger_addr", job->trigger_addr);
        cJSON_AddItemToObject(root, "actions", actions);
        char *payload = cJSON_PrintUnformatted(root);
        cJSON_Delete(root);
        if (payload == NULL) {
            nvs_close(handle);
            return ESP_ERR_NO_MEM;
        }
        err = nvs_set_str(handle, key, payload);
        cJSON_free(payload);
    }
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

/*
 * Restore delayed jobs after a reboot. The original due time is based on
 * uptime, which resets on boot, so only chains that can only switch things
 * OFF are replayed immediately. Other chains are dropped: replaying an ON
 * command at boot would create an unexpected physical action.
 */
static void rule_delayed_nvs_load_all(void)
{
    nvs_handle_t handle;
    if (nvs_open(IOT_RULE_NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    bool dirty = false;
    for (uint8_t i = 0; i < IOT_RULE_MAX_DELAYED; ++i) {
        char key[IOT_RULE_DELAYED_NVS_KEY_MAX_LEN];
        rule_delayed_nvs_key(i, key, sizeof(key));
        size_t len = 0;
        if (nvs_get_str(handle, key, NULL, &len) != ESP_OK || len == 0) {
            continue;
        }
        if (len > 1024) {
            (void)nvs_erase_key(handle, key);
            dirty = true;
            continue;
        }
        char *buffer = malloc(len);
        if (buffer == NULL) {
            continue;
        }
        if (nvs_get_str(handle, key, buffer, &len) != ESP_OK) {
            free(buffer);
            continue;
        }
        cJSON *root = cJSON_Parse(buffer);
        free(buffer);
        const cJSON *rule_id =
            root != NULL ? cJSON_GetObjectItem(root, "rule_id") : NULL;
        const cJSON *version =
            root != NULL ? cJSON_GetObjectItem(root, "version") : NULL;
        const cJSON *trigger_addr =
            root != NULL ? cJSON_GetObjectItem(root, "trigger_addr") : NULL;
        const cJSON *actions =
            root != NULL ? cJSON_GetObjectItem(root, "actions") : NULL;
        char *actions_json =
            cJSON_IsArray(actions) ? cJSON_PrintUnformatted(actions) : NULL;
        const bool valid =
            cJSON_IsString(rule_id) && rule_id->valuestring[0] != '\0' &&
            cJSON_IsNumber(version) && cJSON_IsNumber(trigger_addr) &&
            actions_json != NULL &&
            strlen(actions_json) <= IOT_RULE_MAX_JSON_LEN &&
            rule_actions_all_safe_after_reboot(actions);
        if (!valid) {
            ESP_LOGW(TAG, "deferred job %u invalid or unsafe; dropped",
                     (unsigned)i);
            cJSON_free(actions_json);
            cJSON_Delete(root);
            (void)nvs_erase_key(handle, key);
            dirty = true;
            continue;
        }
        iot_rule_delayed_t *job = &s_delayed[i];
        memset(job, 0, sizeof(*job));
        job->used = true;
        job->recovered = true;
        strlcpy(job->rule_id, rule_id->valuestring, sizeof(job->rule_id));
        job->version = (uint32_t)version->valuedouble;
        job->trigger_addr = (uint16_t)trigger_addr->valuedouble;
        job->due_ms = 0;
        strlcpy(job->actions_json, actions_json,
                sizeof(job->actions_json));
        cJSON_free(actions_json);
        cJSON_Delete(root);
        ESP_LOGW(TAG, "recovered deferred rule %s; safe OFF will be applied",
                 job->rule_id);
    }
    if (dirty) {
        (void)nvs_commit(handle);
    }
    nvs_close(handle);
}

/*
 * Erase every persisted record whose JSON rule_id matches. This covers
 * duplicate copies and the case where the in-memory slot was already lost.
 */
static esp_err_t rule_nvs_erase_id(const char *rule_id, uint8_t *erased)
{
    static char scan_buf[IOT_RULE_MAX_JSON_LEN + 2];
    uint8_t count = 0;
    esp_err_t first_err = ESP_OK;
    nvs_handle_t handle;
    esp_err_t err = nvs_open(IOT_RULE_NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }

    for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
        char key[IOT_RULE_NVS_KEY_MAX_LEN];
        rule_nvs_key(i, key, sizeof(key));
        size_t len = 0;
        if (nvs_get_str(handle, key, NULL, &len) != ESP_OK ||
            len == 0 || len > sizeof(scan_buf)) {
            continue;
        }
        if (nvs_get_str(handle, key, scan_buf, &len) != ESP_OK) {
            continue;
        }
        cJSON *obj = cJSON_Parse(scan_buf);
        if (obj == NULL) {
            continue;
        }
        const cJSON *id = cJSON_GetObjectItem(obj, "rule_id");
        const bool match = cJSON_IsString(id) && id->valuestring != NULL &&
                           strcmp(id->valuestring, rule_id) == 0;
        cJSON_Delete(obj);
        if (!match) {
            continue;
        }
        err = nvs_erase_key(handle, key);
        if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
            ++count;
            char latch_key[IOT_RULE_LATCH_NVS_KEY_MAX_LEN];
            rule_latch_nvs_key(i, latch_key, sizeof(latch_key));
            err = nvs_erase_key(handle, latch_key);
            if (err == ESP_ERR_NVS_NOT_FOUND) {
                err = ESP_OK;
            }
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "rule latch NVS erase failed (%s): %s",
                         latch_key, esp_err_to_name(err));
                if (first_err == ESP_OK) {
                    first_err = err;
                }
            }
        } else {
            ESP_LOGW(TAG, "rule NVS erase failed (%s): %s",
                     key, esp_err_to_name(err));
            if (first_err == ESP_OK) {
                first_err = err;
            }
        }
    }

    err = nvs_commit(handle);
    if (err != ESP_OK && first_err == ESP_OK) {
        first_err = err;
    }
    nvs_close(handle);
    if (erased != NULL) {
        *erased = count;
    }
    return first_err;
}

/* Keep one copy per rule_id; prefer the highest version. */
static void rule_cache_dedupe(void)
{
    for (uint8_t i = 1; i < IOT_RULE_MAX_RULES; ++i) {
        if (!s_rules[i].used) {
            continue;
        }
        for (uint8_t j = 0; j < i; ++j) {
            if (!s_rules[j].used ||
                strcmp(s_rules[j].rule_id, s_rules[i].rule_id) != 0) {
                continue;
            }
            if (s_rules[i].version > s_rules[j].version) {
                s_rules[j] = s_rules[i];
            } else if (s_rules[i].wait_for_clear) {
                s_rules[j].wait_for_clear = true;
            }
            esp_err_t latch_err =
                rule_latch_nvs_save(j, s_rules[j].wait_for_clear);
            if (latch_err != ESP_OK) {
                ESP_LOGW(TAG,
                         "duplicate rule latch save failed: slot %u (%s)",
                         (unsigned)j, esp_err_to_name(latch_err));
            }
            s_rules[i].used = false;
            esp_err_t err = rule_nvs_save(&s_rules[i], i);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "duplicate rule NVS erase failed: slot %u (%s)",
                         (unsigned)i, esp_err_to_name(err));
            }
            ESP_LOGW(TAG, "duplicate rule %s dropped at slot %u",
                     s_rules[j].rule_id, (unsigned)i);
            break;
        }
    }
}

/* ----------------------- rule parsing ----------------------- */

/* Parse a rule JSON object into scalar fields. Caller owns rule_obj. */
static bool rule_parse_json(iot_rule_entry_t *entry, const cJSON *rule_obj)
{
    const cJSON *item;

    memset(entry, 0, sizeof(*entry));

    item = cJSON_GetObjectItem(rule_obj, "rule_id");
    if (!cJSON_IsString(item) || item->valuestring == NULL ||
        item->valuestring[0] == '\0') {
        return false;
    }
    strlcpy(entry->rule_id, item->valuestring, sizeof(entry->rule_id));

    item = cJSON_GetObjectItem(rule_obj, "version");
    entry->version = cJSON_IsNumber(item) ? (uint32_t)item->valuedouble : 1;

    item = cJSON_GetObjectItem(rule_obj, "enabled");
    entry->enabled = cJSON_IsBool(item) ? cJSON_IsTrue(item) : true;

    item = cJSON_GetObjectItem(rule_obj, "priority");
    entry->priority = cJSON_IsNumber(item) ? (int32_t)item->valuedouble : 0;

    item = cJSON_GetObjectItem(rule_obj, "scope");
    if (cJSON_IsString(item) && item->valuestring != NULL) {
        strlcpy(entry->scope, item->valuestring, sizeof(entry->scope));
    } else {
        strlcpy(entry->scope, "gateway", sizeof(entry->scope));
    }

    item = cJSON_GetObjectItem(rule_obj, "target");
    if (cJSON_IsString(item) && item->valuestring != NULL) {
        strlcpy(entry->target, item->valuestring, sizeof(entry->target));
    }

    const cJSON *conditions = cJSON_GetObjectItem(rule_obj, "conditions");
    const cJSON *actions = cJSON_GetObjectItem(rule_obj, "actions");
    if (!cJSON_IsObject(conditions) || !cJSON_IsArray(actions)) {
        return false;
    }

    /* Store the original JSON for NVS persistence. */
    char *printed = cJSON_PrintUnformatted(rule_obj);
    if (printed == NULL) {
        return false;
    }
    if (strlen(printed) > IOT_RULE_MAX_JSON_LEN) {
        cJSON_free(printed);
        return false;
    }
    strlcpy(entry->json, printed, sizeof(entry->json));
    cJSON_free(printed);
    return true;
}

/* ----------------------- condition evaluation ----------------------- */

static int rule_hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/*
 * Accept both "zb-9f70" and the cloud's full device id
 * "gw-001-zb-9f70"; legacy retained rules may carry the long form.
 */
static bool rule_parse_node_addr(const char *device, uint16_t *addr)
{
    if (device == NULL || addr == NULL) {
        return false;
    }
    const char *tag = strstr(device, "zb-");
    if (tag == NULL || (tag != device && tag[-1] != '-')) {
        return false;
    }
    const char *hex = tag + 3;
    uint16_t value = 0;
    for (int i = 0; i < 4; ++i) {
        const int digit = rule_hex_digit(hex[i]);
        if (digit < 0) {
            return false;
        }
        value = (uint16_t)((value << 4) | (uint16_t)digit);
    }
    if (hex[4] != '\0') {
        return false;
    }
    *addr = value;
    return true;
}

static bool rule_metric_get(const char *device, const char *metric,
                            double *value)
{
    if (device == NULL || metric == NULL || value == NULL ||
        s_cb.metric_get == NULL) {
        return false;
    }

    /* device may be "zb-82cb" or "gw-001-zb-82cb". */
    uint16_t addr = 0;
    if (!rule_parse_node_addr(device, &addr)) {
        return false;
    }

    iot_rule_metric_snapshot_t snap;
    if (!s_cb.metric_get(addr, &snap)) {
        return false;
    }

    if (strcmp(metric, IOT_RULE_METRIC_TEMP) == 0) {
        *value = snap.temperature;
        return true;
    }
    if (strcmp(metric, IOT_RULE_METRIC_HUM) == 0) {
        *value = snap.humidity;
        return true;
    }
    if (strcmp(metric, IOT_RULE_METRIC_LUX) == 0) {
        *value = snap.lux;
        return true;
    }
    if (strcmp(metric, IOT_RULE_METRIC_PRESSURE) == 0) {
        *value = snap.pressure;
        return true;
    }
    if (strcmp(metric, IOT_RULE_METRIC_ECO2) == 0) {
        *value = snap.eco2_ppm;
        return true;
    }
    if (strcmp(metric, IOT_RULE_METRIC_TVOC) == 0) {
        *value = snap.tvoc_ppb;
        return true;
    }
    if (strcmp(metric, IOT_RULE_METRIC_OCCUPANCY) == 0) {
        *value = snap.occupancy;
        return true;
    }
    if (strcmp(metric, IOT_RULE_METRIC_RADAR) == 0) {
        *value = snap.radar_state != 0 ? 1.0 : 0.0;
        return true;
    }
    if (strcmp(metric, IOT_RULE_METRIC_ONOFF) == 0) {
        if (!snap.onoff_valid) {
            return false;
        }
        *value = snap.onoff;
        return true;
    }
    return false;
}

static bool rule_compare(double actual, const char *op, double expected)
{
    if (op == NULL) {
        op = "eq";
    }
    if (strcmp(op, "eq") == 0) {
        return fabs(actual - expected) < 0.0001;
    }
    if (strcmp(op, "ne") == 0) {
        return fabs(actual - expected) >= 0.0001;
    }
    if (strcmp(op, "gt") == 0) {
        return actual > expected;
    }
    if (strcmp(op, "ge") == 0) {
        return actual >= expected;
    }
    if (strcmp(op, "lt") == 0) {
        return actual < expected;
    }
    if (strcmp(op, "le") == 0) {
        return actual <= expected;
    }
    return false;
}

static bool rule_eval_condition(const cJSON *cond)
{
    const cJSON *item;
    const char *type = "metric";

    item = cJSON_GetObjectItem(cond, "type");
    if (cJSON_IsString(item) && item->valuestring != NULL) {
        type = item->valuestring;
    }

    if (strcmp(type, "metric") == 0) {
        const char *device = NULL;
        const char *metric = NULL;
        const char *operator = NULL;
        double expected = 0.0;
        double actual = 0.0;

        item = cJSON_GetObjectItem(cond, "device");
        if (cJSON_IsString(item)) { device = item->valuestring; }
        item = cJSON_GetObjectItem(cond, "metric");
        if (cJSON_IsString(item)) { metric = item->valuestring; }
        item = cJSON_GetObjectItem(cond, "operator");
        if (cJSON_IsString(item)) { operator = item->valuestring; }
        item = cJSON_GetObjectItem(cond, "value");
        if (cJSON_IsNumber(item)) { expected = item->valuedouble; }

        if (metric == NULL) {
            return false;
        }
        if (!rule_metric_get(device, metric, &actual)) {
            return false;
        }
        return rule_compare(actual, operator, expected);
    }

    if (strcmp(type, "device_status") == 0) {
        /* Simplified: treat as "online" when the node exists in the bus. */
        const char *device = NULL;
        item = cJSON_GetObjectItem(cond, "device");
        if (cJSON_IsString(item)) { device = item->valuestring; }
        if (device == NULL) {
            return false;
        }
        uint16_t addr = 0;
        if (!rule_parse_node_addr(device, &addr)) {
            return false;
        }
        iot_rule_metric_snapshot_t snap;
        return s_cb.metric_get != NULL && s_cb.metric_get(addr, &snap);
    }

    /* time_window / event: not yet supported -> never match. */
    return false;
}

static bool rule_eval_conditions(const cJSON *conditions,
                                 const cJSON **first_match)
{
    const cJSON *all = cJSON_GetObjectItem(conditions, "all");
    const cJSON *any = cJSON_GetObjectItem(conditions, "any");

    if (first_match != NULL) {
        *first_match = NULL;
    }
    if (cJSON_IsArray(all)) {
        int count = cJSON_GetArraySize(all);
        if (count <= 0) {
            return false;
        }
        for (int i = 0; i < count; ++i) {
            const cJSON *cond = cJSON_GetArrayItem(all, i);
            if (!rule_eval_condition(cond)) {
                return false;
            }
            if (first_match != NULL && *first_match == NULL) {
                *first_match = cond;
            }
        }
        return true;
    }
    if (cJSON_IsArray(any)) {
        int count = cJSON_GetArraySize(any);
        for (int i = 0; i < count; ++i) {
            const cJSON *cond = cJSON_GetArrayItem(any, i);
            if (rule_eval_condition(cond)) {
                if (first_match != NULL) {
                    *first_match = cond;
                }
                return true;
            }
        }
        return false;
    }
    return false;
}

static bool rule_actions_have_delay(const cJSON *actions)
{
    if (!cJSON_IsArray(actions)) {
        return false;
    }
    const int count = cJSON_GetArraySize(actions);
    for (int i = 0; i < count; ++i) {
        const cJSON *action = cJSON_GetArrayItem(actions, i);
        const cJSON *type = cJSON_GetObjectItem(action, "type");
        if (cJSON_IsString(type) &&
            strcmp(type->valuestring, "delay") == 0) {
            return true;
        }
    }
    return false;
}

/* ----------------------- action execution ----------------------- */

static bool rule_delayed_exists_locked(const char *rule_id)
{
    for (uint8_t i = 0; i < IOT_RULE_MAX_DELAYED; ++i) {
        if (s_delayed[i].used &&
            strcmp(s_delayed[i].rule_id, rule_id) == 0) {
            return true;
        }
    }
    return false;
}

static bool rule_delayed_exists(const char *rule_id)
{
    if (rule_id == NULL) {
        return false;
    }
    portENTER_CRITICAL(&s_delayed_lock);
    const bool found = rule_delayed_exists_locked(rule_id);
    portEXIT_CRITICAL(&s_delayed_lock);
    return found;
}

static esp_err_t rule_delayed_schedule(const iot_rule_entry_t *rule,
                                       uint16_t trigger_addr,
                                       uint32_t now_ms,
                                       uint32_t delay_ms,
                                       const char *actions_json)
{
    if (rule == NULL || rule->rule_id[0] == '\0' ||
        actions_json == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    const size_t len = strlen(actions_json);
    if (len == 0 || len > IOT_RULE_MAX_JSON_LEN) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (delay_ms == 0 || delay_ms > IOT_RULE_MAX_DELAY_MS) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = ESP_ERR_NO_MEM;
    uint8_t slot = 0;
    portENTER_CRITICAL(&s_delayed_lock);
    if (rule_delayed_exists_locked(rule->rule_id)) {
        err = ESP_ERR_INVALID_STATE;
    } else {
        for (uint8_t i = 0; i < IOT_RULE_MAX_DELAYED; ++i) {
            if (s_delayed[i].used) {
                continue;
            }
            iot_rule_delayed_t *job = &s_delayed[i];
            memset(job, 0, sizeof(*job));
            job->used = true;
            strlcpy(job->rule_id, rule->rule_id, sizeof(job->rule_id));
            job->version = rule->version;
            job->trigger_addr = trigger_addr;
            job->due_ms = now_ms + delay_ms;
            strlcpy(job->actions_json, actions_json,
                    sizeof(job->actions_json));
            slot = i;
            err = ESP_OK;
            break;
        }
    }
    portEXIT_CRITICAL(&s_delayed_lock);

    if (err == ESP_OK) {
        if (rule_delayed_nvs_save(slot, &s_delayed[slot]) != ESP_OK) {
            portENTER_CRITICAL(&s_delayed_lock);
            if (s_delayed[slot].used &&
                strcmp(s_delayed[slot].rule_id, rule->rule_id) == 0) {
                memset(&s_delayed[slot], 0, sizeof(s_delayed[slot]));
            }
            portEXIT_CRITICAL(&s_delayed_lock);
            err = ESP_FAIL;
        }
    }
    return err;
}

static void rule_delayed_cancel(const char *rule_id)
{
    if (rule_id == NULL) {
        return;
    }
    uint8_t slots[IOT_RULE_MAX_DELAYED];
    uint8_t count = 0;
    portENTER_CRITICAL(&s_delayed_lock);
    for (uint8_t i = 0; i < IOT_RULE_MAX_DELAYED; ++i) {
        if (s_delayed[i].used &&
            strcmp(s_delayed[i].rule_id, rule_id) == 0) {
            memset(&s_delayed[i], 0, sizeof(s_delayed[i]));
            slots[count++] = i;
        }
    }
    portEXIT_CRITICAL(&s_delayed_lock);
    for (uint8_t i = 0; i < count; ++i) {
        (void)rule_delayed_nvs_save(slots[i], NULL);
    }
}

static void rule_delayed_cancel_all(void)
{
    portENTER_CRITICAL(&s_delayed_lock);
    memset(s_delayed, 0, sizeof(s_delayed));
    portEXIT_CRITICAL(&s_delayed_lock);
    for (uint8_t i = 0; i < IOT_RULE_MAX_DELAYED; ++i) {
        (void)rule_delayed_nvs_save(i, NULL);
    }
}

static bool rule_delayed_same_locked(uint8_t slot,
                                     const iot_rule_delayed_t *job)
{
    return s_delayed[slot].used &&
           strcmp(s_delayed[slot].rule_id, job->rule_id) == 0 &&
           s_delayed[slot].version == job->version;
}

static bool rule_delayed_clear_if_same(uint8_t slot,
                                       const iot_rule_delayed_t *job)
{
    bool same = false;
    portENTER_CRITICAL(&s_delayed_lock);
    same = rule_delayed_same_locked(slot, job);
    if (same) {
        memset(&s_delayed[slot], 0, sizeof(s_delayed[slot]));
    }
    portEXIT_CRITICAL(&s_delayed_lock);
    return same;
}

static bool rule_delayed_retry_if_same(uint8_t slot,
                                       const iot_rule_delayed_t *job,
                                       uint32_t due_ms)
{
    bool same = false;
    portENTER_CRITICAL(&s_delayed_lock);
    same = rule_delayed_same_locked(slot, job);
    if (same) {
        s_delayed[slot].due_ms = due_ms;
    }
    portEXIT_CRITICAL(&s_delayed_lock);
    return same;
}

static bool rule_schedule_following_actions(const iot_rule_entry_t *rule,
                                            uint16_t trigger_addr,
                                            const cJSON *actions,
                                            int delay_index,
                                            uint32_t delay_ms,
                                            uint32_t now_ms,
                                            cJSON *result,
                                            int *deferred_count)
{
    *deferred_count = 0;
    const int count = cJSON_GetArraySize(actions);
    const int remaining = count - delay_index - 1;
    if (remaining <= 0) {
        cJSON_AddNumberToObject(result, "delay_ms", delay_ms);
        return true;
    }

    cJSON *remaining_actions = cJSON_CreateArray();
    if (remaining_actions == NULL) {
        cJSON_AddStringToObject(result, "error", "no_memory");
        return false;
    }
    for (int i = delay_index + 1; i < count; ++i) {
        cJSON *copy = cJSON_Duplicate(cJSON_GetArrayItem(actions, i), 1);
        if (copy == NULL) {
            cJSON_Delete(remaining_actions);
            cJSON_AddStringToObject(result, "error", "no_memory");
            return false;
        }
        cJSON_AddItemToArray(remaining_actions, copy);
    }

    char *actions_json = cJSON_PrintUnformatted(remaining_actions);
    cJSON_Delete(remaining_actions);
    if (actions_json == NULL) {
        cJSON_AddStringToObject(result, "error", "no_memory");
        return false;
    }

    const esp_err_t err = rule_delayed_schedule(
        rule, trigger_addr, now_ms, delay_ms, actions_json);
    cJSON_free(actions_json);

    if (err == ESP_OK) {
        cJSON_AddNumberToObject(result, "delay_ms", delay_ms);
        cJSON_AddNumberToObject(result, "deferred_actions", remaining);
        cJSON_AddStringToObject(result, "state", "scheduled");
        *deferred_count = remaining;
        return true;
    }

    const char *error = "schedule_failed";
    if (err == ESP_ERR_INVALID_STATE) {
        error = "already_pending";
    } else if (err == ESP_ERR_INVALID_SIZE) {
        error = "actions_too_large";
    } else if (err == ESP_ERR_NO_MEM) {
        error = "queue_full";
    } else if (err == ESP_ERR_INVALID_ARG) {
        error = "invalid_delay";
    } else if (err == ESP_FAIL) {
        error = "persist_failed";
    }
    cJSON_AddStringToObject(result, "error", error);
    return false;
}

static cJSON *rule_copy_actions_prefix(const cJSON *actions, int count)
{
    cJSON *copy = cJSON_CreateArray();
    if (copy == NULL) {
        return NULL;
    }
    for (int i = 0; i < count; ++i) {
        cJSON *item = cJSON_Duplicate(cJSON_GetArrayItem(actions, i), 1);
        if (item == NULL) {
            cJSON_Delete(copy);
            return NULL;
        }
        cJSON_AddItemToArray(copy, item);
    }
    return copy;
}

static void rule_publish_alert(const char *rule_id, const char *device,
                               const char *level, const char *message)
{
    if (s_cb.mqtt_publish == NULL) {
        return;
    }

    char alert_id[64];
    snprintf(alert_id, sizeof(alert_id), "%s-alert-%04lx",
             rule_id, (unsigned long)(esp_timer_get_time() / 1000000 % 10000));

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return;
    }
    cJSON_AddStringToObject(root, "alert_id", alert_id);
    if (device != NULL) {
        cJSON_AddStringToObject(root, "device", device);
    }
    cJSON_AddStringToObject(root, "rule_id", rule_id);
    cJSON_AddStringToObject(root, "level", level);
    if (message != NULL) {
        cJSON_AddStringToObject(root, "message", message);
    }
    cJSON_AddItemToObject(root, "metrics_snapshot", cJSON_CreateObject());

    char *payload = cJSON_PrintUnformatted(root);
    if (payload != NULL) {
        s_cb.mqtt_publish("alert", payload, false);
    }
    cJSON_free(payload);
    cJSON_Delete(root);
    ESP_LOGI(TAG, "alert: %s level=%s", alert_id, level);
}

static bool rule_execute_actions(const iot_rule_entry_t *rule,
                                 uint16_t trigger_addr,
                                 const cJSON *actions,
                                 const cJSON *trigger_condition,
                                 uint32_t now_ms)
{
    const char *rule_id = rule->rule_id;
    int count = cJSON_GetArraySize(actions);
    int accepted_count = 0;
    int considered_count = count;
    int deferred_count = 0;
    bool stop_after_action = false;

    cJSON *results = cJSON_CreateArray();

    for (int i = 0; i < count; ++i) {
        const cJSON *action = cJSON_GetArrayItem(actions, i);
        const cJSON *type_item = cJSON_GetObjectItem(action, "type");
        const char *type = cJSON_IsString(type_item) ? type_item->valuestring
                                                     : "command";
        cJSON *result = cJSON_CreateObject();
        bool accepted = false;
        if (result == NULL) {
            continue;
        }

        if (strcmp(type, "command") == 0) {
            const cJSON *device = cJSON_GetObjectItem(action, "device");
            const cJSON *command = cJSON_GetObjectItem(action, "command");
            if (cJSON_IsString(device)) {
                cJSON_AddStringToObject(result, "device",
                                        device->valuestring);
            }
            if (cJSON_IsString(command)) {
                cJSON_AddStringToObject(result, "command",
                                        command->valuestring);
            }
            char *payload_json = NULL;
            const cJSON *payload = cJSON_GetObjectItem(action, "payload");
            if (cJSON_IsObject(payload)) {
                payload_json = cJSON_PrintUnformatted(payload);
            }
            if (cJSON_IsString(device) && cJSON_IsString(command) &&
                s_cb.command_exec != NULL) {
                uint16_t addr = 0;
                if (rule_parse_node_addr(device->valuestring, &addr)) {
                    ESP_LOGI(TAG, "rule %s action command: %s -> %s",
                             rule_id, device->valuestring,
                             command->valuestring);
                    accepted = s_cb.command_exec(
                        addr, command->valuestring, payload_json);
                }
            }
            if (payload_json != NULL) {
                cJSON_free(payload_json);
            }
        } else if (strcmp(type, "alert") == 0) {
            const char *level = "warn";
            const char *message = NULL;
            const cJSON *level_item = cJSON_GetObjectItem(action, "level");
            const cJSON *msg_item = cJSON_GetObjectItem(action, "message");
            if (cJSON_IsString(level_item)) { level = level_item->valuestring; }
            if (cJSON_IsString(msg_item)) { message = msg_item->valuestring; }
            rule_publish_alert(rule_id, NULL, level, message);
            accepted = s_cb.mqtt_publish != NULL;
        } else if (strcmp(type, "delay") == 0) {
            const cJSON *delay_item =
                cJSON_GetObjectItem(action, "delay_ms");
            const bool valid_delay =
                cJSON_IsNumber(delay_item) &&
                delay_item->valuedouble >= 1.0 &&
                delay_item->valuedouble <= (double)IOT_RULE_MAX_DELAY_MS &&
                delay_item->valuedouble ==
                    (double)(uint32_t)delay_item->valuedouble;
            if (!valid_delay) {
                cJSON_AddStringToObject(result, "error", "invalid_delay");
            } else {
                accepted = rule_schedule_following_actions(
                    rule, trigger_addr, actions, i,
                    (uint32_t)delay_item->valuedouble, now_ms, result,
                    &deferred_count);
            }
            considered_count = i + 1;
            stop_after_action = true;
        } else {
            cJSON_AddStringToObject(result, "error", "unsupported");
        }

        cJSON_AddStringToObject(result, "type", type);
        cJSON_AddBoolToObject(result, "accepted", accepted);
        if (accepted) {
            accepted_count++;
        }
        if (results != NULL) {
            cJSON_AddItemToArray(results, result);
        } else {
            cJSON_Delete(result);
        }
        if (stop_after_action) {
            break;
        }
    }

    if (results == NULL) {
        return false;
    }

    const char *status = "failed";
    if (considered_count > 0 && accepted_count == considered_count) {
        status = "dispatched";
    } else if (accepted_count > 0) {
        status = "partial";
    }

    char execution_id[48];
    snprintf(execution_id, sizeof(execution_id), "rexec-%08lx-%04x",
             (unsigned long)esp_random(),
             (unsigned)(now_ms & 0xFFFF));

    uint16_t event_addr = trigger_addr;
    const cJSON *condition_device =
        trigger_condition != NULL
            ? cJSON_GetObjectItem(trigger_condition, "device")
            : NULL;
    uint16_t condition_addr = 0;
    if (cJSON_IsString(condition_device) &&
        rule_parse_node_addr(condition_device->valuestring,
                             &condition_addr)) {
        event_addr = condition_addr;
    }

    char trigger_device[16];
    snprintf(trigger_device, sizeof(trigger_device), "zb-%04x",
             (unsigned)event_addr);

    cJSON *root = cJSON_CreateObject();
    if (root != NULL) {
        cJSON_AddStringToObject(root, "execution_id", execution_id);
        cJSON_AddStringToObject(root, "rule_id", rule_id);
        cJSON_AddNumberToObject(root, "rule_version", rule->version);
        cJSON_AddStringToObject(root, "trigger_device", trigger_device);
        cJSON_AddNumberToObject(root, "gw_uptime_ms", now_ms);

        iot_rule_metric_snapshot_t snap;
        if (s_cb.metric_get != NULL &&
            s_cb.metric_get(event_addr, &snap)) {
            cJSON *snapshot = cJSON_CreateObject();
            if (snapshot != NULL) {
                cJSON_AddNumberToObject(snapshot, "temperature",
                                        snap.temperature);
                cJSON_AddNumberToObject(snapshot, "humidity",
                                        snap.humidity);
                cJSON_AddNumberToObject(snapshot, "lux", snap.lux);
                cJSON_AddNumberToObject(snapshot, "pressure",
                                        snap.pressure);
                cJSON_AddNumberToObject(snapshot, "eco2", snap.eco2_ppm);
                cJSON_AddNumberToObject(snapshot, "tvoc", snap.tvoc_ppb);
                cJSON_AddNumberToObject(snapshot, "occupancy",
                                        snap.occupancy);
                cJSON_AddNumberToObject(snapshot, "radar_presence",
                                        snap.radar_state);
                cJSON_AddNumberToObject(snapshot, "on_off", snap.onoff);
                cJSON_AddNumberToObject(snapshot, "valid_mask",
                                        snap.valid_mask);
                cJSON_AddItemToObject(root, "trigger_snapshot", snapshot);
            }
        }
        if (trigger_condition != NULL) {
            cJSON *condition_copy = cJSON_Duplicate(trigger_condition, 1);
            if (condition_copy != NULL) {
                cJSON_AddItemToObject(root, "trigger_condition",
                                      condition_copy);
            }
        }

        cJSON *actions_copy =
            rule_copy_actions_prefix(actions, considered_count);
        if (actions_copy != NULL) {
            cJSON_AddItemToObject(root, "actions", actions_copy);
        }
        if (deferred_count > 0) {
            cJSON_AddNumberToObject(root, "deferred_actions",
                                    deferred_count);
        }
        cJSON_AddItemToObject(root, "results", results);
        cJSON_AddStringToObject(root, "status", status);

        if (s_cb.mqtt_publish != NULL) {
            char *payload = cJSON_PrintUnformatted(root);
            if (payload != NULL) {
                s_cb.mqtt_publish("rule_event", payload, false);
                cJSON_free(payload);
            }
        }
        ESP_LOGI(TAG, "rule %s event %s status=%s accepted=%d/%d",
                 rule_id, execution_id, status, accepted_count, count);
        cJSON_Delete(root);
    } else {
        cJSON_Delete(results);
    }
    return considered_count > 0 && accepted_count == considered_count;
}

/* ----------------------- rule/ack ----------------------- */

static void rule_publish_ack(const char *rule_id, uint32_t version,
                             const char *status, const char *message)
{
    if (s_cb.mqtt_publish == NULL) {
        return;
    }
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) {
        return;
    }
    cJSON_AddStringToObject(root, "rule_id", rule_id);
    cJSON_AddNumberToObject(root, "version", (double)version);
    cJSON_AddStringToObject(root, "status", status);
    if (message != NULL) {
        cJSON_AddStringToObject(root, "message", message);
    }
    char *payload = cJSON_PrintUnformatted(root);
    if (payload != NULL) {
        s_cb.mqtt_publish("rule/ack", payload, false);
    }
    cJSON_free(payload);
    cJSON_Delete(root);
}

/* ----------------------- public API ----------------------- */

esp_err_t iot_rule_engine_init(const iot_rule_engine_callbacks_t *callbacks)
{
    if (callbacks == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cb = *callbacks;
    memset(s_rules, 0, sizeof(s_rules));
    memset(s_delayed, 0, sizeof(s_delayed));
    rule_nvs_load_all();

    for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
        if (!s_rules[i].used) {
            continue;
        }
        cJSON *rule_obj = cJSON_Parse(s_rules[i].json);
        if (rule_obj == NULL) {
            ESP_LOGW(TAG, "NVS rule %u corrupted; erasing", (unsigned)i);
            s_rules[i].used = false;
            rule_nvs_save(&s_rules[i], i);
            continue;
        }
        iot_rule_entry_t parsed;
        if (!rule_parse_json(&parsed, rule_obj)) {
            cJSON_Delete(rule_obj);
            ESP_LOGW(TAG, "NVS rule %u invalid; erasing", (unsigned)i);
            s_rules[i].used = false;
            rule_nvs_save(&s_rules[i], i);
            continue;
        }
        /* Copy parsed scalar fields, keep original json. */
        strlcpy(s_rules[i].rule_id, parsed.rule_id,
                sizeof(s_rules[i].rule_id));
        s_rules[i].version = parsed.version;
        s_rules[i].enabled = parsed.enabled;
        s_rules[i].priority = parsed.priority;
        strlcpy(s_rules[i].scope, parsed.scope, sizeof(s_rules[i].scope));
        strlcpy(s_rules[i].target, parsed.target, sizeof(s_rules[i].target));
        cJSON_Delete(rule_obj);
        ESP_LOGI(TAG, "rule loaded: %s v%lu enabled=%d",
                 s_rules[i].rule_id, (unsigned long)s_rules[i].version,
                 (int)s_rules[i].enabled);
    }

    rule_latch_nvs_load_all();
    rule_cache_dedupe();
    rule_delayed_nvs_load_all();
    s_ready = true;
    ESP_LOGI(TAG, "rule engine ready (%d cached rules)",
             (int)iot_rule_engine_count());
    return ESP_OK;
}

bool iot_rule_engine_ready(void)
{
    return s_ready;
}

void iot_rule_engine_handle_rule_set(const char *payload)
{
    if (payload == NULL || !s_ready) {
        return;
    }

    cJSON *root = cJSON_Parse(payload);
    if (root == NULL) {
        ESP_LOGW(TAG, "rule_set: invalid JSON");
        return;
    }

    const cJSON *data = cJSON_GetObjectItem(root, "data");
    const cJSON *op_item = data != NULL ? cJSON_GetObjectItem(data, "op") : NULL;
    const cJSON *rule_obj = data != NULL ? cJSON_GetObjectItem(data, "rule") : NULL;
    const char *op = (op_item != NULL && cJSON_IsString(op_item))
                         ? op_item->valuestring
                         : NULL;

    if (op == NULL || !cJSON_IsObject(rule_obj)) {
        ESP_LOGW(TAG, "rule_set: missing op or rule");
        cJSON_Delete(root);
        return;
    }

    /* Delete only needs rule_id/version; a full rule body is not required. */
    if (strcmp(op, IOT_RULE_OP_DELETE) == 0) {
        const cJSON *id_item = cJSON_GetObjectItem(rule_obj, "rule_id");
        if (!cJSON_IsString(id_item) || id_item->valuestring == NULL ||
            id_item->valuestring[0] == '\0') {
            ESP_LOGW(TAG, "rule_set delete: missing rule_id");
            cJSON_Delete(root);
            return;
        }
        const char *rule_id = id_item->valuestring;
        rule_delayed_cancel(rule_id);
        const cJSON *ver_item = cJSON_GetObjectItem(rule_obj, "version");
        const uint32_t version = cJSON_IsNumber(ver_item)
                                     ? (uint32_t)ver_item->valuedouble
                                     : 1;

        uint8_t cleared = 0;
        for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
            if (s_rules[i].used &&
                strcmp(s_rules[i].rule_id, rule_id) == 0) {
                s_rules[i].used = false;
                ++cleared;
            }
        }

        uint8_t nvs_erased = 0;
        esp_err_t nvs_err = rule_nvs_erase_id(rule_id, &nvs_erased);
        (void)cleared;
        (void)nvs_erased;
        if (nvs_err != ESP_OK) {
            rule_publish_ack(rule_id, version, IOT_RULE_ACK_ERROR,
                             "nvs error");
            ESP_LOGE(TAG, "rule delete NVS cleanup failed: %s (%s)",
                     rule_id, esp_err_to_name(nvs_err));
        } else {
            rule_publish_ack(rule_id, version, IOT_RULE_ACK_DELETED,
                             "deleted");
            ESP_LOGI(TAG, "rule deleted: %s (memory=%u nvs=%u)",
                     rule_id, (unsigned)cleared, (unsigned)nvs_erased);
        }
        cJSON_Delete(root);
        return;
    }

    iot_rule_entry_t parsed;
    if (!rule_parse_json(&parsed, rule_obj)) {
        ESP_LOGW(TAG, "rule_set: invalid rule object");
        cJSON_Delete(root);
        return;
    }

    /* Find existing slot by rule_id. */
    int8_t slot = -1;
    for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
        if (s_rules[i].used &&
            strcmp(s_rules[i].rule_id, parsed.rule_id) == 0) {
            slot = (int8_t)i;
            break;
        }
    }

    /* upsert / enable / disable */
    if (strcmp(op, IOT_RULE_OP_DISABLE) == 0) {
        parsed.enabled = false;
    } else if (strcmp(op, IOT_RULE_OP_ENABLE) == 0) {
        parsed.enabled = true;
    }

    /* Version conflict: cloud version older than local -> conflict. */
    if (slot >= 0 && parsed.version < s_rules[slot].version) {
        rule_publish_ack(parsed.rule_id, parsed.version,
                         IOT_RULE_ACK_CONFLICT, "version conflict");
        ESP_LOGW(TAG, "rule %s conflict: cloud v%lu < local v%lu",
                 parsed.rule_id, (unsigned long)parsed.version,
                 (unsigned long)s_rules[slot].version);
        cJSON_Delete(root);
        return;
    }

    if (slot >= 0) {
        const iot_rule_entry_t *existing = &s_rules[slot];
        /*
         * rule_id + version identifies one immutable rule revision, and
         * the cloud increments version on every update/enable/disable.
         * Retained replays may reorder keys or add null fields, so do
         * not compare serialized JSON bytes here.
         */
        const bool unchanged =
            existing->used && existing->version == parsed.version &&
            existing->enabled == parsed.enabled;
        if (unchanged) {
            const char *ack_status = existing->enabled
                                         ? IOT_RULE_ACK_ACTIVE
                                         : "disabled";
            rule_publish_ack(existing->rule_id, existing->version,
                             ack_status, NULL);
            ESP_LOGI(TAG,
                     "rule %s op=%s v%lu same version/enabled; keeping state",
                     existing->rule_id, op,
                     (unsigned long)existing->version);
            cJSON_Delete(root);
            return;
        }
    } else {
        for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
            if (!s_rules[i].used) {
                slot = (int8_t)i;
                break;
            }
        }
        if (slot < 0) {
            ESP_LOGW(TAG, "rule cache full; rejecting %s", parsed.rule_id);
            rule_publish_ack(parsed.rule_id, parsed.version,
                             IOT_RULE_ACK_ERROR, "cache full");
            cJSON_Delete(root);
            return;
        }
    }

    /* Store the parsed rule. */
    iot_rule_entry_t *entry = &s_rules[slot];
    memset(entry, 0, sizeof(*entry));
    strlcpy(entry->rule_id, parsed.rule_id, sizeof(entry->rule_id));
    entry->version = parsed.version;
    entry->enabled = parsed.enabled;
    entry->priority = parsed.priority;
    strlcpy(entry->scope, parsed.scope, sizeof(entry->scope));
    strlcpy(entry->target, parsed.target, sizeof(entry->target));
    strlcpy(entry->json, parsed.json, sizeof(entry->json));
    entry->used = true;
    entry->last_fired_ms = 0;

    esp_err_t err = rule_nvs_save(entry, (uint8_t)slot);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "rule NVS save failed: %s", esp_err_to_name(err));
        rule_publish_ack(entry->rule_id, entry->version,
                         IOT_RULE_ACK_ERROR, "nvs error");
        cJSON_Delete(root);
        return;
    }

    if (!entry->enabled) {
        rule_delayed_cancel(entry->rule_id);
    }

    const char *ack_status = entry->enabled ? IOT_RULE_ACK_ACTIVE
                                        : "disabled";
    rule_publish_ack(entry->rule_id, entry->version, ack_status, NULL);
    ESP_LOGI(TAG, "rule %s op=%s v%lu stored",
             entry->rule_id, op, (unsigned long)entry->version);

    cJSON_Delete(root);
}

void iot_rule_engine_on_telemetry(uint16_t addr)
{
    if (!s_ready) {
        return;
    }

    uint32_t now_ms = pdTICKS_TO_MS(xTaskGetTickCount());

    /* Evaluate higher-priority rules first; equal priority keeps slot order. */
    uint8_t order[IOT_RULE_MAX_RULES];
    uint8_t order_count = 0;
    for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
        if (s_rules[i].used && s_rules[i].enabled) {
            order[order_count++] = i;
        }
    }
    for (uint8_t i = 0; i < order_count; ++i) {
        for (uint8_t j = (uint8_t)(i + 1); j < order_count; ++j) {
            if (s_rules[order[j]].priority > s_rules[order[i]].priority) {
                uint8_t tmp = order[i];
                order[i] = order[j];
                order[j] = tmp;
            }
        }
    }

    for (uint8_t slot = 0; slot < order_count; ++slot) {
        iot_rule_entry_t *rule = &s_rules[order[slot]];
        if (rule_delayed_exists(rule->rule_id)) {
            continue;
        }
        cJSON *rule_obj = cJSON_Parse(rule->json);
        if (rule_obj == NULL) {
            continue;
        }
        const cJSON *conditions =
            cJSON_GetObjectItem(rule_obj, "conditions");
        const cJSON *actions = cJSON_GetObjectItem(rule_obj, "actions");
        const cJSON *trigger_condition = NULL;
        bool matched = cJSON_IsObject(conditions) &&
                       rule_eval_conditions(conditions, &trigger_condition);
        if (rule->wait_for_clear) {
            if (!matched) {
                rule_latch_set(rule, order[slot], false);
            }
            cJSON_Delete(rule_obj);
            continue;
        }
        if (matched) {
            if (rule->last_fired_valid &&
                now_ms - rule->last_fired_ms < IOT_RULE_COOLDOWN_MS) {
                cJSON_Delete(rule_obj);
                continue;
            }
            rule->last_fired_ms = now_ms;
            rule->last_fired_valid = true;
            if (cJSON_IsArray(actions)) {
                const bool has_delay = rule_actions_have_delay(actions);
                const bool executed = rule_execute_actions(
                    rule, addr, actions, trigger_condition, now_ms);
                if (has_delay && executed) {
                    rule_latch_set(rule, order[slot], true);
                }
            }
        }
        cJSON_Delete(rule_obj);
    }
}

void iot_rule_engine_tick(void)
{
    if (!s_ready) {
        return;
    }

    const uint32_t now_ms = pdTICKS_TO_MS(xTaskGetTickCount());

    for (;;) {
        iot_rule_delayed_t job = {0};
        bool found = false;
        uint8_t job_slot = 0;

        portENTER_CRITICAL(&s_delayed_lock);
        for (uint8_t i = 0; i < IOT_RULE_MAX_DELAYED; ++i) {
            if (s_delayed[i].used &&
                (int32_t)(now_ms - s_delayed[i].due_ms) >= 0) {
                job = s_delayed[i];
                job_slot = i;
                found = true;
                break;
            }
        }
        portEXIT_CRITICAL(&s_delayed_lock);

        if (!found) {
            break;
        }

        cJSON *actions = cJSON_Parse(job.actions_json);
        if (!cJSON_IsArray(actions)) {
            ESP_LOGW(TAG, "rule %s delayed actions invalid; dropped",
                     job.rule_id);
            cJSON_Delete(actions);
            if (rule_delayed_clear_if_same(job_slot, &job)) {
                (void)rule_delayed_nvs_save(job_slot, NULL);
            }
            continue;
        }

        const bool safe_chain = rule_actions_all_safe_after_reboot(actions);
        iot_rule_entry_t rule;
        memset(&rule, 0, sizeof(rule));
        strlcpy(rule.rule_id, job.rule_id, sizeof(rule.rule_id));
        rule.version = job.version;
        rule.enabled = true;
        ESP_LOGI(TAG, "rule %s delayed actions due", rule.rule_id);
        const bool executed = rule_execute_actions(
            &rule, job.trigger_addr, actions, NULL, now_ms);
        cJSON_Delete(actions);

        if (!executed && safe_chain) {
            if (rule_delayed_retry_if_same(job_slot, &job,
                                           now_ms + IOT_RULE_RETRY_MS)) {
                ESP_LOGW(TAG,
                         "rule %s delayed OFF not accepted; retry in %u ms",
                         job.rule_id, (unsigned)IOT_RULE_RETRY_MS);
            }
            continue;
        }
        if (rule_delayed_clear_if_same(job_slot, &job)) {
            (void)rule_delayed_nvs_save(job_slot, NULL);
        }
    }
}

esp_err_t iot_rule_engine_clear_all(void)
{
    rule_delayed_cancel_all();
    for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
        if (s_rules[i].used) {
            s_rules[i].used = false;
            rule_nvs_save(&s_rules[i], i);
        }
    }
    return ESP_OK;
}

uint8_t iot_rule_engine_count(void)
{
    uint8_t count = 0;
    for (uint8_t i = 0; i < IOT_RULE_MAX_RULES; ++i) {
        if (s_rules[i].used) {
            count++;
        }
    }
    return count;
}

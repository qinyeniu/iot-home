/**
 * IoT-Home Node B - Control Node Firmware (ESP32-C6 SuperMini)
 *
 * Zigbee End Device + multi-actuator control node.
 *
 *  - ZCL On/Off light (cluster 0x0006) -> relay only
 *  - Private APS channel (0xFC10, V2 8-byte RF frame) for relay / buzzer /
 *    fan / servo / WS2812; audio command is reserved.
 *  - All actuator writes are serialized by one mutex because Zigbee command
 *    handling and periodic watchdog tasks run in different FreeRTOS tasks.
 *
 * Hardware (Node B / C6-3):
 *  - Relay     IN=IO4  (LOW=energize / HIGH=release)
 *  - Buzzer     I/O=IO1 (LOW=beep / HIGH=silent)
 *  - L9110 fan  INA=IO6, INB=IO7 (LOW on INA -> forward, LOW on INB -> reverse)
 *  - MG90S servo signal=IO0 (LEDC 50 Hz, 500..2500 us)
 *  - Onboard WS2812 = IO8 (RMT, GRB)
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "esp_zigbee_core.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "ha/esp_zigbee_ha_standard.h"
#include "iot_actuator_buzzer.h"
#include "iot_actuator_core.h"
#include "iot_actuator_fan.h"
#include "iot_actuator_relay.h"
#include "iot_actuator_servo.h"
#include "iot_actuator_ws2812.h"
#include "node_control_command.h"
#include "nvs_flash.h"

#define CONTROL_CHANNEL_MASK (1UL << 26)
#define CONTROL_ENDPOINT     10

#define RELAY_GPIO   GPIO_NUM_4
#define BUZZER_GPIO  GPIO_NUM_1
#define FAN_INA_GPIO GPIO_NUM_6
#define FAN_INB_GPIO GPIO_NUM_7
#define SERVO_GPIO   GPIO_NUM_0
#define WS2812_GPIO  GPIO_NUM_8

#define RF_POWER_CLUSTER_ID     0xFC10
#define EP_SENSOR               10
#define COORDINATOR_SHORT_ADDR  0x0000
#define ACTUATOR_LOCK_TIMEOUT_MS 100U
#define ACTUATOR_TICK_PERIOD_MS  20U

static const char *TAG = "node-control";

static iot_relay_handle_t s_relay;
static iot_buzzer_handle_t s_buzzer;
static iot_fan_handle_t s_fan;
static iot_servo_handle_t s_servo;
static iot_ws2812_handle_t s_ws2812;

static StaticSemaphore_t s_actuator_lock_storage;
static SemaphoreHandle_t s_actuator_lock;
static bool s_relay_last_accepted_on;
static volatile bool s_join_settled;
static volatile bool s_rejoin_pending;
static uint32_t s_snapshot_sequence;
static uint64_t s_last_snapshot_ms;
static uint64_t s_last_sys_log_ms;
static TaskHandle_t s_zigbee_task_handle;
static TaskHandle_t s_onoff_report_handle;
static TaskHandle_t s_actuator_tick_handle;

/* TWDT 超时是全局 5 s（sdkconfig）。zigbee_task 跑在 ZBOSS 主循环里，
 * 长时间阻塞属于正常行为，因此只订阅两个应用任务，避免误复位。
 * 订阅由任务自己在循环前完成：从 app_main 订阅存在竞态——
 * 任务若先跑起来喂狗，会报 "esp_task_wdt_reset: task not found"。 */
static unsigned stack_free_bytes(TaskHandle_t task)
{
    if (task == NULL) {
        return 0U;
    }
    return (unsigned)(uxTaskGetStackHighWaterMark(task) * sizeof(StackType_t));
}

/* 每 60 s 一次：heap 是否泄漏、各任务栈还剩多少。 */
static void log_sys_state(void)
{
    ESP_LOGI(TAG,
             "SYS_STATE heap=%lu min=%lu up_ms=%llu stack act=%u onoff=%u zb=%u",
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)esp_get_minimum_free_heap_size(),
             (unsigned long long)(esp_timer_get_time() / 1000),
             stack_free_bytes(s_actuator_tick_handle),
             stack_free_bytes(s_onoff_report_handle),
             stack_free_bytes(s_zigbee_task_handle));
}

static bool short_address_is_usable(uint16_t short_addr)
{
    return short_addr != 0x0000 &&
           short_addr != 0xfffc &&
           short_addr != 0xfffd &&
           short_addr != 0xfffe;
}

static bool actuator_lock(TickType_t timeout)
{
    return s_actuator_lock != NULL &&
           xSemaphoreTake(s_actuator_lock, timeout) == pdTRUE;
}

static void actuator_unlock(void)
{
    if (s_actuator_lock != NULL) {
        (void)xSemaphoreGive(s_actuator_lock);
    }
}

static void log_relay_state_locked(void)
{
    iot_relay_state_t state;
    if (iot_relay_get_state(s_relay, &state) != ESP_OK) {
        ESP_LOGW(TAG, "RELAY state unavailable");
        return;
    }
    ESP_LOGI(TAG,
             "RELAY commanded=%d accepted=%d confirmed=%d switch_count=%lu sequence=%lu",
             state.commanded_on, state.accepted_on, state.confirmed_on,
             (unsigned long)state.switch_count,
             (unsigned long)state.sequence);
}

static void log_buzzer_state_locked(void)
{
    iot_buzzer_state_t state;
    if (iot_buzzer_get_state(s_buzzer, &state) != ESP_OK) {
        ESP_LOGW(TAG, "BUZZER state unavailable");
        return;
    }
    ESP_LOGI(TAG,
             "BUZZER commanded=%d accepted=%d confirmed=%d auto_off=%lu sequence=%lu",
             state.commanded_on, state.accepted_on, state.confirmed_on,
             (unsigned long)state.auto_off_count,
             (unsigned long)state.sequence);
}

static void log_fan_state_locked(void)
{
    iot_fan_state_t state;
    if (iot_fan_get_state(s_fan, &state) != ESP_OK) {
        ESP_LOGW(TAG, "FAN state unavailable");
        return;
    }
    ESP_LOGI(TAG,
             "FAN commanded=%s active=%s pending=%d accepted=%d confirmed=%d transitions=%lu sequence=%lu",
             iot_fan_mode_to_string(state.commanded_mode),
             iot_fan_mode_to_string(state.active_mode), state.pending,
             state.accepted, state.confirmed,
             (unsigned long)state.transition_count,
             (unsigned long)state.sequence);
}

static void log_servo_state_locked(void)
{
    iot_servo_state_t state;
    if (iot_servo_get_state(s_servo, &state) != ESP_OK) {
        ESP_LOGW(TAG, "SERVO state unavailable");
        return;
    }
    ESP_LOGI(TAG,
             "SERVO commanded_us=%u applied_us=%u accepted=%d confirmed=%d moves=%lu sequence=%lu",
             state.commanded_pulse_us, state.applied_pulse_us, state.accepted,
             state.confirmed, (unsigned long)state.move_count,
             (unsigned long)state.sequence);
}

static void log_ws2812_state_locked(void)
{
    iot_ws2812_state_t state;
    if (iot_ws2812_get_state(s_ws2812, &state) != ESP_OK) {
        ESP_LOGW(TAG, "WS2812 state unavailable");
        return;
    }
    ESP_LOGI(TAG,
             "WS2812 commanded=0x%06lx applied=0x%06lx accepted=%d confirmed=%d frames=%lu sequence=%lu",
             (unsigned long)state.commanded_rgb,
             (unsigned long)state.applied_rgb, state.accepted, state.confirmed,
             (unsigned long)state.frame_count,
             (unsigned long)state.sequence);
}

static void log_actuator_snapshot_locked(void)
{
    iot_actuator_snapshot_t snapshot = {0};
    snapshot.sequence = ++s_snapshot_sequence;
    snapshot.timestamp_us = (uint64_t)esp_timer_get_time();
    s_last_snapshot_ms = snapshot.timestamp_us / 1000U;

    iot_relay_state_t relay;
    if (s_relay != NULL && iot_relay_get_state(s_relay, &relay) == ESP_OK) {
        snapshot.relay.available = true;
        snapshot.relay.commanded_on = relay.commanded_on;
        snapshot.relay.accepted_on = relay.accepted_on;
        snapshot.relay.confirmed_on = relay.confirmed_on;
        snapshot.relay.confirmation_supported = relay.confirmation_supported;
        snapshot.relay.switch_count = relay.switch_count;
        snapshot.relay.sequence = relay.sequence;
    }

    iot_buzzer_state_t buzzer;
    if (s_buzzer != NULL &&
        iot_buzzer_get_state(s_buzzer, &buzzer) == ESP_OK) {
        snapshot.buzzer.available = true;
        snapshot.buzzer.commanded_on = buzzer.commanded_on;
        snapshot.buzzer.accepted_on = buzzer.accepted_on;
        snapshot.buzzer.confirmed_on = buzzer.confirmed_on;
        snapshot.buzzer.confirmation_supported =
            buzzer.confirmation_supported;
        snapshot.buzzer.remaining_ms = buzzer.remaining_ms;
        snapshot.buzzer.auto_off_count = buzzer.auto_off_count;
        snapshot.buzzer.sequence = buzzer.sequence;
    }

    iot_fan_state_t fan;
    if (s_fan != NULL && iot_fan_get_state(s_fan, &fan) == ESP_OK) {
        snapshot.fan.available = true;
        snapshot.fan.commanded_mode = (uint8_t)fan.commanded_mode;
        snapshot.fan.active_mode = (uint8_t)fan.active_mode;
        snapshot.fan.pending = fan.pending;
        snapshot.fan.accepted = fan.accepted;
        snapshot.fan.confirmed = fan.confirmed;
        snapshot.fan.confirmation_supported = fan.confirmation_supported;
        snapshot.fan.transition_count = fan.transition_count;
        snapshot.fan.sequence = fan.sequence;
    }

    iot_servo_state_t servo;
    if (s_servo != NULL && iot_servo_get_state(s_servo, &servo) == ESP_OK) {
        snapshot.servo.available = true;
        snapshot.servo.commanded_pulse_us = servo.commanded_pulse_us;
        snapshot.servo.applied_pulse_us = servo.applied_pulse_us;
        snapshot.servo.safe_pulse_us = servo.safe_pulse_us;
        snapshot.servo.accepted = servo.accepted;
        snapshot.servo.confirmed = servo.confirmed;
        snapshot.servo.confirmation_supported = servo.confirmation_supported;
        snapshot.servo.move_count = servo.move_count;
        snapshot.servo.sequence = servo.sequence;
    }

    iot_ws2812_state_t ws2812;
    if (s_ws2812 != NULL &&
        iot_ws2812_get_state(s_ws2812, &ws2812) == ESP_OK) {
        snapshot.ws2812.available = true;
        snapshot.ws2812.commanded_rgb = ws2812.commanded_rgb;
        snapshot.ws2812.applied_rgb = ws2812.applied_rgb;
        snapshot.ws2812.accepted = ws2812.accepted;
        snapshot.ws2812.confirmed = ws2812.confirmed;
        snapshot.ws2812.confirmation_supported = ws2812.confirmation_supported;
        snapshot.ws2812.frame_count = ws2812.frame_count;
        snapshot.ws2812.sequence = ws2812.sequence;
    }

    char json[640];
    if (iot_actuator_snapshot_format_json(&snapshot, json, sizeof(json))) {
        ESP_LOGI(TAG, "ACT_STATE: %s", json);
    } else {
        ESP_LOGW(TAG, "ACT_STATE: format failed (seq=%lu)",
                 (unsigned long)snapshot.sequence);
    }
}

static esp_err_t apply_relay_locked(bool on)
{
    esp_err_t err = iot_relay_set(s_relay, on);
    if (err == ESP_OK) {
        s_relay_last_accepted_on = on;
    }
    log_relay_state_locked();
    log_actuator_snapshot_locked();
    return err;
}

static void sync_relay_last_accepted_locked(void)
{
    iot_relay_state_t state;
    if (iot_relay_get_state(s_relay, &state) == ESP_OK && state.accepted_on) {
        s_relay_last_accepted_on = state.commanded_on;
    }
}

static esp_err_t apply_command(const iot_node_command_t *command)
{
    if (command == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (command->target == IOT_NODE_COMMAND_TARGET_AUDIO) {
        ESP_LOGW(TAG, "AUDIO command reserved; hardware not implemented");
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (!actuator_lock(pdMS_TO_TICKS(ACTUATOR_LOCK_TIMEOUT_MS))) {
        ESP_LOGW(TAG, "actuator busy; command rejected");
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t err = ESP_ERR_INVALID_ARG;
    switch (command->target) {
    case IOT_NODE_COMMAND_TARGET_RELAY:
        err = apply_relay_locked(command->value != 0U);
        break;
    case IOT_NODE_COMMAND_TARGET_BUZZER:
        err = iot_buzzer_set(s_buzzer, command->value != 0U);
        log_buzzer_state_locked();
        log_actuator_snapshot_locked();
        break;
    case IOT_NODE_COMMAND_TARGET_FAN:
        err = iot_fan_set_mode(s_fan, (iot_fan_mode_t)command->value);
        log_fan_state_locked();
        log_actuator_snapshot_locked();
        break;
    case IOT_NODE_COMMAND_TARGET_SERVO:
        err = iot_servo_set_pulse_us(s_servo, command->pulse_us);
        log_servo_state_locked();
        log_actuator_snapshot_locked();
        break;
    case IOT_NODE_COMMAND_TARGET_WS2812:
        err = iot_ws2812_set_rgb(s_ws2812, command->rgb);
        log_ws2812_state_locked();
        log_actuator_snapshot_locked();
        break;
    case IOT_NODE_COMMAND_TARGET_AUDIO:
        err = ESP_ERR_NOT_SUPPORTED;
        break;
    default:
        err = ESP_ERR_INVALID_ARG;
        break;
    }

    actuator_unlock();
    return err;
}

static esp_err_t zb_action_handler(esp_zb_core_action_callback_id_t callback_id,
                                   const void *data)
{
    if (callback_id != ESP_ZB_CORE_SET_ATTR_VALUE_CB_ID || data == NULL) {
        return ESP_OK;
    }
    const esp_zb_zcl_set_attr_value_message_t *msg = data;
    if (msg->info.cluster != ESP_ZB_ZCL_CLUSTER_ID_ON_OFF ||
        msg->attribute.id != ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID ||
        msg->attribute.data.size != 1U ||
        msg->attribute.data.value == NULL) {
        return ESP_OK;
    }

    bool on = (*(const uint8_t *)msg->attribute.data.value) != 0U;
    if (!actuator_lock(pdMS_TO_TICKS(ACTUATOR_LOCK_TIMEOUT_MS))) {
        ESP_LOGW(TAG, "ZCL ONOFF rejected: actuator busy");
        return ESP_OK;
    }
    esp_err_t err = apply_relay_locked(on);
    bool last_accepted = s_relay_last_accepted_on;
    actuator_unlock();

    if (err != ESP_OK) {
        uint8_t actual = last_accepted ? 1U : 0U;
        (void)esp_zb_zcl_set_attribute_val(
            CONTROL_ENDPOINT, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
            ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
            ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, &actual, false);
        ESP_LOGW(TAG, "ZCL ONOFF hardware write failed: %s",
                 esp_err_to_name(err));
    }
    return ESP_OK;
}

static bool rf_aps_indication_cb(esp_zb_apsde_data_ind_t ind)
{
    if (ind.cluster_id != RF_POWER_CLUSTER_ID) {
        return false;
    }
    if (ind.src_short_addr != COORDINATOR_SHORT_ADDR ||
        ind.src_endpoint != EP_SENSOR || ind.security_status == 0U) {
        ESP_LOGW(TAG, "RF reject unauthenticated peer 0x%04x",
                 (unsigned int)ind.src_short_addr);
        return true;
    }
    if (ind.profile_id != ESP_ZB_AF_HA_PROFILE_ID ||
        ind.dst_endpoint != EP_SENSOR) {
        ESP_LOGW(TAG, "RF reject wrong profile/endpoint");
        return true;
    }
    if (ind.asdu == NULL ||
        ind.asdu_length != IOT_NODE_RF_PACKET_LEN) {
        ESP_LOGW(TAG, "RF reject malformed length=%lu",
                 (unsigned long)ind.asdu_length);
        return true;
    }

    iot_node_command_t command;
    iot_node_command_parse_result_t parsed =
        iot_node_command_parse(ind.asdu, ind.asdu_length, &command);
    if (parsed != IOT_NODE_COMMAND_PARSE_OK) {
        ESP_LOGW(TAG, "RF reject command: %s",
                 iot_node_command_parse_result_to_string(parsed));
        return true;
    }

    esp_err_t err = apply_command(&command);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "RF command 0x%02x accepted", command.code);
    } else {
        ESP_LOGW(TAG, "RF command 0x%02x not accepted: %s", command.code,
                 esp_err_to_name(err));
    }
    return true;
}

static void actuator_tick_task(void *arg)
{
    (void)arg;
    esp_task_wdt_add(NULL);
    uint32_t error_log_count = 0U;
    uint32_t relay_auto_off_logged = 0U;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(ACTUATOR_TICK_PERIOD_MS));
        esp_task_wdt_reset();
        if (!actuator_lock(pdMS_TO_TICKS(ACTUATOR_LOCK_TIMEOUT_MS))) {
            continue;
        }
        esp_err_t relay_err = iot_relay_tick(s_relay);
        sync_relay_last_accepted_locked();
        iot_relay_state_t relay_state;
        if (iot_relay_get_state(s_relay, &relay_state) == ESP_OK &&
            relay_state.auto_off_count != relay_auto_off_logged) {
            relay_auto_off_logged = relay_state.auto_off_count;
            ESP_LOGI(TAG,
                     "RELAY auto-off count=%lu max_on_ms=%lu remaining_ms=%lu",
                     (unsigned long)relay_state.auto_off_count,
                     (unsigned long)relay_state.max_on_ms,
                     (unsigned long)relay_state.remaining_ms);
        }
        esp_err_t buzzer_err = iot_buzzer_tick(s_buzzer);
        esp_err_t fan_err = iot_fan_tick(s_fan);
        actuator_unlock();

        if (relay_err != ESP_OK || buzzer_err != ESP_OK ||
            fan_err != ESP_OK) {
            error_log_count++;
            if (error_log_count == 1U || error_log_count % 50U == 0U) {
                ESP_LOGW(TAG,
                         "tick error relay=%s buzzer=%s fan=%s count=%lu",
                         esp_err_to_name(relay_err),
                         esp_err_to_name(buzzer_err),
                         esp_err_to_name(fan_err),
                         (unsigned long)error_log_count);
            }
        } else {
            error_log_count = 0U;
        }

        uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000);
        if (now_ms - s_last_snapshot_ms >= 60000U &&
            actuator_lock(pdMS_TO_TICKS(ACTUATOR_LOCK_TIMEOUT_MS))) {
            log_actuator_snapshot_locked();
            actuator_unlock();
        }
        if (now_ms - s_last_sys_log_ms >= 60000U) {
            s_last_sys_log_ms = now_ms;
            log_sys_state();
        }
    }
}

static void onoff_report_task(void *arg)
{
    (void)arg;
    esp_task_wdt_add(NULL);

    while (true) {
        /* 分 10 段喂狗：单次 10 s 等待会超过 5 s 的 TWDT 超时。 */
        for (int i = 0; i < 10; ++i) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            esp_task_wdt_reset();
        }

        bool relay_on = false;
        if (actuator_lock(pdMS_TO_TICKS(ACTUATOR_LOCK_TIMEOUT_MS))) {
            relay_on = s_relay_last_accepted_on;
            actuator_unlock();
        } else {
            ESP_LOGW(TAG, "ONOFF report skipped: actuator lock unavailable");
            continue;
        }

        if (!esp_zb_lock_acquire(pdMS_TO_TICKS(1000))) {
            ESP_LOGW(TAG, "ONOFF report skipped: Zigbee lock unavailable");
            continue;
        }

        uint16_t short_addr = esp_zb_get_short_address();
        if (!short_address_is_usable(short_addr)) {
            esp_zb_lock_release();
            continue;
        }

        uint8_t value = relay_on ? 1U : 0U;
        esp_err_t err = ESP_OK;
        esp_zb_zcl_status_t zcl_status = esp_zb_zcl_set_attribute_val(
            CONTROL_ENDPOINT, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
            ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
            ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, &value, false);
        if (zcl_status != ESP_ZB_ZCL_STATUS_SUCCESS) {
            ESP_LOGW(TAG, "ONOFF local attribute update failed: status=%d",
                     (int)zcl_status);
            err = ESP_FAIL;
        } else {
            esp_zb_zcl_report_attr_cmd_t req = {
                .zcl_basic_cmd = {
                    .dst_addr_u.addr_short = COORDINATOR_SHORT_ADDR,
                    .dst_endpoint = EP_SENSOR,
                    .src_endpoint = CONTROL_ENDPOINT,
                },
                .address_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
                .clusterID = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
                .direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI,
                .manuf_specific = 0,
                .manuf_code = 0,
                .attributeID = ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID,
            };
            err = esp_zb_zcl_report_attr_cmd_req(&req);
        }
        esp_zb_lock_release();
        esp_task_wdt_reset();

        if (err == ESP_OK) {
            ESP_LOGI(TAG, "ONOFF report sent short=0x%04x value=%u",
                     (unsigned int)short_addr, value);
        } else {
            ESP_LOGW(TAG, "ONOFF report failed: %s", esp_err_to_name(err));
        }
    }
}

static void schedule_rejoin(const char *reason, uint32_t delay_ms);

static void bdb_steering_cb(uint8_t mode_mask)
{
    if (s_join_settled) {
        ESP_LOGW(TAG, "ignore stale steering request after association");
        return;
    }
    s_rejoin_pending = false;
    esp_err_t err = esp_zb_bdb_start_top_level_commissioning(mode_mask);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "steering start failed: %s", esp_err_to_name(err));
        schedule_rejoin("steering start failed", 5000);
    }
}

static void schedule_rejoin(const char *reason, uint32_t delay_ms)
{
    if (s_rejoin_pending) {
        return;
    }
    s_join_settled = false;
    s_rejoin_pending = true;
    esp_zb_set_tx_power(8);
    ESP_LOGW(TAG, "%s; retry steering at +8 dBm in %lu ms",
             reason, (unsigned long)delay_ms);
    esp_zb_scheduler_alarm((esp_zb_callback_t)bdb_steering_cb,
                           ESP_ZB_BDB_MODE_NETWORK_STEERING, delay_ms);
}

void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct)
{
    const uint32_t *p_sg_p = signal_struct->p_app_signal;
    esp_err_t err_status = signal_struct->esp_err_status;
    esp_zb_app_signal_type_t sig_type = *p_sg_p;

    switch (sig_type) {
    case ESP_ZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "initialize Zigbee stack");
        ESP_ERROR_CHECK(esp_zb_bdb_start_top_level_commissioning(
            ESP_ZB_BDB_MODE_INITIALIZATION));
        break;
    case ESP_ZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case ESP_ZB_BDB_SIGNAL_DEVICE_REBOOT:
        if (err_status == ESP_OK) {
            if (esp_zb_bdb_is_factory_new()) {
                ESP_LOGI(TAG, "factory-new: scan and join on channel 26");
                ESP_ERROR_CHECK(esp_zb_bdb_start_top_level_commissioning(
                    ESP_ZB_BDB_MODE_NETWORK_STEERING));
            } else if (short_address_is_usable(esp_zb_get_short_address())) {
                s_join_settled = true;
                ESP_LOGI(TAG, "rebooted with prior Zigbee state");
                esp_zb_set_tx_power(8);
            } else {
                schedule_rejoin("prior Zigbee state has no usable short address",
                                2000);
            }
        } else {
            ESP_LOGE(TAG, "device start failed: %s",
                     esp_err_to_name(err_status));
            schedule_rejoin("device start failed", 5000);
        }
        break;
    case ESP_ZB_BDB_SIGNAL_STEERING:
        if (err_status == ESP_OK) {
            s_join_settled = true;
            s_rejoin_pending = false;
            esp_zb_set_tx_power(8);
            esp_zb_scheduler_alarm_cancel((esp_zb_callback_t)bdb_steering_cb,
                                          ESP_ZB_BDB_MODE_NETWORK_STEERING);
            esp_zb_ieee_addr_t ext_pan;
            esp_zb_get_extended_pan_id(ext_pan);
            ESP_LOGI(TAG,
                     "JOINED PAN=0x%04x channel=%d short=0x%04x xpan=%02x:%02x:%02x:%02x:%02x:%02x:%02x:%02x",
                     (unsigned int)esp_zb_get_pan_id(),
                     esp_zb_get_current_channel(),
                     (unsigned int)esp_zb_get_short_address(),
                     ext_pan[7], ext_pan[6], ext_pan[5], ext_pan[4],
                     ext_pan[3], ext_pan[2], ext_pan[1], ext_pan[0]);
        } else {
            esp_zb_bdb_commissioning_status_t bdb_status =
                esp_zb_get_bdb_commissioning_status();
            uint16_t short_addr = esp_zb_get_short_address();
            ESP_LOGW(TAG,
                     "STEERING_RESULT status=%s bdb=%d short=0x%04x",
                     esp_err_to_name(err_status), (int)bdb_status,
                     (unsigned int)short_addr);
            if ((bdb_status == ESP_ZB_BDB_STATUS_DEV_ANNCE_SEND_FAILURE ||
                 bdb_status == ESP_ZB_BDB_STATUS_ON_A_NETWORK) &&
                short_address_is_usable(short_addr)) {
                s_join_settled = true;
                s_rejoin_pending = false;
                esp_zb_set_tx_power(8);
                esp_zb_scheduler_alarm_cancel(
                    (esp_zb_callback_t)bdb_steering_cb,
                    ESP_ZB_BDB_MODE_NETWORK_STEERING);
                ESP_LOGW(TAG, "provisional association accepted bdb=%d",
                         (int)bdb_status);
            } else {
                ESP_LOGW(TAG, "retry steering in 5 seconds");
                schedule_rejoin("steering failed", 5000);
            }
        }
        break;
    case ESP_ZB_ZDO_DEVICE_UNAVAILABLE:
        schedule_rejoin("parent unavailable", 2000);
        break;
    default:
        ESP_LOGI(TAG, "signal=%s(0x%x) status=%s",
                 esp_zb_zdo_signal_to_string(sig_type), sig_type,
                 esp_err_to_name(err_status));
        break;
    }
}

static esp_zb_ep_list_t *create_control_ep(void)
{
    esp_zb_on_off_light_cfg_t light_cfg = ESP_ZB_DEFAULT_ON_OFF_LIGHT_CONFIG();
    esp_zb_ep_list_t *ep_list =
        esp_zb_on_off_light_ep_create(CONTROL_ENDPOINT, &light_cfg);
    if (ep_list == NULL) {
        return NULL;
    }

    esp_zb_cluster_list_t *clusters =
        esp_zb_ep_list_get_ep(ep_list, CONTROL_ENDPOINT);
    if (clusters == NULL) {
        return NULL;
    }
    if (esp_zb_cluster_list_add_custom_cluster(
            clusters, esp_zb_zcl_attr_list_create(RF_POWER_CLUSTER_ID),
            ESP_ZB_ZCL_CLUSTER_SERVER_ROLE) != ESP_OK) {
        return NULL;
    }
    return ep_list;
}

static void zigbee_task(void *arg)
{
    (void)arg;
    esp_zb_cfg_t cfg = {
        .esp_zb_role = ESP_ZB_DEVICE_TYPE_ED,
        .install_code_policy = false,
        .nwk_cfg.zed_cfg = {
            .ed_timeout = ESP_ZB_ED_AGING_TIMEOUT_64MIN,
            .keep_alive = 3000,
        },
    };
    esp_zb_init(&cfg);

    esp_zb_ep_list_t *ep = create_control_ep();
    ESP_ERROR_CHECK(ep != NULL ? ESP_OK : ESP_FAIL);
    esp_zb_device_register(ep);
    esp_zb_core_action_handler_register(zb_action_handler);
    esp_zb_aps_data_indication_handler_register(rf_aps_indication_cb);
    esp_zb_set_rx_on_when_idle(true);

    ESP_ERROR_CHECK(
        esp_zb_set_primary_network_channel_set(CONTROL_CHANNEL_MASK));
    esp_zb_set_tx_power(8);
    /*
     * Lab prototype: do not request a fresh TCLK exchange. The coordinator
     * may be unable to complete it, which previously removed this node from
     * the network shortly after joining.
     */
    esp_zb_secur_link_key_exchange_required_set(false);
    ESP_ERROR_CHECK(esp_zb_start(false));
    esp_zb_stack_main_loop();
}

static void init_actuators(void)
{
    s_actuator_lock = xSemaphoreCreateMutexStatic(&s_actuator_lock_storage);
    ESP_ERROR_CHECK(s_actuator_lock != NULL ? ESP_OK : ESP_ERR_NO_MEM);

    const iot_relay_config_t relay_cfg = {
        .gpio = RELAY_GPIO,
        .active_low = true,
        .max_on_ms = IOT_RELAY_MAX_ON_MS_DEFAULT,
    };
    ESP_ERROR_CHECK(iot_relay_init(&relay_cfg, &s_relay));
    s_relay_last_accepted_on = false;

    const iot_buzzer_config_t buzzer_cfg = {
        .gpio = BUZZER_GPIO,
        .active_low = true,
        .max_on_ms = IOT_BUZZER_MAX_ON_MS_DEFAULT,
    };
    ESP_ERROR_CHECK(iot_buzzer_init(&buzzer_cfg, &s_buzzer));

    const iot_fan_config_t fan_cfg = {
        .ina_gpio = FAN_INA_GPIO,
        .inb_gpio = FAN_INB_GPIO,
        .active_low = true,
        .dead_time_ms = IOT_FAN_DEAD_TIME_MS_DEFAULT,
    };
    ESP_ERROR_CHECK(iot_fan_init(&fan_cfg, &s_fan));

    const iot_servo_config_t servo_cfg = {
        .gpio = SERVO_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer = LEDC_TIMER_0,
        .channel = LEDC_CHANNEL_0,
        .min_pulse_us = IOT_SERVO_PULSE_MIN_US_DEFAULT,
        .max_pulse_us = IOT_SERVO_PULSE_MAX_US_DEFAULT,
        .safe_pulse_us = IOT_SERVO_PULSE_SAFE_US_DEFAULT,
        .freq_hz = IOT_SERVO_FREQ_HZ_DEFAULT,
        .duty_resolution = LEDC_TIMER_14_BIT,
    };
    ESP_ERROR_CHECK(iot_servo_init(&servo_cfg, &s_servo));

    const iot_ws2812_config_t ws2812_cfg = {
        .gpio = WS2812_GPIO,
        .resolution_hz = IOT_WS2812_RESOLUTION_HZ_DEFAULT,
        .max_channel = 255U,
        .timeout_ms = IOT_WS2812_TIMEOUT_MS_DEFAULT,
    };
    ESP_ERROR_CHECK(iot_ws2812_init(&ws2812_cfg, &s_ws2812));
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_LOGI(TAG, "reset reason=%d", (int)esp_reset_reason());
    init_actuators();
    ESP_LOGI(TAG,
             "started in safe defaults: relay OFF, buzzer OFF, fan STOP, servo 1500us, RGB black");
    if (actuator_lock(pdMS_TO_TICKS(ACTUATOR_LOCK_TIMEOUT_MS))) {
        log_actuator_snapshot_locked();
        actuator_unlock();
    }

    ESP_ERROR_CHECK(xTaskCreate(zigbee_task, "zb_control", 8192, NULL, 5,
                                &s_zigbee_task_handle) == pdPASS
                        ? ESP_OK
                        : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(onoff_report_task, "zb_onoff_report", 4096,
                                NULL, 4, &s_onoff_report_handle) == pdPASS
                        ? ESP_OK
                        : ESP_ERR_NO_MEM);
    /* 3072 B overflowed on the first 60 s ACT_STATE snapshot (ESP_LOG path).
     * 5120 B ran but left only ~1.2 KB free (the snapshot JSON alone is 640 B),
     * so 6144 B keeps a safer margin for the tick + snapshot task. */
    ESP_ERROR_CHECK(xTaskCreate(actuator_tick_task, "actuator_tick", 6144,
                                NULL, 4, &s_actuator_tick_handle) == pdPASS
                        ? ESP_OK
                        : ESP_ERR_NO_MEM);

}

/**
                 "\"th_ok\":%s,\"lux_ok\":%s,\"pres_ok\":%s,\"ens_valid\":%s,\"ens_err\":%s,\"aqi\":%u,\"bmp_ok\":%s,\"pressure_hpa\":%.1f,"
                 "\"radar\":{\"state\":%u,\"move_cm\":%u,\"move_e\":%u,\"static_cm\":%u,\"static_e\":%u,\"detect_cm\":%u}}",
 * - Joins Zigbee network (End Device, channel 26)
 * - Reads AHT20 (temp/hum) + BH1750 (lux) over I2C
 * - Reports sensor values via standard ZCL attribute reports to coordinator
 *   (EP10, HA profile, Temperature/Humidity/Illuminance Measurement clusters)
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stddef.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_system.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_zigbee_core.h"
#include "zcl/esp_zigbee_zcl_command.h"
#include "nwk/esp_zigbee_nwk.h"
#include "aps/esp_zigbee_aps.h"
#include "driver/i2c_master.h"
#include "iot_i2c_bus.h"
#include "iot_sensor_core.h"
#include "iot_sensor_aht21.h"
#include "iot_sensor_bh1750.h"
#include "iot_actuator_relay.h"
#include "driver/gpio.h"
#define ENS160_USE_DRIVER       1
#if ENS160_USE_DRIVER
#include "iot_sensor_ens160.h"
#else
#include "ens160.h"
#endif
#define LD2410C_USE_DRIVER      1
#if LD2410C_USE_DRIVER
#include "iot_sensor_ld2410c.h"
#else
#include "ld2410c.h"
#include "ld2410c_uart.h"
#endif
#include "ssd1306.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "iot_usb_serial_jtag.h"
#include "iot_usb_sleep_policy.h"
#include "iot_log_throttle.h"

// ==================== Configuration ====================

#define I2C_SDA_PIN             2
#define I2C_SCL_PIN             3
#define I2C_FREQ_HZ             100000
#define I2C_TIMEOUT_MS          100
#define I2C_SCAN_TIMEOUT_MS     50
#define I2C_BUS_REINIT_FAILURES 3
#define I2C_GUARD_TIMEOUT_MS    1000
#define OLED_RELEASE_TIMEOUT_MS 8000

#define AHT20_ADDR              0x38
#define BH1750_ADDR             0x23
#define AHT20_USE_DRIVER        1
#define BH1750_USE_DRIVER       1
#define BMP280_USE_DRIVER       1
#define MPU6050_USE_DRIVER      1

#if BMP280_USE_DRIVER
#include "iot_sensor_bmp280.h"
#else
#include "bmp280.h"
#endif

#if MPU6050_USE_DRIVER
#include "iot_sensor_mpu6050.h"
#else
#include "mpu6050.h"
#endif

#define AHT20_STATUS_BUSY       0x80
#define AHT20_STATUS_CALIBRATED 0x08
#define AHT20_DATA_LEN          7
#define AHT20_CRC_INIT          0xff
#define AHT20_CRC_POLYNOMIAL    0x31
#define AHT20_POWERUP_DELAY_MS  40
#define AHT20_MEASURE_DELAY_MS  80

#define AHT20_TEMP_MIN_C        (-40.0f)
#define AHT20_TEMP_MAX_C        85.0f
#define AHT20_HUM_MIN_PCT       0.0f
#define AHT20_HUM_MAX_PCT       100.0f
#define BH1750_LUX_MAX          60000.0f

#define SENSOR_INTERVAL_MS      180000  // 3 min (P1 low-power); radar stays 500ms continuous
#define LIGHT_SLEEP_MAX_MS      500     // P1: active light sleep cap; kept short so radar 500ms polling tolerates it
/* 仅调试构建的离网采样周期；生产构建不会走到该分支。 */
#define OFFLINE_SAMPLE_INTERVAL_MS 30000
#define REPORT_GAP_MS           200     // gap between the 3 ZCL reports
#define REPORT_SEND_ATTEMPTS    3       // immediate retries if the ZCL stack refuses a report
#define REPORT_RETRY_DELAY_MS   200
#define REPORT_APS_REPAIRS      2       // extra full-cache repairs after APS send failure
#define REPORT_STATS_MS         60000
#define RELAY_REPORT_RETRY_MS   500
#define RELAY_REPORT_MAX_TRIES  3
#define REPORT_APS_RADIUS       10
#define ZIGBEE_LINK_RESTEER_DELAY_MS  1000
#define ZIGBEE_STEERING_FAIL_RETRY_MS 5000
#define ZIGBEE_BDB_BUSY_RETRY_MS   60000
#define ZB_UNAVAILABLE_VERIFY_DELAY_MS 10000
#define LINK_PROBE_MAX_ATTEMPTS    4
#define LINK_PROBE_RETRY_MS        1500
#define ZB_REJOIN_CANDIDATE_VERIFY_DELAY_MS 30000
#define ZB_REJOIN_CANDIDATE_FIRST_PROBE_MS 2000
#define ZB_REJOIN_CANDIDATE_PROBE_MAX_ATTEMPTS 10
#define ZB_REJOIN_CANDIDATE_PROBE_RETRY_MS 2500
#define LINK_PROBE_RETIRED_COUNT 16
#define LINK_PROBE_RETIRED_TICKS pdMS_TO_TICKS(60000)
#define ZIGBEE_RECENT_STEERING_ATTEMPT_MS 90000
#define ZIGBEE_STALE_COMMISSIONING_WINDOW_MS 2000
#define ZIGBEE_OFFLINE_LOG_INTERVAL_MS 60000U
/* Driver health + heap/stack summary. One line per window keeps the normal
 * periodic path quiet while still giving a bounded baseline in logs. */
#define HEALTH_LOG_INTERVAL_MS 300000U

// Minimal ZCL Report Attributes frame used by the raw APS path below.
#define ZCL_FRAME_REPORT_SERVER_TO_CLIENT  0x18
#define ZCL_CMD_REPORT_ATTRIBUTES          0x0a
#define ZCL_TYPE_BOOLEAN                0x10
#define ZCL_TYPE_8BIT_BITMAP              0x18
#define ZCL_TYPE_UNSIGNED_8BIT             0x20
#define ZCL_TYPE_UNSIGNED_16BIT            0x21
#define ZCL_TYPE_UNSIGNED_24BIT            0x22
#define ZCL_TYPE_UNSIGNED_64BIT            0x27
#define ZCL_TYPE_SIGNED_16BIT              0x29
#define ZCL_TYPE_SINGLE_PRECISION          0x39

#define RF_POWER_CLUSTER_ID    0xFC10
#define TVOC_CLUSTER_ID        0xFC11
#define TVOC_ATTR_MEASURED_VALUE_ID  0x0000
#define RADAR_CLUSTER_ID           0xFC12
#define RADAR_ATTR_TARGET_STATE_ID  0x0000
#define RADAR_ATTR_MOVING_DIST_ID   0x0001
#define RADAR_ATTR_MOVING_ENERGY_ID 0x0002
#define RADAR_ATTR_STATIC_DIST_ID  0x0003
#define RADAR_ATTR_STATIC_ENERGY_ID 0x0004
#define RADAR_ATTR_DETECT_DIST_ID  0x0005
// Private cluster carrying the binary sample metadata frame (v1).
#define META_CLUSTER_ID            0xFC13
#define META_ATTR_WORD0_ID         0x0000
#define META_ATTR_WORD1_ID         0x0001
#define META_ATTR_TAIL_ID          0x0002
#define META_REPORT_INTERVAL_MS    60000U
#define RF_PACKET_MAGIC0       0x52  // 'R'
#define RF_PACKET_MAGIC1       0x46  // 'F'
#define RF_PACKET_VERSION      2
#define RF_PACKET_V1_LEN       6
#define RF_PACKET_LEN          8
#define RF_CMD_QUERY           1
#define RF_CMD_SET             2
#define RF_CMD_REPORT          3
// Gateway remote control (P1 extension, 2026-10-29): reuse the same private
// APS channel (0xFC10, V2 8-byte frame). Command codes 0x10/0x11 toggle the
// debug/low-power mode at runtime; 0x12 sets the sensor report interval in
// units of 10 seconds. They are handled before the legacy RF power commands.
#define RF_CMD_DEBUG_ON        0x10
#define RF_CMD_DEBUG_OFF       0x11
#define RF_CMD_SET_REPORT_INTERVAL 0x12
#define RF_MODE_AUTO           0
#define RF_MODE_MANUAL         1
#define RF_MODE_UNKNOWN        0xFF
#define RF_TASK_REMOTE_BIT     (1u << 0)
#define RF_TASK_SAVE_BIT       (1u << 1)
#define RF_TASK_REPORT_BIT     (1u << 2)
#define RF_APS_FAIL_WINDOW_MS     60000
#define RF_APS_FAIL_LIMIT         4
#define RF_APS_RAISE_COOLDOWN_MS  90000
#define RF_CONNECTED_SETTLE_MS    30000
#define RF_COMMISSION_FAIL_LIMIT  4
#define RF_COMMISSION_GRACE_MS    45000

#define EP_SENSOR               10      // endpoint on both node and gateway
#define RELAY_GPIO              GPIO_NUM_4  // co-located relay (LOW=energize)
#define COORDINATOR_SHORT_ADDR  0x0000

#define INSTALLCODE_POLICY      false
#define ESP_ZB_CHANNEL_MASK     (1l << 26)
// Zigbee TX power policy. The controller learns the actual level; these are
// installation limits, not a fixed power that must be edited for every position.
// AUTO_MIN/AUTO_MAX should be values present in s_rf_power_table below.
#define ZIGBEE_NODE_TX_POWER_HW_MIN_DBM    (-15)
#define ZIGBEE_NODE_TX_POWER_HW_MAX_DBM    (20)
#define ZIGBEE_NODE_TX_POWER_START_DBM     (-10)
#define ZIGBEE_NODE_TX_POWER_AUTO_MIN_DBM  (-10)
#define ZIGBEE_NODE_TX_POWER_AUTO_MAX_DBM  (20)
#define ZIGBEE_POWER_LEVEL_IS_SUPPORTED(p) \
    (((p) == -10) || ((p) == 0) || ((p) == 8) || ((p) == 14) || \
     ((p) == 18) || ((p) == 20))

_Static_assert(ZIGBEE_NODE_TX_POWER_HW_MIN_DBM >= -15 &&
               ZIGBEE_NODE_TX_POWER_HW_MAX_DBM <= 20,
               "ESP32-C6 Zigbee TX power hardware range is -15..20 dBm");
_Static_assert(ZIGBEE_POWER_LEVEL_IS_SUPPORTED(ZIGBEE_NODE_TX_POWER_START_DBM),
               "ZIGBEE_NODE_TX_POWER_START_DBM must exactly match a power-table level");
_Static_assert(ZIGBEE_POWER_LEVEL_IS_SUPPORTED(ZIGBEE_NODE_TX_POWER_AUTO_MIN_DBM),
               "ZIGBEE_NODE_TX_POWER_AUTO_MIN_DBM must exactly match a power-table level");
_Static_assert(ZIGBEE_POWER_LEVEL_IS_SUPPORTED(ZIGBEE_NODE_TX_POWER_AUTO_MAX_DBM),
               "ZIGBEE_NODE_TX_POWER_AUTO_MAX_DBM must exactly match a power-table level");
_Static_assert(ZIGBEE_NODE_TX_POWER_AUTO_MIN_DBM <= ZIGBEE_NODE_TX_POWER_AUTO_MAX_DBM &&
               ZIGBEE_NODE_TX_POWER_START_DBM >= ZIGBEE_NODE_TX_POWER_AUTO_MIN_DBM &&
               ZIGBEE_NODE_TX_POWER_START_DBM <= ZIGBEE_NODE_TX_POWER_AUTO_MAX_DBM &&
               ZIGBEE_NODE_TX_POWER_AUTO_MIN_DBM >= ZIGBEE_NODE_TX_POWER_HW_MIN_DBM &&
               ZIGBEE_NODE_TX_POWER_AUTO_MAX_DBM <= ZIGBEE_NODE_TX_POWER_HW_MAX_DBM,
               "Zigbee startup TX power must lie within the automatic power bounds");

// Zigbee End Device config
#define ESP_ZB_ZED_CONFIG()                         \
    {                                               \
        .esp_zb_role = ESP_ZB_DEVICE_TYPE_ED,       \
        .install_code_policy = INSTALLCODE_POLICY,  \
        .nwk_cfg.zed_cfg = {                        \
            .ed_timeout = ESP_ZB_ED_AGING_TIMEOUT_64MIN, \
            .keep_alive = 3000,                     \
        },                                          \
    }

// ==================== Globals ====================

static const char *TAG = "zb-sensor";

static volatile bool s_zigbee_connected = false;
static volatile bool s_network_steering_pending = false;
static volatile bool s_link_resteer_forced = false;
static uint32_t s_bdb_busy_since_ms = 0;
static uint32_t s_last_steering_attempt_ms = 0;
static uint32_t s_rejoin_candidate_ms = 0;
static iot_log_throttle_t s_log_steering;
static iot_log_throttle_t s_log_rejoin;
static iot_log_throttle_t s_log_waiting;
static uint16_t s_short_addr = 0;
static TaskHandle_t s_sensor_task_handle = NULL;

// P1: runtime report interval (ms). Defaults to SENSOR_INTERVAL_MS (3 min);
// the gateway can change it at runtime via RF_CMD_SET_REPORT_INTERVAL (unit:
// 10 s). RAM variable, resets to default after reboot.
static uint32_t s_sensor_interval_ms = SENSOR_INTERVAL_MS;
// P1: runtime debug/low-power mode. Written from the Zigbee callback context
// (via rf_power_task), read by sensor/power paths.
static volatile bool s_debug_mode = false;

#define SENSOR_NOTIFY_APS_FAIL_BIT  (1u << 0)
#define SENSOR_NOTIFY_LINK_PROBE_BIT (1u << 1)
#define SENSOR_NOTIFY_INTERVAL_BIT   (1u << 3)

// A single ZDO unavailable signal can refer to one failed NWK/MAC/APS packet.
// It does not by itself prove the parent relationship is gone. The signal
// handler sends one independent APS probe and only resteers if that probe does
// not receive a successful APS confirmation before the verification alarm.
typedef enum {
    LINK_PROBE_IDLE = 0,
    LINK_PROBE_ACTIVE,
} link_probe_state_t;

static volatile uint32_t s_device_unavailable_total = 0;
static volatile uint32_t s_device_unavailable_recovered = 0;
static volatile uint32_t s_device_unavailable_verify_resteers = 0;
static volatile uint32_t s_candidate_rejoin_total = 0;
static volatile uint32_t s_candidate_rejoin_verified = 0;
static volatile uint32_t s_link_probe_requests = 0;
static volatile uint32_t s_link_probe_sent = 0;
static volatile uint32_t s_link_probe_aps_failures = 0;
static portMUX_TYPE s_link_probe_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile link_probe_state_t s_link_probe_state = LINK_PROBE_IDLE;
static volatile uint8_t s_link_probe_expected_sequence = 0;
static volatile uint8_t s_link_probe_attempts = 0;
static volatile bool s_link_probe_in_flight = false;
static volatile bool s_link_probe_candidate = false;
static uint32_t s_link_probe_timeout_ms = ZB_UNAVAILABLE_VERIFY_DELAY_MS;
static uint32_t s_link_probe_retry_ms = LINK_PROBE_RETRY_MS;
static uint8_t s_link_probe_max_attempts = LINK_PROBE_MAX_ATTEMPTS;
static uint8_t s_zcl_report_sequence = 0;

typedef struct {
    bool used;
    uint8_t sequence;
    TickType_t expires_at;
} link_probe_retired_t;

static link_probe_retired_t s_link_probe_retired[LINK_PROBE_RETIRED_COUNT];

static void link_probe_reset_locked(void)
{
    s_link_probe_state = LINK_PROBE_IDLE;
    s_link_probe_expected_sequence = 0;
    s_link_probe_attempts = 0;
    s_link_probe_in_flight = false;
    s_link_probe_candidate = false;
}

static void link_probe_retire_locked(uint8_t sequence, TickType_t now)
{
    int slot = -1;
    int oldest = 0;

    for (int i = 0; i < LINK_PROBE_RETIRED_COUNT; ++i) {
        if (!s_link_probe_retired[i].used ||
            (int32_t)(now - s_link_probe_retired[i].expires_at) >= 0) {
            slot = i;
            break;
        }
        if ((int32_t)(s_link_probe_retired[i].expires_at -
                      s_link_probe_retired[oldest].expires_at) < 0) {
            oldest = i;
        }
    }
    if (slot < 0) {
        slot = oldest;
    }

    s_link_probe_retired[slot].used = true;
    s_link_probe_retired[slot].sequence = sequence;
    s_link_probe_retired[slot].expires_at =
        (TickType_t)(now + LINK_PROBE_RETIRED_TICKS);
}

static bool link_probe_take_retired_locked(uint8_t sequence, TickType_t now)
{
    for (int i = 0; i < LINK_PROBE_RETIRED_COUNT; ++i) {
        if (!s_link_probe_retired[i].used) {
            continue;
        }
        if ((int32_t)(now - s_link_probe_retired[i].expires_at) >= 0) {
            s_link_probe_retired[i].used = false;
            continue;
        }
        if (s_link_probe_retired[i].sequence == sequence) {
            s_link_probe_retired[i].used = false;
            return true;
        }
    }
    return false;
}

static void link_probe_cancel_active_preserve_retired(void)
{
    TickType_t now = xTaskGetTickCount();

    taskENTER_CRITICAL(&s_link_probe_lock);
    if (s_link_probe_state == LINK_PROBE_ACTIVE) {
        if (s_link_probe_in_flight) {
            link_probe_retire_locked(s_link_probe_expected_sequence, now);
        }
        link_probe_reset_locked();
    }
    taskEXIT_CRITICAL(&s_link_probe_lock);
}


// Both running-link probes and provisional-rejoin probes own the radio window.
// Keeping normal three-attribute batches out prevents the storm observed after
// a rejoin (dozens of failed APS frames before the parent path has settled).
static bool link_probe_blocks_reports(void)
{
    bool blocked;

    taskENTER_CRITICAL(&s_link_probe_lock);
    blocked = s_link_probe_state == LINK_PROBE_ACTIVE;
    taskEXIT_CRITICAL(&s_link_probe_lock);
    return blocked;
}

static bool link_probe_claim_send(uint8_t *sequence)
{
    bool claimed = false;

    taskENTER_CRITICAL(&s_link_probe_lock);
    if (s_link_probe_state == LINK_PROBE_ACTIVE && s_zigbee_connected) {
        *sequence = ++s_zcl_report_sequence;
        s_link_probe_expected_sequence = *sequence;
        s_link_probe_attempts++;
        s_link_probe_in_flight = true;
        claimed = true;
    }
    taskEXIT_CRITICAL(&s_link_probe_lock);
    return claimed;
}

static bool zcl_report_sequence_allocate(uint8_t *sequence)
{
    bool allocated = false;

    taskENTER_CRITICAL(&s_link_probe_lock);
    if (s_link_probe_state == LINK_PROBE_IDLE) {
        *sequence = ++s_zcl_report_sequence;
        allocated = true;
    }
    taskEXIT_CRITICAL(&s_link_probe_lock);
    return allocated;
}

static void link_probe_send_timer_cb(uint8_t unused);

// A local submission rejection means no APS transaction was started. Do not
// spend one of the APS retry attempts; release the in-flight slot and re-arm
// the same probe from the serialized ZBOSS scheduler callback.
static void link_probe_handle_local_submit_failure(uint8_t sequence,
                                                   const char *reason)
{
    bool retry = false;

    taskENTER_CRITICAL(&s_link_probe_lock);
    if (s_link_probe_state == LINK_PROBE_ACTIVE &&
        s_link_probe_expected_sequence == sequence) {
        if (s_link_probe_attempts > 0) {
            s_link_probe_attempts--;
        }
        s_link_probe_in_flight = false;
        retry = true;
    }
    taskEXIT_CRITICAL(&s_link_probe_lock);

    if (retry) {
        ESP_LOGW(TAG,
                 "Zigbee: %s probe seq=%u locally; retry in %lu ms",
                 reason, (unsigned)sequence,
                 (unsigned long)s_link_probe_retry_ms);
        esp_zb_scheduler_alarm_cancel(link_probe_send_timer_cb, 0);
        esp_zb_scheduler_alarm(link_probe_send_timer_cb, 0,
                               s_link_probe_retry_ms);
    }
}

// Latest valid scaled ZCL values. They are used only to repair a report that
// was accepted but later failed at APS level; a fresh I2C failure does not
// publish stale readings as a new sample.
typedef struct {
    int16_t temp;
    uint16_t hum;
    uint16_t lux;
    int16_t pressure;      /* ZCL Pressure: hPa * 10 (0.1 hPa) */
    uint16_t eco2;         /* ENS160 eCO2 in ppm */
    uint16_t tvoc;         /* ENS160 TVOC in ppb (custom cluster) */
    uint8_t  presence;     /* LD2410C occupancy: 1=occupied */
    uint8_t  radar_target_state; /* LD2410C UART: 0 无人 1 运动 2 静止 3 运动+静止 */
    uint16_t radar_moving_dist_cm;
    uint8_t  radar_moving_energy;
    uint16_t radar_static_dist_cm;
    uint8_t  radar_static_energy;
    uint16_t radar_detect_dist_cm;
    uint8_t valid_flags;
} sensor_sample_t;

#define SAMPLE_FLAG_TEMP        (1u << 0)
#define SAMPLE_FLAG_HUM         (1u << 1)
#define SAMPLE_FLAG_LUX         (1u << 2)
#define SAMPLE_FLAG_PRESSURE    (1u << 3)
#define SAMPLE_FLAG_ECO2        (1u << 4)
#define SAMPLE_FLAG_TVOC        (1u << 5)
#define SAMPLE_FLAG_PRESENCE    (1u << 6)
#define SAMPLE_FLAG_RADAR    (1u << 7)

typedef enum {
    SENSOR_READ_OK = 0,
    SENSOR_READ_BUS_ERROR,
    SENSOR_READ_INVALID,
} sensor_read_status_t;

static sensor_sample_t s_last_sample = {0};
static iot_sample_batch_meta_t s_sample_meta;
static uint32_t s_meta_report_failures;
static uint32_t s_sample_sequence = 0;

static portMUX_TYPE s_report_state_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool s_report_window_open = false;
static volatile uint8_t s_reports_in_flight = 0;
static volatile uint32_t s_aps_confirm_success = 0;
static volatile uint32_t s_aps_confirm_failure = 0;

static uint32_t s_i2c_th_failures = 0;
static uint32_t s_i2c_lux_failures = 0;
static uint32_t s_sensor_th_invalid = 0;
static uint32_t s_sensor_lux_invalid = 0;
static uint32_t s_th_fail_streak = 0;
static uint32_t s_lux_fail_streak = 0;
static uint32_t s_i2c_bus_resets = 0;
static uint32_t s_i2c_bus_reinits = 0;
static uint32_t s_report_attempts = 0;
static uint32_t s_report_enqueued = 0;
static uint32_t s_report_enqueue_failures = 0;
static uint32_t s_report_items_failed = 0;
static uint32_t s_report_rounds = 0;
static uint32_t s_report_repairs = 0;

static i2c_master_bus_handle_t s_i2c_bus = NULL;
static SemaphoreHandle_t s_i2c_guard = NULL;
/*
 * OLED 与传感器共享 I2C 总线。i2c_del_master_bus() 在仍有设备挂载时
 * 会返回 ESP_ERR_INVALID_STATE，因此重建前必须由 OLED 任务释放自己的
 * 设备句柄；否则总线重建永远不会成功。
 */
static volatile bool s_oled_task_running = false;
static volatile bool s_i2c_rebuild_request = false;
static volatile bool s_oled_released = true;
#if AHT20_USE_DRIVER || BH1750_USE_DRIVER || BMP280_USE_DRIVER || MPU6050_USE_DRIVER || ENS160_USE_DRIVER
static iot_i2c_bus_t s_sensor_bus;
#endif
#if AHT20_USE_DRIVER
static iot_aht21_handle_t s_aht21 = NULL;
#else
static i2c_master_dev_handle_t s_aht20_dev = NULL;
#endif
#if BH1750_USE_DRIVER
static iot_bh1750_handle_t s_bh1750 = NULL;
#else
static i2c_master_dev_handle_t s_bh1750_dev = NULL;
#endif
#if BMP280_USE_DRIVER
static iot_bmp280_handle_t s_bmp280 = NULL;
#else
static bmp280_handle_t s_bmp280 = NULL;
#endif
#if ENS160_USE_DRIVER
static iot_ens160_handle_t s_ens160 = NULL;
#else
static ens160_handle_t s_ens160 = NULL;
#endif
#if MPU6050_USE_DRIVER
static iot_mpu6050_handle_t s_mpu6050 = NULL;
#else
static mpu6050_handle_t s_mpu6050 = NULL;
#endif
#if LD2410C_USE_DRIVER
static iot_ld2410c_handle_t s_ld2410c = NULL;
#else
static ld2410c_handle_t s_ld2410c = NULL;
#endif

/* LD2410C UART 高频采样缓存（radar_sample_task 每 500ms 刷新，sensor_task 上报时读取） */
#if !LD2410C_USE_DRIVER
static bool              s_radar_uart_ready = false;
#endif
#if LD2410C_USE_DRIVER
static iot_ld2410c_sample_t s_radar_cache = {0};
#else
static ld2410c_sample_t s_radar_cache = {0};
#endif
static SemaphoreHandle_t s_radar_mutex = NULL;
static bool              s_radar_motion_latched = false;  /* 自上次上报以来是否检测到过运动 */

static bool aht21_health_snapshot(iot_driver_health_t *out)
{
#if AHT20_USE_DRIVER
    return s_aht21 != NULL && iot_aht21_get_health(s_aht21, out) == ESP_OK;
#else
    (void)out;
    return false;
#endif
}

static bool bh1750_health_snapshot(iot_driver_health_t *out)
{
#if BH1750_USE_DRIVER
    return s_bh1750 != NULL && iot_bh1750_get_health(s_bh1750, out) == ESP_OK;
#else
    (void)out;
    return false;
#endif
}

static bool bmp280_health_snapshot(iot_driver_health_t *out)
{
#if BMP280_USE_DRIVER
    return s_bmp280 != NULL && iot_bmp280_get_health(s_bmp280, out) == ESP_OK;
#else
    (void)out;
    return false;
#endif
}

static bool ens160_health_snapshot(iot_driver_health_t *out)
{
#if ENS160_USE_DRIVER
    return s_ens160 != NULL && iot_ens160_get_health(s_ens160, out) == ESP_OK;
#else
    (void)out;
    return false;
#endif
}

static bool mpu6050_health_snapshot(iot_driver_health_t *out)
{
#if MPU6050_USE_DRIVER
    return s_mpu6050 != NULL && iot_mpu6050_get_health(s_mpu6050, out) == ESP_OK;
#else
    (void)out;
    return false;
#endif
}

static bool ld2410c_health_snapshot(iot_driver_health_t *out)
{
#if LD2410C_USE_DRIVER
    return s_ld2410c != NULL && iot_ld2410c_get_health(s_ld2410c, out) == ESP_OK;
#else
    (void)out;
    return false;
#endif
}

// ==================== I2C bus / sensors ====================

static esp_err_t i2c_sensor_bus_deinit(void)
{
    esp_err_t err;

#if AHT20_USE_DRIVER
    if (s_aht21 != NULL) {
        err = iot_aht21_deinit(s_aht21);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2C: remove AHT21 driver failed: %s",
                     esp_err_to_name(err));
            return err;
        }
        s_aht21 = NULL;
    }
#endif

#if BH1750_USE_DRIVER
    if (s_bh1750 != NULL) {
        err = iot_bh1750_deinit(s_bh1750);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2C: remove BH1750 driver failed: %s",
                     esp_err_to_name(err));
            return err;
        }
        s_bh1750 = NULL;
    }
#endif

#if BMP280_USE_DRIVER
    if (s_bmp280 != NULL) {
        err = iot_bmp280_deinit(s_bmp280);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2C: remove BMP280 driver failed: %s",
                     esp_err_to_name(err));
            return err;
        }
        s_bmp280 = NULL;
    }
#endif

#if MPU6050_USE_DRIVER
    if (s_mpu6050 != NULL) {
        err = iot_mpu6050_deinit(s_mpu6050);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2C: remove IMU driver failed: %s",
                     esp_err_to_name(err));
            return err;
        }
        s_mpu6050 = NULL;
    }
#endif

#if ENS160_USE_DRIVER
    if (s_ens160 != NULL) {
        err = iot_ens160_deinit(s_ens160);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2C: remove ENS160 driver failed: %s",
                     esp_err_to_name(err));
            return err;
        }
        s_ens160 = NULL;
    }
#endif

#if AHT20_USE_DRIVER || BH1750_USE_DRIVER || BMP280_USE_DRIVER || MPU6050_USE_DRIVER || ENS160_USE_DRIVER
    if (s_sensor_bus.initialized || s_sensor_bus.handle != NULL) {
        err = iot_i2c_bus_deinit(&s_sensor_bus);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "I2C: detach sensor driver bus failed: %s",
                     esp_err_to_name(err));
            return err;
        }
    }
#endif

#if !AHT20_USE_DRIVER
    if (s_aht20_dev != NULL) {
        err = i2c_master_bus_rm_device(s_aht20_dev);
        if (err == ESP_OK) {
            s_aht20_dev = NULL;
        } else {
            ESP_LOGE(TAG, "I2C: remove AHT20 device failed: %s", esp_err_to_name(err));
            return err;
        }
    }
#endif

#if !BH1750_USE_DRIVER
    if (s_bh1750_dev != NULL) {
        err = i2c_master_bus_rm_device(s_bh1750_dev);
        if (err == ESP_OK) {
            s_bh1750_dev = NULL;
        } else {
            ESP_LOGE(TAG, "I2C: remove BH1750 device failed: %s", esp_err_to_name(err));
            return err;
        }
    }
#endif

    if (s_i2c_bus != NULL) {
        err = i2c_del_master_bus(s_i2c_bus);
        if (err == ESP_OK) {
            s_i2c_bus = NULL;
        } else {
            ESP_LOGE(TAG, "I2C: delete bus failed: %s", esp_err_to_name(err));
            return err;
        }
    }
    return ESP_OK;
}

static esp_err_t i2c_sensor_bus_init(void)
{
    i2c_master_bus_config_t bus_config = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = I2C_SDA_PIN,
        .scl_io_num = I2C_SCL_PIN,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags.enable_internal_pullup = true,
    };
#if AHT20_USE_DRIVER || BH1750_USE_DRIVER || BMP280_USE_DRIVER || MPU6050_USE_DRIVER || ENS160_USE_DRIVER
    iot_i2c_bus_config_t driver_bus_config = {
        .port = I2C_NUM_0,
        .sda_gpio = I2C_SDA_PIN,
        .scl_gpio = I2C_SCL_PIN,
        .scl_speed_hz = I2C_FREQ_HZ,
        .max_retries = 2,
        .enable_internal_pullup = true,
    };
#endif
#if !BH1750_USE_DRIVER
    i2c_device_config_t bh1750_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BH1750_ADDR,
        .scl_speed_hz = I2C_FREQ_HZ,
    };
#endif
    esp_err_t err;

    if (s_i2c_guard == NULL) {
        s_i2c_guard = xSemaphoreCreateRecursiveMutex();
        if (s_i2c_guard == NULL) {
            ESP_LOGE(TAG, "I2C: create guard mutex failed");
            return ESP_ERR_NO_MEM;
        }
    }

    // Rebuilding is only called from the sensor task, but make repeated calls
    // safe and ensure a partially initialized previous attempt is released.
    err = i2c_sensor_bus_deinit();
    if (err != ESP_OK) {
        return err;
    }

    err = i2c_new_master_bus(&bus_config, &s_i2c_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C: create bus failed: %s", esp_err_to_name(err));
        (void)i2c_sensor_bus_deinit();
        return err;
    }

#if AHT20_USE_DRIVER || BH1750_USE_DRIVER || BMP280_USE_DRIVER || MPU6050_USE_DRIVER || ENS160_USE_DRIVER
    err = iot_i2c_bus_attach(&s_sensor_bus, s_i2c_bus, &driver_bus_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C: attach sensor driver bus failed: %s",
                 esp_err_to_name(err));
        (void)i2c_sensor_bus_deinit();
        return err;
    }
#endif

#if !AHT20_USE_DRIVER
    i2c_device_config_t aht20_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AHT20_ADDR,
        .scl_speed_hz = I2C_FREQ_HZ,
    };
    err = i2c_master_bus_add_device(s_i2c_bus, &aht20_config, &s_aht20_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C: add AHT20 failed: %s", esp_err_to_name(err));
        (void)i2c_sensor_bus_deinit();
        return err;
    }
#endif

#if !BH1750_USE_DRIVER
    err = i2c_master_bus_add_device(s_i2c_bus, &bh1750_config, &s_bh1750_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C: add BH1750 failed: %s", esp_err_to_name(err));
        (void)i2c_sensor_bus_deinit();
        return err;
    }
#endif

    return ESP_OK;
}

static bool i2c_sensor_bus_ready(void)
{
    if (s_i2c_bus == NULL) {
        return false;
    }
#if AHT20_USE_DRIVER || BH1750_USE_DRIVER || BMP280_USE_DRIVER || MPU6050_USE_DRIVER || ENS160_USE_DRIVER
    if (!s_sensor_bus.initialized) {
        return false;
    }
#endif
#if !AHT20_USE_DRIVER
    if (s_aht20_dev == NULL) {
        return false;
    }
#endif
#if !BH1750_USE_DRIVER
    if (s_bh1750_dev == NULL) {
        return false;
    }
#endif
    return true;
}

static bool i2c_guard_take(const char *owner)
{
    if (s_i2c_guard == NULL) {
        ESP_LOGW(TAG, "I2C: guard unavailable for %s", owner);
        return false;
    }
    if (xSemaphoreTakeRecursive(s_i2c_guard,
                                pdMS_TO_TICKS(I2C_GUARD_TIMEOUT_MS)) != pdTRUE) {
        ESP_LOGW(TAG, "I2C: guard timeout for %s", owner);
        return false;
    }
    return true;
}

static void i2c_guard_give(void)
{
    (void)xSemaphoreGiveRecursive(s_i2c_guard);
}

static esp_err_t i2c_sensor_bus_rebuild(const char *reason)
{
    s_i2c_bus_reinits++;
    ESP_LOGW(TAG, "I2C: rebuilding bus because %s (#%lu)",
             reason, (unsigned long)s_i2c_bus_reinits);

    /*
     * OLED 设备也挂在同一条总线上，且 i2c_del_master_bus() 在设备列表
     * 非空时会拒绝删除。先请求 OLED 任务释放自己的设备，再重建总线；
     * 等待有上限，OLED 任务异常时不会把传感器任务永久卡死。
     */
    s_oled_released = !s_oled_task_running;
    s_i2c_rebuild_request = true;
    TickType_t deadline =
        xTaskGetTickCount() + pdMS_TO_TICKS(OLED_RELEASE_TIMEOUT_MS);
    while (!s_oled_released) {
        if ((int32_t)(deadline - xTaskGetTickCount()) <= 0) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (!s_oled_released) {
        s_i2c_rebuild_request = false;
        ESP_LOGE(TAG,
                 "I2C: OLED did not release bus within %u ms; rebuild aborted",
                 (unsigned)OLED_RELEASE_TIMEOUT_MS);
        return ESP_ERR_TIMEOUT;
    }

    if (!i2c_guard_take("bus rebuild")) {
        s_i2c_rebuild_request = false;
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_sensor_bus_init();
    i2c_guard_give();
    s_i2c_rebuild_request = false;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C: rebuild after %s failed: %s",
                 reason, esp_err_to_name(err));
    }

    return err;
}

#if !AHT20_USE_DRIVER || !BH1750_USE_DRIVER
static void i2c_maybe_recover_bus(const char *sensor, esp_err_t err)
{
    if (err != ESP_ERR_TIMEOUT || s_i2c_bus == NULL) {
        return;
    }

    s_i2c_bus_resets++;
    ESP_LOGW(TAG, "I2C: %s transaction timed out; resetting bus (#%lu)",
             sensor, (unsigned long)s_i2c_bus_resets);
    esp_err_t reset_err = i2c_master_bus_reset(s_i2c_bus);
    if (reset_err != ESP_OK) {
        ESP_LOGE(TAG, "I2C: bus reset failed after %s timeout: %s",
                 sensor, esp_err_to_name(reset_err));
    }
}
#endif

// ==================== AHT20 ====================

#if AHT20_USE_DRIVER
static bool aht20_init(void)
{
    iot_aht21_config_t config = {
        .bus = &s_sensor_bus,
        .address = AHT20_ADDR,
        .scl_speed_hz = I2C_FREQ_HZ,
        .timeout_ms = I2C_TIMEOUT_MS,
    };
    esp_err_t err;

    if (s_aht21 != NULL) {
        err = iot_aht21_recover(s_aht21);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "AHT21: driver recover failed: %s",
                     esp_err_to_name(err));
            return false;
        }
        ESP_LOGI(TAG, "AHT21: driver recovered");
        return true;
    }

    err = iot_aht21_init(&config, &s_aht21);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AHT21: driver init failed: %s", esp_err_to_name(err));
        return false;
    }

    ESP_LOGI(TAG, "AHT21: driver ready (addr=0x%02x)", AHT20_ADDR);
    return true;
}

static sensor_read_status_t aht20_read(float *temp, float *hum)
{
    iot_aht21_sample_t sample;
    esp_err_t err;

    if (s_aht21 == NULL) {
        return SENSOR_READ_BUS_ERROR;
    }

    err = iot_aht21_read(s_aht21, &sample);
    if (err == ESP_OK) {
        *temp = sample.temperature_c;
        *hum = sample.humidity_pct;
        return SENSOR_READ_OK;
    }
    if (err == ESP_ERR_INVALID_CRC || err == ESP_ERR_INVALID_RESPONSE) {
        ESP_LOGW(TAG, "AHT21: invalid sample: %s", esp_err_to_name(err));
        return SENSOR_READ_INVALID;
    }

    ESP_LOGW(TAG, "AHT21: read failed: %s", esp_err_to_name(err));
    return SENSOR_READ_BUS_ERROR;
}
#else
static bool aht20_init(void)
{
    uint8_t init_cmd[] = {0xBE, 0x08, 0x00};

    if (s_aht20_dev == NULL) {
        ESP_LOGW(TAG, "AHT20: init skipped because I2C device is not ready");
        return false;
    }

    esp_err_t err = i2c_master_transmit(s_aht20_dev, init_cmd, sizeof(init_cmd),
                                        I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AHT20: init command failed: %s", esp_err_to_name(err));
        return false;
    }

    vTaskDelay(pdMS_TO_TICKS(AHT20_POWERUP_DELAY_MS));
    return true;
}

static bool aht20_crc_valid(const uint8_t data[static AHT20_DATA_LEN])
{
    uint8_t crc = AHT20_CRC_INIT;

    // The final byte is the CRC; it covers status plus five measurement bytes.
    for (size_t i = 0; i < AHT20_DATA_LEN - 1; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80U) != 0 ? (uint8_t)((crc << 1) ^ AHT20_CRC_POLYNOMIAL)
                                     : (uint8_t)(crc << 1);
        }
    }

    return crc == data[AHT20_DATA_LEN - 1];
}

static sensor_read_status_t aht20_read(float *temp, float *hum)
{
    uint8_t trig_cmd[] = {0xAC, 0x33, 0x00};

    if (s_aht20_dev == NULL) {
        ESP_LOGW(TAG, "AHT20: measurement skipped because I2C device is not ready");
        return SENSOR_READ_BUS_ERROR;
    }
    // Status + five measurement bytes + CRC-8.
    uint8_t data[AHT20_DATA_LEN];

    esp_err_t err = i2c_master_transmit(s_aht20_dev, trig_cmd, sizeof(trig_cmd),
                                        I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AHT20: measurement trigger failed: %s", esp_err_to_name(err));
        i2c_maybe_recover_bus("AHT20 trigger", err);
        return SENSOR_READ_BUS_ERROR;
    }
    vTaskDelay(pdMS_TO_TICKS(AHT20_MEASURE_DELAY_MS));

    err = i2c_master_receive(s_aht20_dev, data, sizeof(data), I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AHT20: measurement receive failed: %s", esp_err_to_name(err));
        i2c_maybe_recover_bus("AHT20 receive", err);
        return SENSOR_READ_BUS_ERROR;
    }

    if ((data[0] & AHT20_STATUS_BUSY) != 0) {
        ESP_LOGW(TAG, "AHT20: measurement still busy, status=0x%02x", data[0]);
        return SENSOR_READ_INVALID;
    }
    if ((data[0] & AHT20_STATUS_CALIBRATED) == 0) {
        ESP_LOGW(TAG, "AHT20: not calibrated, status=0x%02x; reinitializing", data[0]);
        aht20_init();
        return SENSOR_READ_INVALID;
    }
    if (!aht20_crc_valid(data)) {
        ESP_LOGW(TAG,
                 "AHT20: bad measurement CRC, data=%02x %02x %02x %02x %02x %02x crc=%02x",
                 data[0], data[1], data[2], data[3], data[4], data[5], data[6]);
        return SENSOR_READ_INVALID;
    }

    uint32_t hum_raw = ((uint32_t)data[1] << 12) | ((uint32_t)data[2] << 4) | (data[3] >> 4);
    uint32_t temp_raw = (((uint32_t)data[3] & 0x0F) << 16) | ((uint32_t)data[4] << 8) | data[5];

    float measured_temp = (float)temp_raw / 1048576.0f * 200.0f - 50.0f;
    float measured_hum = (float)hum_raw / 1048576.0f * 100.0f;

    if (measured_temp < AHT20_TEMP_MIN_C || measured_temp > AHT20_TEMP_MAX_C ||
        measured_hum < AHT20_HUM_MIN_PCT || measured_hum > AHT20_HUM_MAX_PCT) {
        ESP_LOGW(TAG,
                 "AHT20: rejecting out-of-range sample temp=%.2f hum=%.2f status=0x%02x",
                 measured_temp, measured_hum, data[0]);
        return SENSOR_READ_INVALID;
    }

    *temp = measured_temp;
    *hum = measured_hum;
    return SENSOR_READ_OK;
}
#endif

// ==================== BH1750 ====================

#if BH1750_USE_DRIVER
static bool bh1750_init(void)
{
    iot_bh1750_config_t config = {
        .bus = &s_sensor_bus,
        .address = BH1750_ADDR,
        .scl_speed_hz = I2C_FREQ_HZ,
        .timeout_ms = I2C_TIMEOUT_MS,
        .mode = IOT_BH1750_MODE_CONTINUOUS_H,
    };
    esp_err_t err;

    if (s_bh1750 != NULL) {
        err = iot_bh1750_recover(s_bh1750);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "BH1750: driver recover failed: %s",
                     esp_err_to_name(err));
            return false;
        }
        ESP_LOGI(TAG, "BH1750: driver recovered");
        return true;
    }

    err = iot_bh1750_init(&config, &s_bh1750);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "BH1750: driver init failed: %s",
                 esp_err_to_name(err));
        return false;
    }

    ESP_LOGI(TAG, "BH1750: driver ready (addr=0x%02x)", BH1750_ADDR);
    return true;
}

static sensor_read_status_t bh1750_read(float *lux)
{
    iot_bh1750_sample_t sample;
    esp_err_t err;

    if (s_bh1750 == NULL) {
        return SENSOR_READ_BUS_ERROR;
    }

    err = iot_bh1750_read(s_bh1750, &sample);
    if (err == ESP_OK) {
        *lux = sample.lux;
        if (sample.saturated) {
            ESP_LOGW(TAG, "BH1750: sensor saturated, lux=%.1f", sample.lux);
        }
        return SENSOR_READ_OK;
    }
    if (err == ESP_ERR_INVALID_CRC || err == ESP_ERR_INVALID_RESPONSE) {
        ESP_LOGW(TAG, "BH1750: invalid sample: %s", esp_err_to_name(err));
        return SENSOR_READ_INVALID;
    }

    ESP_LOGW(TAG, "BH1750: read failed: %s", esp_err_to_name(err));
    return SENSOR_READ_BUS_ERROR;
}
#else
static bool bh1750_init(void)
{
    return s_bh1750_dev != NULL;
}

static sensor_read_status_t bh1750_read(float *lux)
{
    uint8_t cmd = 0x10;

    if (s_bh1750_dev == NULL) {
        ESP_LOGW(TAG, "BH1750: measurement skipped because I2C device is not ready");
        return SENSOR_READ_BUS_ERROR;
    }

    esp_err_t err = i2c_master_transmit(s_bh1750_dev, &cmd, sizeof(cmd), I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "BH1750: measurement trigger failed: %s", esp_err_to_name(err));
        i2c_maybe_recover_bus("BH1750 trigger", err);
        return SENSOR_READ_BUS_ERROR;
    }
    vTaskDelay(pdMS_TO_TICKS(180));

    uint8_t data[2];
    err = i2c_master_receive(s_bh1750_dev, data, sizeof(data), I2C_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "BH1750: measurement receive failed: %s", esp_err_to_name(err));
        i2c_maybe_recover_bus("BH1750 receive", err);
        return SENSOR_READ_BUS_ERROR;
    }

    uint16_t raw = ((uint16_t)data[0] << 8) | data[1];
    float measured_lux = (float)raw / 1.2f;
    if (measured_lux < 0.0f || measured_lux > BH1750_LUX_MAX) {
        ESP_LOGW(TAG, "BH1750: rejecting out-of-range lux=%.1f raw=0x%04x",
                 measured_lux, raw);
        return SENSOR_READ_INVALID;
    }

    *lux = measured_lux;
    return SENSOR_READ_OK;
}
#endif

static bool aht20_init_guarded(void)
{
    if (!i2c_guard_take("AHT21 init")) {
        return false;
    }
    bool ready = aht20_init();
    i2c_guard_give();
    return ready;
}

static sensor_read_status_t aht20_read_guarded(float *temp, float *hum)
{
    if (!i2c_guard_take("AHT21 read")) {
        return SENSOR_READ_BUS_ERROR;
    }
    sensor_read_status_t status = aht20_read(temp, hum);
    i2c_guard_give();
    return status;
}

static bool bh1750_init_guarded(void)
{
    if (!i2c_guard_take("BH1750 init")) {
        return false;
    }
    bool ready = bh1750_init();
    i2c_guard_give();
    return ready;
}

static sensor_read_status_t bh1750_read_guarded(float *lux)
{
    if (!i2c_guard_take("BH1750 read")) {
        return SENSOR_READ_BUS_ERROR;
    }
    sensor_read_status_t status = bh1750_read(lux);
    i2c_guard_give();
    return status;
}

static esp_err_t oled_init_guarded(ssd1306_config_t *cfg, ssd1306_handle_t *out)
{
    if (!i2c_guard_take("SSD1306 init")) {
        return ESP_ERR_TIMEOUT;
    }
    if (s_i2c_bus == NULL) {
        i2c_guard_give();
        return ESP_ERR_INVALID_STATE;
    }
    cfg->bus = s_i2c_bus;
    esp_err_t err = ssd1306_init(cfg, out);
    i2c_guard_give();
    return err;
}

static esp_err_t oled_flush_guarded(ssd1306_handle_t oled)
{
    if (!i2c_guard_take("SSD1306 flush")) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = ssd1306_flush(oled);
    i2c_guard_give();
    return err;
}

static esp_err_t oled_deinit_guarded(ssd1306_handle_t oled)
{
    if (!i2c_guard_take("SSD1306 deinit")) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = ssd1306_deinit(oled);
    i2c_guard_give();
    return err;
}

// ==================== Zigbee endpoint / clusters ====================

// Relay actuator co-located on this sensor node. The relay is 3.3V
// low-level triggered: drive the control pin LOW to energize it.
static iot_relay_handle_t s_relay = NULL;

typedef struct {
    bool in_flight;
    uint8_t sequence;
    uint8_t attempts;
} relay_report_state_t;

static portMUX_TYPE s_relay_report_lock = portMUX_INITIALIZER_UNLOCKED;
static relay_report_state_t s_relay_report = {0};
static void relay_state_report_timer_cb(uint8_t unused);

static void relay_report_reset(void)
{
    taskENTER_CRITICAL(&s_relay_report_lock);
    s_relay_report.in_flight = false;
    s_relay_report.sequence = 0;
    s_relay_report.attempts = 0;
    taskEXIT_CRITICAL(&s_relay_report_lock);
}

static void relay_report_schedule_retry(void)
{
    esp_zb_scheduler_alarm_cancel(relay_state_report_timer_cb, 0);
    esp_zb_scheduler_alarm(relay_state_report_timer_cb, 0,
                           RELAY_REPORT_RETRY_MS);
}

static bool relay_report_claim(uint8_t sequence, uint8_t *attempt_number)
{
    bool claimed = false;

    taskENTER_CRITICAL(&s_relay_report_lock);
    if (!s_relay_report.in_flight &&
        s_relay_report.attempts < RELAY_REPORT_MAX_TRIES) {
        s_relay_report.in_flight = true;
        s_relay_report.sequence = sequence;
        s_relay_report.attempts++;
        *attempt_number = s_relay_report.attempts;
        claimed = true;
    }
    taskEXIT_CRITICAL(&s_relay_report_lock);
    return claimed;
}

static void relay_report_release(void)
{
    taskENTER_CRITICAL(&s_relay_report_lock);
    s_relay_report.in_flight = false;
    taskEXIT_CRITICAL(&s_relay_report_lock);
}

static bool relay_report_take_confirm(uint8_t sequence,
                                      uint8_t *attempt_number,
                                      bool *can_retry)
{
    bool matched = false;

    taskENTER_CRITICAL(&s_relay_report_lock);
    if (s_relay_report.in_flight && s_relay_report.sequence == sequence) {
        s_relay_report.in_flight = false;
        *attempt_number = s_relay_report.attempts;
        *can_retry = s_relay_report.attempts < RELAY_REPORT_MAX_TRIES;
        matched = true;
    }
    taskEXIT_CRITICAL(&s_relay_report_lock);
    return matched;
}

static esp_err_t relay_set(bool on)
{
    if (s_relay == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = iot_relay_set(s_relay, on);
    iot_relay_state_t state;
    if (iot_relay_get_state(s_relay, &state) == ESP_OK) {
        ESP_LOGI(TAG,
                 "RELAY commanded=%d accepted=%d confirmed=%d switch_count=%lu sequence=%lu",
                 state.commanded_on, state.accepted_on, state.confirmed_on,
                 (unsigned long)state.switch_count,
                 (unsigned long)state.sequence);
    } else {
        ESP_LOGW(TAG, "RELAY state unavailable after command");
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "RELAY command failed: %s", esp_err_to_name(err));
    }
    return err;
}

static bool relay_accepted_on(void)
{
    iot_relay_state_t state;

    return s_relay != NULL &&
           iot_relay_get_state(s_relay, &state) == ESP_OK &&
           state.accepted_on && state.commanded_on;
}

// Send a one-shot standard ZCL attribute report so the gateway/cloud can show
// the actual actuator state. A short scheduler delay avoids transmitting in the
// middle of the incoming On/Off command processing.
static void relay_state_report_timer_cb(uint8_t unused)
{
    uint8_t value = relay_accepted_on() ? 1 : 0;
    uint8_t report_sequence;
    uint8_t attempt_number = 0;
    uint8_t asdu[3 + 2 + 1 + 1] = {0};
    esp_err_t err;

    (void)unused;

    // Sequence allocation is blocked during active link probes. Retry from a
    // scheduler alarm rather than dropping the already-executed state.
    if (!zcl_report_sequence_allocate(&report_sequence)) {
        ESP_LOGW(TAG, "RELAY state report waits for link-probe window");
        relay_report_schedule_retry();
        return;
    }
    if (!relay_report_claim(report_sequence, &attempt_number)) {
        ESP_LOGW(TAG, "RELAY state report busy or retry budget exhausted");
        return;
    }

    err = esp_zb_zcl_set_attribute_val(EP_SENSOR,
                                       ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
                                       ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
                                       ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID,
                                       &value, false);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "RELAY local state update failed: %s", esp_err_to_name(err));
        relay_report_release();
        if (attempt_number < RELAY_REPORT_MAX_TRIES) {
            relay_report_schedule_retry();
        }
        return;
    }

    asdu[0] = ZCL_FRAME_REPORT_SERVER_TO_CLIENT;
    asdu[1] = report_sequence;
    asdu[2] = ZCL_CMD_REPORT_ATTRIBUTES;
    asdu[3] = (uint8_t)(ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID & 0xff);
    asdu[4] = (uint8_t)(ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID >> 8);
    asdu[5] = ZCL_TYPE_BOOLEAN;
    asdu[6] = value;

    esp_zb_apsde_data_req_t req = {
        .dst_addr_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
        .dst_addr.addr_short = COORDINATOR_SHORT_ADDR,
        .dst_endpoint = EP_SENSOR,
        .profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
        .src_endpoint = EP_SENSOR,
        .asdu_length = sizeof(asdu),
        .asdu = asdu,
        .tx_options = ESP_ZB_APSDE_TX_OPT_SECURITY_ENABLED | ESP_ZB_APSDE_TX_OPT_ACK_TX,
        .use_alias = false,
        .alias_src_addr = 0,
        .alias_seq_num = 0,
        .radius = REPORT_APS_RADIUS,
    };

    err = esp_zb_aps_data_request(&req);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "RELAY state report rejected (attempt %u/%u): %s",
                 (unsigned)attempt_number, (unsigned)RELAY_REPORT_MAX_TRIES,
                 esp_err_to_name(err));
        relay_report_release();
        if (attempt_number < RELAY_REPORT_MAX_TRIES) {
            relay_report_schedule_retry();
        }
        return;
    }

    ESP_LOGI(TAG, "RELAY state report sent: %s attempt=%u/%u",
             value ? "ON" : "OFF",
             (unsigned)attempt_number, (unsigned)RELAY_REPORT_MAX_TRIES);
}

// The HA library delivers a standard On/Off command as an attribute-set
// action on cluster 0x0006.
static esp_err_t zb_action_handler(esp_zb_core_action_callback_id_t callback_id,
                                   const void *data)
{
    if (callback_id != ESP_ZB_CORE_SET_ATTR_VALUE_CB_ID) {
        return ESP_OK;
    }
    const esp_zb_zcl_set_attr_value_message_t *msg = data;
    if (msg->info.cluster == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF &&
        msg->attribute.id == ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID &&
        msg->attribute.data.size == 1 && msg->attribute.data.value != NULL) {
        bool on = (*(const uint8_t *)msg->attribute.data.value) != 0;
        (void)relay_set(on);
        relay_report_reset();
        esp_zb_scheduler_alarm_cancel(relay_state_report_timer_cb, 0);
        esp_zb_scheduler_alarm(relay_state_report_timer_cb, 0, 100);
    }
    return ESP_OK;
}

static esp_zb_ep_list_t *create_sensor_ep(void)
{
    esp_zb_ep_list_t *ep_list = esp_zb_ep_list_create();
    esp_zb_cluster_list_t *clusters = esp_zb_zcl_cluster_list_create();

    // Mandatory server clusters for an HA device
    esp_zb_basic_cluster_cfg_t basic_cfg = {
        .zcl_version = ESP_ZB_ZCL_BASIC_ZCL_VERSION_DEFAULT_VALUE,
        .power_source = 0x03,  // battery
    };
    esp_zb_identify_cluster_cfg_t identify_cfg = {
        .identify_time = ESP_ZB_ZCL_IDENTIFY_IDENTIFY_TIME_DEFAULT_VALUE,
    };
    esp_zb_cluster_list_add_basic_cluster(clusters,
        esp_zb_basic_cluster_create(&basic_cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_identify_cluster(clusters,
        esp_zb_identify_cluster_create(&identify_cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

    // Measurement server clusters; 0x8000/0xFFFF = invalid until first sample
    esp_zb_temperature_meas_cluster_cfg_t temp_cfg = {
        .measured_value = 0x8000, .min_value = -4000, .max_value = 8500,
    };
    esp_zb_humidity_meas_cluster_cfg_t hum_cfg = {
        .measured_value = 0xFFFF, .min_value = 0, .max_value = 10000,
    };
    esp_zb_illuminance_meas_cluster_cfg_t lux_cfg = {
        .measured_value = 0xFFFF, .min_value = 0, .max_value = 0xFFFD,
    };
    esp_zb_cluster_list_add_temperature_meas_cluster(clusters,
        esp_zb_temperature_meas_cluster_create(&temp_cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_humidity_meas_cluster(clusters,
        esp_zb_humidity_meas_cluster_create(&hum_cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    esp_zb_cluster_list_add_illuminance_meas_cluster(clusters,
        esp_zb_illuminance_meas_cluster_create(&lux_cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    // Pressure measurement: BMP280, hPa * 10 (0.1 hPa resolution)
    esp_zb_pressure_meas_cluster_cfg_t pressure_cfg = {
        .measured_value = 0x8000, .min_value = 3000, .max_value = 11000,
    };
    esp_zb_cluster_list_add_pressure_meas_cluster(clusters,
        esp_zb_pressure_meas_cluster_create(&pressure_cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    // Carbon dioxide measurement: ENS160 eCO2 (fraction of one)
    esp_zb_carbon_dioxide_measurement_cluster_cfg_t co2_cfg = {
        .measured_value = ESP_ZB_ZCL_VALUE_NaN,
        .min_measured_value = 0.0f,
        .max_measured_value = 1.0f,
    };
    esp_zb_cluster_list_add_carbon_dioxide_measurement_cluster(clusters,
        esp_zb_carbon_dioxide_measurement_cluster_create(&co2_cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    // Occupancy sensing: LD2410C radar presence
    esp_zb_occupancy_sensing_cluster_cfg_t occupancy_cfg = {
        .occupancy = 0,
        .sensor_type = ESP_ZB_ZCL_OCCUPANCY_SENSING_OCCUPANCY_SENSOR_TYPE_PIR,
        .sensor_type_bitmap = 0x01,
    };
    esp_zb_cluster_list_add_occupancy_sensing_cluster(clusters,
        esp_zb_occupancy_sensing_cluster_create(&occupancy_cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    // Private manufacturer-range cluster for ENS160 TVOC (ppb)
    uint16_t tvoc_default = 0;
    esp_zb_attribute_list_t *tvoc_attr_list = esp_zb_zcl_attr_list_create(TVOC_CLUSTER_ID);
    esp_zb_custom_cluster_add_custom_attr(tvoc_attr_list,
        TVOC_ATTR_MEASURED_VALUE_ID, ESP_ZB_ZCL_ATTR_TYPE_U16,
        ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &tvoc_default);
    esp_zb_cluster_list_add_custom_cluster(clusters, tvoc_attr_list,
        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    // Private manufacturer-range cluster for LD2410C radar (0xFC12)
    uint8_t  radar_state_default = 0;
    uint16_t radar_dist_default = 0;
    uint8_t  radar_energy_default = 0;
    esp_zb_attribute_list_t *radar_attr_list = esp_zb_zcl_attr_list_create(RADAR_CLUSTER_ID);
    esp_zb_custom_cluster_add_custom_attr(radar_attr_list, RADAR_ATTR_TARGET_STATE_ID,
        ESP_ZB_ZCL_ATTR_TYPE_8BITMAP, ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &radar_state_default);
    esp_zb_custom_cluster_add_custom_attr(radar_attr_list, RADAR_ATTR_MOVING_DIST_ID,
        ESP_ZB_ZCL_ATTR_TYPE_U16, ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &radar_dist_default);
    esp_zb_custom_cluster_add_custom_attr(radar_attr_list, RADAR_ATTR_MOVING_ENERGY_ID,
        ESP_ZB_ZCL_ATTR_TYPE_U8, ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &radar_energy_default);
    esp_zb_custom_cluster_add_custom_attr(radar_attr_list, RADAR_ATTR_STATIC_DIST_ID,
        ESP_ZB_ZCL_ATTR_TYPE_U16, ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &radar_dist_default);
    esp_zb_custom_cluster_add_custom_attr(radar_attr_list, RADAR_ATTR_STATIC_ENERGY_ID,
        ESP_ZB_ZCL_ATTR_TYPE_U8, ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &radar_energy_default);
    esp_zb_custom_cluster_add_custom_attr(radar_attr_list, RADAR_ATTR_DETECT_DIST_ID,
        ESP_ZB_ZCL_ATTR_TYPE_U16, ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &radar_dist_default);
    esp_zb_cluster_list_add_custom_cluster(clusters, radar_attr_list,
        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    // Private manufacturer-range cluster for the sample metadata frame (0xFC13).
    // Fixed-size numeric attributes avoid ZCL variable-length string semantics.
    uint64_t meta_word_default = 0;
    uint32_t meta_tail_default = 0;
    esp_zb_attribute_list_t *meta_attr_list = esp_zb_zcl_attr_list_create(META_CLUSTER_ID);
    esp_zb_custom_cluster_add_custom_attr(meta_attr_list, META_ATTR_WORD0_ID,
        ESP_ZB_ZCL_ATTR_TYPE_U64, ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &meta_word_default);
    esp_zb_custom_cluster_add_custom_attr(meta_attr_list, META_ATTR_WORD1_ID,
        ESP_ZB_ZCL_ATTR_TYPE_U64, ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &meta_word_default);
    esp_zb_custom_cluster_add_custom_attr(meta_attr_list, META_ATTR_TAIL_ID,
        ESP_ZB_ZCL_ATTR_TYPE_U24, ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY, &meta_tail_default);
    esp_zb_cluster_list_add_custom_cluster(clusters, meta_attr_list,
        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    // On/Off server cluster drives the co-located relay; off until commanded.
    esp_zb_on_off_cluster_cfg_t onoff_cfg = { .on_off = false };
    esp_zb_cluster_list_add_on_off_cluster(clusters,
        esp_zb_on_off_cluster_create(&onoff_cfg), ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
    // Private manufacturer-range cluster used only by the gateway for ATPC.
    esp_zb_cluster_list_add_custom_cluster(clusters,
        esp_zb_zcl_attr_list_create(RF_POWER_CLUSTER_ID),
        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);

    esp_zb_endpoint_config_t ep_cfg = {
        .endpoint = EP_SENSOR,
        .app_profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .app_device_id = ESP_ZB_HA_SIMPLE_SENSOR_DEVICE_ID,
        .app_device_version = 0,
    };
    esp_zb_ep_list_add_ep(ep_list, clusters, ep_cfg);
    return ep_list;
}

// ==================== Automatic Zigbee TX power control ====================

static const int8_t s_rf_power_table[] = {-10, 0, 8, 14, 18, 20};
#define RF_POWER_LEVEL_COUNT (sizeof(s_rf_power_table) / sizeof(s_rf_power_table[0]))

static uint8_t s_rf_power_index;
static uint8_t s_rf_power_min_index;
static uint8_t s_rf_power_max_index;
static TaskHandle_t s_rf_power_task;
static SemaphoreHandle_t s_rf_apply_mutex;
static portMUX_TYPE s_rf_power_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile uint8_t s_rf_remote_cmd;
static volatile int8_t s_rf_remote_power;
static volatile uint8_t s_rf_remote_mode;
static uint8_t s_rf_mode;
static uint8_t s_rf_aps_failures;
static uint32_t s_rf_aps_window_start_ms;
static uint8_t s_rf_commission_failures;
static uint32_t s_rf_first_commission_failure_ms;
static uint32_t s_rf_connected_ms;
static uint32_t s_rf_last_local_raise_ms;
static uint8_t s_rf_remote_seq;
static bool s_rf_unsolicited_report_pending;
static bool s_rf_save_pending;
static uint8_t s_rf_packet_sequence;

static uint8_t rf_power_nearest_index(int8_t requested_dbm)
{
    uint8_t best = 0;
    uint16_t best_delta = 0xFFFF;

    for (uint8_t i = 0; i < RF_POWER_LEVEL_COUNT; ++i) {
        int delta = (int)requested_dbm - (int)s_rf_power_table[i];
        uint16_t abs_delta = (uint16_t)(delta < 0 ? -delta : delta);
        if (abs_delta < best_delta) {
            best_delta = abs_delta;
            best = i;
        }
    }
    return best;
}

static uint8_t rf_power_clamp_index(uint8_t index)
{
    if (index < s_rf_power_min_index) {
        return s_rf_power_min_index;
    }
    if (index > s_rf_power_max_index) {
        return s_rf_power_max_index;
    }
    return index;
}

static void rf_power_task_notify(uint32_t bits)
{
    if (s_rf_power_task == NULL) {
        return;
    }

    if (xPortCanYield()) {
        xTaskNotify(s_rf_power_task, bits, eSetBits);
    } else {
        BaseType_t higher_woken = pdFALSE;
        xTaskNotifyFromISR(s_rf_power_task, bits, eSetBits, &higher_woken);
        portYIELD_FROM_ISR(higher_woken);
    }
}

static void rf_power_init(void)
{
    // Always bring the radio up at the verified close-range safe level. A
    // learned far-site value persisted in NVS must not be replayed after the
    // node has been moved next to the gateway, because it can overload the
    // coordinator receiver. The controller may raise power only after timed,
    // repeated commissioning/link failures.
    if (s_rf_apply_mutex == NULL) {
        s_rf_apply_mutex = xSemaphoreCreateMutex();
        if (s_rf_apply_mutex == NULL) {
            ESP_LOGE(TAG, "RF power: apply mutex unavailable; only startup power can be used");
        }
    }
    s_rf_mode = RF_MODE_AUTO;
    s_rf_power_min_index = rf_power_nearest_index(ZIGBEE_NODE_TX_POWER_AUTO_MIN_DBM);
    s_rf_power_max_index = rf_power_nearest_index(ZIGBEE_NODE_TX_POWER_AUTO_MAX_DBM);
    s_rf_power_index = rf_power_clamp_index(
        rf_power_nearest_index(ZIGBEE_NODE_TX_POWER_START_DBM));
}

int8_t rf_power_get_dbm(void)
{
    return s_rf_power_table[s_rf_power_index];
}

static void rf_power_save_if_pending(void)
{
    nvs_handle_t handle;
    int8_t current_power = 0;
    bool power_locked = false;

    if (!s_rf_save_pending) {
        return;
    }

    // Serialize with rf_power_apply_index(); otherwise an old save pass could
    // clear the dirty flag set by a newer power change.
    if (s_rf_apply_mutex != NULL) {
        if (xSemaphoreTake(s_rf_apply_mutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
            ESP_LOGW(TAG, "RF power: persistence skipped; apply mutex busy");
            return;
        }
        power_locked = true;
    }
    current_power = rf_power_get_dbm();

    // Diagnostic only: the learned value is retained for inspection/tooling, but
    // startup intentionally ignores it and always returns to -10 dBm.
    if (nvs_open("rfctl", NVS_READWRITE, &handle) == ESP_OK) {
        int8_t stored_power = 0;
        esp_err_t get_err = nvs_get_i8(handle, "txp2", &stored_power);
        esp_err_t err = ESP_OK;

        if (get_err == ESP_OK && stored_power == current_power) {
            nvs_close(handle);
            s_rf_save_pending = false;
            if (power_locked) {
                xSemaphoreGive(s_rf_apply_mutex);
            }
            return;
        }

        err = nvs_set_i8(handle, "txp2", current_power);
        if (err == ESP_OK) {
            err = nvs_commit(handle);
        }
        if (err == ESP_OK) {
            s_rf_save_pending = false;
        } else {
            ESP_LOGW(TAG, "RF power persistence failed: %s", esp_err_to_name(err));
        }
        nvs_close(handle);
    } else {
        ESP_LOGW(TAG, "RF power persistence namespace unavailable");
    }

    if (power_locked) {
        xSemaphoreGive(s_rf_apply_mutex);
    }
}

// The installed SDK exposes a void setter, so verify the resulting radio level.
static bool rf_power_configure_dbm(int8_t target_dbm, int8_t *actual_dbm)
{
    esp_zb_set_tx_power(target_dbm);
    esp_zb_get_tx_power(actual_dbm);
    return *actual_dbm == target_dbm;
}

// The stack must already be initialized before this is called.
static bool rf_power_apply_index(uint8_t index, const char *reason,
                                       bool autonomous_report)
{
    int8_t actual = 0;
    uint8_t old_index = 0;
    bool applied = false;

    if (index >= RF_POWER_LEVEL_COUNT || s_rf_apply_mutex == NULL) {
        return false;
    }
    if (index < s_rf_power_min_index || index > s_rf_power_max_index) {
        ESP_LOGW(TAG, "RF power: requested index=%u outside configured range",
                 (unsigned)index);
        return false;
    }

    if (xSemaphoreTake(s_rf_apply_mutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
        ESP_LOGW(TAG, "RF power: apply mutex busy for target index=%u",
                 (unsigned)index);
        return false;
    }

    old_index = s_rf_power_index;
    if (index == old_index) {
        xSemaphoreGive(s_rf_apply_mutex);
        return false;
    }

    s_rf_power_index = index;
    if (!rf_power_configure_dbm(rf_power_get_dbm(), &actual)) {
        int8_t restored_actual = 0;
        ESP_LOGE(TAG,
                 "RF power: failed to apply %d dBm (actual=%d); restore previous %d dBm",
                 (int)rf_power_get_dbm(),
                 (int)actual,
                 (int)s_rf_power_table[old_index]);
        s_rf_power_index = old_index;
        if (!rf_power_configure_dbm(s_rf_power_table[old_index],
                                    &restored_actual) ||
            restored_actual != s_rf_power_table[old_index]) {
            ESP_LOGE(TAG, "RF power: previous-power restore uncertain actual=%d",
                     (int)restored_actual);
        }
        xSemaphoreGive(s_rf_apply_mutex);
        return false;
    }

    s_rf_save_pending = true;
    if (autonomous_report) {
        s_rf_unsolicited_report_pending = true;
    }
    applied = true;
    xSemaphoreGive(s_rf_apply_mutex);

    ESP_LOGI(TAG, "RF power: %s -> %d dBm (actual=%d)",
             reason, rf_power_get_dbm(), actual);
    uint32_t task_bits = RF_TASK_SAVE_BIT;
    if (autonomous_report) {
        task_bits |= RF_TASK_REPORT_BIT;
    }
    rf_power_task_notify(task_bits);
    return applied;
}

static esp_err_t rf_power_send_command(uint8_t command, int8_t power_dbm,
                                       uint8_t mode, uint8_t sequence)
{
    uint8_t asdu[RF_PACKET_LEN] = {
        RF_PACKET_MAGIC0,
        RF_PACKET_MAGIC1,
        RF_PACKET_VERSION,
        command,
        sequence,
        (uint8_t)power_dbm,
        mode,
        0,
    };
    esp_zb_apsde_data_req_t req = {
        .dst_addr_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
        .dst_addr.addr_short = COORDINATOR_SHORT_ADDR,
        .dst_endpoint = EP_SENSOR,
        .profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .cluster_id = RF_POWER_CLUSTER_ID,
        .src_endpoint = EP_SENSOR,
        .asdu_length = sizeof(asdu),
        .asdu = asdu,
        .tx_options = ESP_ZB_APSDE_TX_OPT_SECURITY_ENABLED | ESP_ZB_APSDE_TX_OPT_ACK_TX,
        .use_alias = false,
        .alias_src_addr = 0,
        .alias_seq_num = 0,
        .radius = REPORT_APS_RADIUS,
    };
    esp_err_t err;

    // rf_power_task runs outside the Zigbee main loop. The SDK requires every
    // non-callback Zigbee API call to be serialized by the global ZBOSS lock;
    // otherwise concurrent scheduler iterations can corrupt critical-section
    // state and eventually trip vPortExitCritical.
    if (!esp_zb_is_started()) {
        ESP_LOGW(TAG, "RF power cmd=%u seq=%u skipped: stack not started",
                 command, sequence);
        return ESP_ERR_INVALID_STATE;
    }
    if (!esp_zb_lock_acquire(portMAX_DELAY)) {
        ESP_LOGW(TAG, "RF power cmd=%u seq=%u skipped: lock unavailable",
                 command, sequence);
        return ESP_ERR_INVALID_STATE;
    }
    err = esp_zb_aps_data_request(&req);
    esp_zb_lock_release();

    ESP_LOGI(TAG, "RF power cmd=%u power=%d mode=%u seq=%u: %s",
             command, power_dbm, mode, sequence, esp_err_to_name(err));
    return err;
}

// Gateway remote control helpers (P1 extension, 2026-10-29).
// These run in the Zigbee APS indication callback context, so they only store
// the request and defer heavier PM work to rf_power_task via the existing
// RF_TASK_REMOTE_BIT mechanism.

static void rf_power_debug_mode_set(bool on)
{
    taskENTER_CRITICAL(&s_rf_power_lock);
    s_debug_mode = on;
    s_rf_remote_cmd = on ? RF_CMD_DEBUG_ON : RF_CMD_DEBUG_OFF;
    taskEXIT_CRITICAL(&s_rf_power_lock);
    rf_power_task_notify(RF_TASK_REMOTE_BIT);
}

static void rf_power_set_report_interval(uint16_t interval_x10s)
{
    if (interval_x10s == 0) {
        ESP_LOGI(TAG, "REPORT_INTERVAL: ignore 0 from gateway");
        return;
    }
    if (interval_x10s > 3600) {
        interval_x10s = 3600;
    }
    uint32_t new_interval_ms = (uint32_t)interval_x10s * 10000u;

    taskENTER_CRITICAL(&s_rf_power_lock);
    s_sensor_interval_ms = new_interval_ms;
    taskEXIT_CRITICAL(&s_rf_power_lock);

    if (s_sensor_task_handle != NULL) {
        xTaskNotify(s_sensor_task_handle, SENSOR_NOTIFY_INTERVAL_BIT, eSetBits);
    }

    ESP_LOGI(TAG, "REPORT_INTERVAL: set=%u x10s (%u ms) from gateway",
             (unsigned)interval_x10s, (unsigned)new_interval_ms);
}

static void rf_power_handle_remote(uint8_t command, int8_t power_dbm,
                                   uint8_t mode, uint8_t sequence)
{
    taskENTER_CRITICAL(&s_rf_power_lock);
    s_rf_remote_cmd = command;
    s_rf_remote_power = power_dbm;
    s_rf_remote_mode = mode;
    s_rf_remote_seq = sequence;
    taskEXIT_CRITICAL(&s_rf_power_lock);
    rf_power_task_notify(RF_TASK_REMOTE_BIT);
}

static bool rf_power_aps_indication_cb(esp_zb_apsde_data_ind_t ind)
{
    if (ind.cluster_id != RF_POWER_CLUSTER_ID) {
        return false;
    }

    if (ind.src_short_addr != COORDINATOR_SHORT_ADDR ||
        ind.src_endpoint != EP_SENSOR || ind.security_status == 0) {
        ESP_LOGW(TAG, "RF power: reject unauthenticated peer 0x%04x",
                 (unsigned)ind.src_short_addr);
        return true;
    }

    if (ind.profile_id != ESP_ZB_AF_HA_PROFILE_ID ||
        ind.dst_endpoint != EP_SENSOR) {
        ESP_LOGW(TAG, "RF power: reject private frame with wrong profile/endpoint");
        return true;
    }

    bool packet_v1 = ind.asdu_length == RF_PACKET_V1_LEN &&
                     ind.asdu != NULL && ind.asdu[2] == 1;
    bool packet_v2 = ind.asdu_length == RF_PACKET_LEN &&
                     ind.asdu != NULL && ind.asdu[2] == RF_PACKET_VERSION;

    if ((packet_v1 || packet_v2) &&
        ind.asdu[0] == RF_PACKET_MAGIC0 &&
        ind.asdu[1] == RF_PACKET_MAGIC1) {
        uint8_t command = ind.asdu[3];
        uint8_t remote_mode = RF_MODE_UNKNOWN;
        // Gateway remote-control commands (debug toggle, report interval) use
        // bytes [5..6] as a free-form payload, so they must skip the legacy V2
        // policy/mode validation (which would reject interval values as an
        // invalid AUTO/MANUAL mode byte).
        bool remote_control_cmd =
            command == RF_CMD_DEBUG_ON || command == RF_CMD_DEBUG_OFF ||
            command == RF_CMD_SET_REPORT_INTERVAL;
        if (packet_v2 && !remote_control_cmd) {
            remote_mode = ind.asdu[6];
            if ((remote_mode != RF_MODE_AUTO &&
                 remote_mode != RF_MODE_MANUAL) ||
                ind.asdu[7] != 0) {
                ESP_LOGW(TAG, "RF power: malformed policy/mode byte");
                return true;
            }
        }
        if (command == RF_CMD_DEBUG_ON || command == RF_CMD_DEBUG_OFF) {
            bool on = (command == RF_CMD_DEBUG_ON);
            ESP_LOGI(TAG, "RF power: gateway debug_mode command=%s",
                     on ? "ON" : "OFF");
            rf_power_debug_mode_set(on);
        } else if (command == RF_CMD_SET_REPORT_INTERVAL) {
            uint16_t interval_x10s =
                ((uint16_t)ind.asdu[5] << 8) | (uint16_t)ind.asdu[6];
            ESP_LOGI(TAG, "RF power: gateway set_report_interval x10s=%u",
                     (unsigned)interval_x10s);
            rf_power_set_report_interval(interval_x10s);
        } else if (command == RF_CMD_SET || command == RF_CMD_QUERY) {
            rf_power_handle_remote(command, (int8_t)ind.asdu[5],
                                   remote_mode, ind.asdu[4]);
        } else {
            ESP_LOGW(TAG, "RF power: reject unexpected command=%u",
                     (unsigned)command);
        }
    } else {
        ESP_LOGW(TAG, "RF power: malformed private frame length=%lu",
                 (unsigned long)ind.asdu_length);
    }
    return true;
}

static void rf_power_note_aps_result(bool success)
{
    uint32_t now = (uint32_t)(esp_timer_get_time() / 1000ULL);

    taskENTER_CRITICAL(&s_rf_power_lock);
    // Count failures within the rolling observation window. A later success does
    // not erase earlier failures, because several sparse failures can still show
    // a marginal link. The count naturally restarts after the window expires.
    if (!success) {
        if (s_rf_aps_window_start_ms == 0 ||
            now - s_rf_aps_window_start_ms > RF_APS_FAIL_WINDOW_MS) {
            s_rf_aps_window_start_ms = now;
            s_rf_aps_failures = 1;
        } else if (s_rf_aps_failures < UINT8_MAX) {
            s_rf_aps_failures++;
        }
    }
    taskEXIT_CRITICAL(&s_rf_power_lock);
}

static bool rf_power_raise_for_aps_if_due(void)
{
    bool should_raise = false;
    uint8_t next_index = 0;
    uint32_t now = (uint32_t)(esp_timer_get_time() / 1000ULL);

    taskENTER_CRITICAL(&s_rf_power_lock);
    if (s_rf_mode == RF_MODE_AUTO &&
        s_rf_aps_failures >= RF_APS_FAIL_LIMIT &&
        s_rf_connected_ms != 0 &&
        now - s_rf_connected_ms >= RF_CONNECTED_SETTLE_MS &&
        (s_rf_last_local_raise_ms == 0 ||
         now - s_rf_last_local_raise_ms >= RF_APS_RAISE_COOLDOWN_MS) &&
        s_rf_power_index < s_rf_power_max_index) {
        should_raise = true;
        next_index = s_rf_power_index + 1;
    }
    taskEXIT_CRITICAL(&s_rf_power_lock);

    if (!should_raise || !rf_power_apply_index(next_index, "APS failures", true)) {
        return false;
    }

    now = (uint32_t)(esp_timer_get_time() / 1000ULL);
    taskENTER_CRITICAL(&s_rf_power_lock);
    s_rf_aps_failures = 0;
    s_rf_aps_window_start_ms = 0;
    s_rf_last_local_raise_ms = now;
    taskEXIT_CRITICAL(&s_rf_power_lock);
    return true;
}

static void rf_power_note_commission_failure(void)
{
    uint32_t now = (uint32_t)(esp_timer_get_time() / 1000ULL);

    taskENTER_CRITICAL(&s_rf_power_lock);
    if (s_rf_commission_failures < UINT8_MAX) {
        s_rf_commission_failures++;
    }
    if (s_rf_first_commission_failure_ms == 0) {
        s_rf_first_commission_failure_ms = now;
    }
    taskEXIT_CRITICAL(&s_rf_power_lock);
}

static void rf_power_note_connected(void)
{
    uint32_t now = (uint32_t)(esp_timer_get_time() / 1000ULL);

    taskENTER_CRITICAL(&s_rf_power_lock);
    s_rf_commission_failures = 0;
    s_rf_aps_failures = 0;
    s_rf_aps_window_start_ms = 0;
    s_rf_first_commission_failure_ms = 0;
    s_rf_connected_ms = now;
    taskEXIT_CRITICAL(&s_rf_power_lock);
}

static bool rf_power_raise_for_commission_if_due(void)
{
    bool should_raise = false;
    uint8_t next_index = 0;
    uint32_t now = (uint32_t)(esp_timer_get_time() / 1000ULL);

    taskENTER_CRITICAL(&s_rf_power_lock);
    if (s_rf_mode == RF_MODE_AUTO &&
        s_rf_commission_failures >= RF_COMMISSION_FAIL_LIMIT &&
        s_rf_first_commission_failure_ms != 0 &&
        now - s_rf_first_commission_failure_ms >= RF_COMMISSION_GRACE_MS &&
        s_rf_power_index < s_rf_power_max_index) {
        should_raise = true;
        next_index = s_rf_power_index + 1;
    }
    taskEXIT_CRITICAL(&s_rf_power_lock);

    if (!should_raise ||
        !rf_power_apply_index(next_index, "commissioning failures", true)) {
        return false;
    }

    now = (uint32_t)(esp_timer_get_time() / 1000ULL);
    taskENTER_CRITICAL(&s_rf_power_lock);
    s_rf_commission_failures = 0;
    s_rf_first_commission_failure_ms = 0;
    s_rf_last_local_raise_ms = now;
    taskEXIT_CRITICAL(&s_rf_power_lock);
    return true;
}

static void rf_power_task(void *arg)
{
    (void)arg;

    for (;;) {
        uint32_t notify_value = 0;
        BaseType_t notified;

        notified = xTaskNotifyWait(0, UINT32_MAX, &notify_value,
                                   pdMS_TO_TICKS(60000));

        if ((notify_value & RF_TASK_REMOTE_BIT) != 0) {
            uint8_t command = 0;
            int8_t power_dbm = 0;
            uint8_t request_mode = RF_MODE_UNKNOWN;
            uint8_t request_seq = 0;

            taskENTER_CRITICAL(&s_rf_power_lock);
            command = s_rf_remote_cmd;
            power_dbm = s_rf_remote_power;
            request_mode = s_rf_remote_mode;
            request_seq = s_rf_remote_seq;
            s_rf_remote_cmd = 0;
            s_rf_remote_mode = RF_MODE_UNKNOWN;
            taskEXIT_CRITICAL(&s_rf_power_lock);

            if (command == RF_CMD_DEBUG_ON || command == RF_CMD_DEBUG_OFF) {
                bool on = (command == RF_CMD_DEBUG_ON);
                esp_pm_config_t pm_config = {
                    .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
                    .min_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
                    .light_sleep_enable = !on,
                };
                esp_err_t pm_err = esp_pm_configure(&pm_config);
                ESP_LOGI(TAG, "POWER: debug mode %s (remote) -> %s",
                         on ? "ON" : "OFF", esp_err_to_name(pm_err));
            } else if (command == RF_CMD_SET) {
                uint8_t index = rf_power_clamp_index(
                    rf_power_nearest_index(power_dbm));
                int8_t requested_power = s_rf_power_table[index];

                if (request_mode == RF_MODE_AUTO) {
                    s_rf_mode = RF_MODE_AUTO;
                    if (rf_power_get_dbm() != requested_power) {
                        (void)rf_power_apply_index(index,
                            "gateway automatic policy", false);
                    }
                } else if (request_mode == RF_MODE_MANUAL) {
                    s_rf_mode = RF_MODE_MANUAL;
                    // If the level was already current, still answer and lock
                    // the node into manual mode.
                    (void)rf_power_apply_index(index,
                        "gateway manual policy", false);
                } else {
                    // Legacy v1 request: change power but preserve local mode.
                    (void)rf_power_apply_index(index,
                        "gateway legacy power policy", false);
                }
                rf_power_send_command(RF_CMD_REPORT, rf_power_get_dbm(),
                                      s_rf_mode, request_seq);
            } else if (command == RF_CMD_QUERY) {
                rf_power_send_command(RF_CMD_REPORT, rf_power_get_dbm(),
                                      s_rf_mode, request_seq);
            }
        }

        if ((notify_value & RF_TASK_SAVE_BIT) != 0) {
            rf_power_save_if_pending();
        }
        if ((notify_value & RF_TASK_REPORT_BIT) != 0 &&
            s_rf_unsolicited_report_pending) {
            uint8_t node_seq = (uint8_t)((s_rf_packet_sequence + 1u) & 0x7f);
            if (node_seq == 0) {
                node_seq = 1;
            }
            s_rf_packet_sequence = node_seq;
            uint8_t report_seq = (uint8_t)(0x80 | node_seq);
            s_rf_unsolicited_report_pending = false;
            rf_power_send_command(RF_CMD_REPORT, rf_power_get_dbm(),
                                  s_rf_mode, report_seq);
        }

        // Retry best-effort diagnostic persistence only after a quiet 60-second
        // timeout; this avoids busy retries after a transient NVS failure.
        if (notified == pdFALSE && s_rf_save_pending) {
            rf_power_save_if_pending();
        }
    }
}

// ==================== Zigbee signals ====================

static void network_steering_timer_cb(uint8_t mode_mask);
static void schedule_network_steering(uint32_t delay_ms);
static void report_window_close(void);
static void zigbee_mark_connected(const char *reason);
static void zigbee_link_lost(esp_zb_app_signal_type_t signal, esp_err_t status);
static void device_unavailable_verify_timer_cb(uint8_t unused);
static void link_probe_send_timer_cb(uint8_t unused);

// Minimal ABI-compatible view of the private ZBOSS device-unavailable payload.
// This node has only one peer (the coordinator), so the target address lets us
// ignore unrelated stack signals without including an internal ZBOSS header.
typedef struct {
    uint8_t long_addr[8];
    uint16_t short_addr;
} node_zb_device_unavailable_params_t;

_Static_assert(sizeof(node_zb_device_unavailable_params_t) == 10,
               "device-unavailable payload ABI size mismatch");
_Static_assert(offsetof(node_zb_device_unavailable_params_t, short_addr) == 8,
               "device-unavailable short address offset mismatch");

static bool link_probe_build_frame(uint8_t asdu[3 + 2 + 1 + 2],
                                   uint16_t *cluster_id,
                                   uint16_t *attr_id,
                                   bool allow_invalid_candidate_value)
{
    uint16_t value;
    uint8_t attr_type;

    if ((s_last_sample.valid_flags & SAMPLE_FLAG_TEMP) != 0) {
        *cluster_id = ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT;
        *attr_id = ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID;
        attr_type = ZCL_TYPE_SIGNED_16BIT;
        value = s_last_sample.temp;
    } else if ((s_last_sample.valid_flags & SAMPLE_FLAG_HUM) != 0) {
        *cluster_id = ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT;
        *attr_id = ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID;
        attr_type = ZCL_TYPE_UNSIGNED_16BIT;
        value = s_last_sample.hum;
    } else if ((s_last_sample.valid_flags & SAMPLE_FLAG_LUX) != 0) {
        *cluster_id = ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT;
        *attr_id = ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MEASURED_VALUE_ID;
        attr_type = ZCL_TYPE_UNSIGNED_16BIT;
        value = s_last_sample.lux;
    } else if (allow_invalid_candidate_value) {
        // A fresh reboot has not sampled the sensors yet. Verify the parent path
        // with the temperature measurement cluster using its standard invalid
        // value (0x8000). The gateway explicitly discards this value, so it only
        // exercises APS/ZCL delivery and is never published as telemetry.
        *cluster_id = ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT;
        *attr_id = ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID;
        attr_type = ZCL_TYPE_SIGNED_16BIT;
        value = 0x8000;
    } else {
        // Do not use a Basic-cluster fallback: the gateway application does not
        // process that report as a sensor measurement.
        return false;
    }

    asdu[0] = ZCL_FRAME_REPORT_SERVER_TO_CLIENT;
    // Sequence is assigned by the caller after the active probe generation has
    // been claimed; the remaining bytes form one ZCL Report Attributes record.
    asdu[2] = ZCL_CMD_REPORT_ATTRIBUTES;
    asdu[3] = (uint8_t)(*attr_id & 0xff);
    asdu[4] = (uint8_t)(*attr_id >> 8);
    asdu[5] = attr_type;
    memcpy(&asdu[6], &value, sizeof(value));
    return true;
}

// Runs in the serialized ZBOSS scheduler. This probe is deliberately separate
// from the normal sensor reporting window so a late ordinary APS confirm can
// neither consume a probe result nor trigger the normal full-cache repair path.
static void link_probe_send_timer_cb(uint8_t unused)
{
    uint8_t asdu[3 + 2 + 1 + 2] = {0};
    uint16_t cluster_id = 0;
    uint16_t attr_id = 0;
    uint8_t sequence;
    esp_err_t err;

    (void)unused;

    if (!link_probe_claim_send(&sequence)) {
        return;
    }

    if (!link_probe_build_frame(asdu, &cluster_id, &attr_id,
                               s_link_probe_candidate)) {
        ESP_LOGW(TAG, "Zigbee: parent-link probe has no cached sensor value");
        link_probe_handle_local_submit_failure(sequence, "no cached value for");
        return;
    }
    asdu[1] = sequence;

    esp_zb_apsde_data_req_t req = {
        .dst_addr_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
        .dst_addr.addr_short = COORDINATOR_SHORT_ADDR,
        .dst_endpoint = EP_SENSOR,
        .profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .cluster_id = cluster_id,
        .src_endpoint = EP_SENSOR,
        .asdu_length = sizeof(asdu),
        .asdu = asdu,
        .tx_options = ESP_ZB_APSDE_TX_OPT_SECURITY_ENABLED | ESP_ZB_APSDE_TX_OPT_ACK_TX,
        .use_alias = false,
        .alias_src_addr = 0,
        .alias_seq_num = 0,
        .radius = REPORT_APS_RADIUS,
    };

    err = esp_zb_aps_data_request(&req);
    if (err == ESP_OK) {
        s_link_probe_sent++;
        ESP_LOGW(TAG,
                 "Zigbee: active parent-link probe #%lu sent seq=%u cluster=0x%04x",
                 (unsigned long)s_link_probe_sent,
                 (unsigned)sequence, (unsigned)cluster_id);
        return;
    }

    ESP_LOGW(TAG, "Zigbee: active parent-link probe was rejected: %s",
             esp_err_to_name(err));
    link_probe_handle_local_submit_failure(sequence, "stack rejected");
}

static void link_probe_configure_verification(uint32_t timeout_ms,
                                               uint32_t retry_ms,
                                               uint8_t max_attempts)
{
    s_link_probe_timeout_ms = timeout_ms;
    s_link_probe_retry_ms = retry_ms;
    s_link_probe_max_attempts = max_attempts;
}

static void schedule_verification_timeout(void)
{
    esp_zb_scheduler_alarm_cancel(device_unavailable_verify_timer_cb, 0);
    esp_zb_scheduler_alarm(device_unavailable_verify_timer_cb, 0,
                           s_link_probe_timeout_ms);
}

static void schedule_device_unavailable_verify(void)
{
    schedule_verification_timeout();
    // The zero-delay scheduler callback performs the actual transmit in stack
    // context. Sensor sampling does not need to be involved.
    esp_zb_scheduler_alarm_cancel(link_probe_send_timer_cb, 0);
    esp_zb_scheduler_alarm(link_probe_send_timer_cb, 0, 0);
}

static void link_probe_start_verification(void)
{
    link_probe_configure_verification(ZB_UNAVAILABLE_VERIFY_DELAY_MS,
                                      LINK_PROBE_RETRY_MS,
                                      LINK_PROBE_MAX_ATTEMPTS);
    taskENTER_CRITICAL(&s_link_probe_lock);
    link_probe_reset_locked();
    s_link_probe_state = LINK_PROBE_ACTIVE;
    taskEXIT_CRITICAL(&s_link_probe_lock);
    schedule_device_unavailable_verify();
}

static void link_probe_start_candidate_verification(void)
{
    // A rejoin can be visible at NWK/BDB level before APS routing/security is
    // ready. Give the parent relationship a short settle period, then verify it
    // with sparse single-attribute probes instead of an immediate three-frame
    // sensor batch and aggressive APS repairs.
    link_probe_configure_verification(ZB_REJOIN_CANDIDATE_VERIFY_DELAY_MS,
                                      ZB_REJOIN_CANDIDATE_PROBE_RETRY_MS,
                                      ZB_REJOIN_CANDIDATE_PROBE_MAX_ATTEMPTS);
    taskENTER_CRITICAL(&s_link_probe_lock);
    link_probe_reset_locked();
    s_link_probe_state = LINK_PROBE_ACTIVE;
    s_link_probe_candidate = true;
    s_candidate_rejoin_total++;
    taskEXIT_CRITICAL(&s_link_probe_lock);
    esp_zb_scheduler_alarm_cancel(link_probe_send_timer_cb, 0);
    schedule_verification_timeout();
    esp_zb_scheduler_alarm(link_probe_send_timer_cb, 0,
                           ZB_REJOIN_CANDIDATE_FIRST_PROBE_MS);
}

static bool node_short_address_is_usable(void)
{
    uint16_t short_addr = esp_zb_get_short_address();

    // 0x0000 is the coordinator; 0xFFFE/0xFFFF mean "not assigned".
    return short_addr != 0x0000 && short_addr != 0xFFFE && short_addr != 0xFFFF;
}

static uint32_t zigbee_uptime_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static bool commissioning_event_is_recent(uint32_t timestamp_ms,
                                          uint32_t window_ms)
{
    return timestamp_ms != 0 &&
           (uint32_t)(zigbee_uptime_ms() - timestamp_ms) <= window_ms;
}

static esp_err_t zigbee_start_commissioning(uint8_t mode_mask)
{
    if (mode_mask == ESP_ZB_BDB_MODE_NETWORK_STEERING) {
        s_last_steering_attempt_ms = zigbee_uptime_ms();
    }
    return esp_zb_bdb_start_top_level_commissioning(mode_mask);
}

static bool commissioning_status_has_usable_network(
    esp_zb_bdb_commissioning_status_t bdb_status)
{
    // The stack retains the old short address after link loss, so a valid
    // address alone is not proof while a forced recovery is in progress.
    if (!node_short_address_is_usable()) {
        return false;
    }

    if (!s_link_resteer_forced) {
        // ON_A_NETWORK means BDB refused a redundant steering call.
        // DEV_ANNCE_SEND_FAILURE commonly follows a successful NWK rejoin whose
        // best-effort device announce was not acknowledged.
        return bdb_status == ESP_ZB_BDB_STATUS_ON_A_NETWORK ||
               bdb_status == ESP_ZB_BDB_STATUS_DEV_ANNCE_SEND_FAILURE;
    }

    // During forced recovery accept status 14 only as a candidate, and only if
    // it follows an application-issued steering attempt. It is still verified
    // by normal APS traffic / the explicit signal-60 probe before being trusted
    // for long.
    return bdb_status == ESP_ZB_BDB_STATUS_DEV_ANNCE_SEND_FAILURE &&
           commissioning_event_is_recent(s_last_steering_attempt_ms,
                                         ZIGBEE_RECENT_STEERING_ATTEMPT_MS);
}

static bool commissioning_status_requires_candidate_verification(
    esp_zb_bdb_commissioning_status_t bdb_status)
{
    // Both a fresh silent rejoin and a forced recovery can report NWK success
    // followed by DEV_ANNCE_SEND_FAILURE. Validate that new APS path with the
    // longer candidate window; forced recovery is allowed here only after an
    // application-issued steering attempt.
    if (bdb_status != ESP_ZB_BDB_STATUS_DEV_ANNCE_SEND_FAILURE ||
        !node_short_address_is_usable()) {
        return false;
    }

    return !s_link_resteer_forced ||
           commissioning_event_is_recent(s_last_steering_attempt_ms,
                                         ZIGBEE_RECENT_STEERING_ATTEMPT_MS);
}

static void zigbee_accept_commissioning_network(
    esp_zb_bdb_commissioning_status_t bdb_status,
    const char *reason)
{
    bool verify_candidate =
        commissioning_status_requires_candidate_verification(bdb_status);

    zigbee_mark_connected(reason);
    if (verify_candidate) {
        ESP_LOGI(TAG,
                 "Zigbee: provisional rejoin accepted; verify with sparse APS probe");
        link_probe_start_candidate_verification();
    }
}

static bool late_commissioning_failure_while_connected(
    esp_zb_bdb_commissioning_status_t bdb_status)
{
    // A failed scan started before the successful rejoin can deliver its
    // NO_NETWORK/IN_PROGRESS stop after the new link is already active. Ignore
    // those stale stops only in the short window immediately following a fresh
    // join candidate. Real parent outages still arrive through the explicit
    // device-unavailable path and are verified by active APS probes.
    return s_zigbee_connected &&
           commissioning_event_is_recent(s_rejoin_candidate_ms,
                                         ZIGBEE_STALE_COMMISSIONING_WINDOW_MS) &&
           (bdb_status == ESP_ZB_BDB_STATUS_IN_PROGRESS ||
            bdb_status == ESP_ZB_BDB_STATUS_NO_NETWORK ||
            bdb_status == ESP_ZB_BDB_STATUS_CANCELLED);
}

static void zigbee_mark_connected(const char *reason)
{
    rf_power_note_connected();
    s_link_resteer_forced = false;
    s_network_steering_pending = false;
    link_probe_cancel_active_preserve_retired();
    esp_zb_scheduler_alarm_cancel(device_unavailable_verify_timer_cb, 0);
    esp_zb_scheduler_alarm_cancel(link_probe_send_timer_cb, 0);
    s_zigbee_connected = true;
    s_bdb_busy_since_ms = 0;
    s_rejoin_candidate_ms = zigbee_uptime_ms();
    iot_log_throttle_reset(&s_log_steering);
    iot_log_throttle_reset(&s_log_rejoin);
    iot_log_throttle_reset(&s_log_waiting);
    s_short_addr = esp_zb_get_short_address();
    esp_zb_scheduler_alarm_cancel(network_steering_timer_cb,
                                  ESP_ZB_BDB_MODE_NETWORK_STEERING);
    ESP_LOGI(TAG, "Zigbee: connected (%s); short addr=0x%04x", reason, s_short_addr);
}

static void network_steering_timer_cb(uint8_t mode_mask)
{
    esp_zb_bdb_commissioning_status_t bdb_status;
    esp_err_t err;

    s_network_steering_pending = false;
    bdb_status = esp_zb_get_bdb_commissioning_status();
    if (iot_log_throttle_should_log(&s_log_steering, zigbee_uptime_ms(),
                                    ZIGBEE_OFFLINE_LOG_INTERVAL_MS)) {
        ESP_LOGI(TAG, "Zigbee: steering timer, bdb status=%d forced=%d (suppressed %u)",
                 (int)bdb_status, (int)s_link_resteer_forced,
                 (unsigned)iot_log_throttle_take_suppressed(&s_log_steering));
    }

    if (bdb_status == ESP_ZB_BDB_STATUS_IN_PROGRESS) {
        uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000ULL);
        if (s_bdb_busy_since_ms == 0) {
            s_bdb_busy_since_ms = now_ms;
        }

        if ((uint32_t)(now_ms - s_bdb_busy_since_ms) < ZIGBEE_BDB_BUSY_RETRY_MS) {
            ESP_LOGI(TAG,
                     "Zigbee: commissioning still in progress; check again in %d ms",
                     ZIGBEE_STEERING_FAIL_RETRY_MS);
            schedule_network_steering(ZIGBEE_STEERING_FAIL_RETRY_MS);
            return;
        }

        ESP_LOGW(TAG,
                 "Zigbee: commissioning stuck in progress for %d ms; make one controlled retry",
                 ZIGBEE_BDB_BUSY_RETRY_MS);
        s_bdb_busy_since_ms = 0;
        err = zigbee_start_commissioning(mode_mask);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Zigbee: controlled commissioning retry accepted");
        } else {
            ESP_LOGW(TAG, "Zigbee: controlled commissioning retry rejected: %s",
                     esp_err_to_name(err));
        }
        schedule_network_steering(ZIGBEE_STEERING_FAIL_RETRY_MS);
        return;
    }

    s_bdb_busy_since_ms = 0;
    if (commissioning_status_has_usable_network(bdb_status)) {
        zigbee_accept_commissioning_network(bdb_status, "already on network");
        return;
    }

    rf_power_raise_for_commission_if_due();
    err = zigbee_start_commissioning(mode_mask);
    if (err != ESP_OK) {
        bdb_status = esp_zb_get_bdb_commissioning_status();
        ESP_LOGW(TAG, "Zigbee: steering start failed: %s; bdb status=%d",
                 esp_err_to_name(err), (int)bdb_status);
        if (commissioning_status_has_usable_network(bdb_status)) {
            zigbee_accept_commissioning_network(bdb_status, "steering rejected");
        } else if (bdb_status == ESP_ZB_BDB_STATUS_IN_PROGRESS) {
            ESP_LOGI(TAG,
                     "Zigbee: commissioning remained in progress after steering request; check again in %d ms",
                     ZIGBEE_STEERING_FAIL_RETRY_MS);
            schedule_network_steering(ZIGBEE_STEERING_FAIL_RETRY_MS);
        } else {
            schedule_network_steering(ZIGBEE_STEERING_FAIL_RETRY_MS);
        }
    }
}

static void schedule_network_steering(uint32_t delay_ms)
{
    if (s_network_steering_pending) {
        ESP_LOGI(TAG, "Zigbee: network steering already pending");
        return;
    }

    s_network_steering_pending = true;
    esp_zb_scheduler_alarm_cancel(network_steering_timer_cb,
                                  ESP_ZB_BDB_MODE_NETWORK_STEERING);
    esp_zb_scheduler_alarm(network_steering_timer_cb,
                           ESP_ZB_BDB_MODE_NETWORK_STEERING,
                           delay_ms);
}

static void zigbee_link_lost(esp_zb_app_signal_type_t signal, esp_err_t status)
{
    ESP_LOGW(TAG,
             "Zigbee: link lost signal=%d status=0x%x; mark offline and steer again",
             (int)signal, (unsigned)status);
    link_probe_cancel_active_preserve_retired();
    esp_zb_scheduler_alarm_cancel(device_unavailable_verify_timer_cb, 0);
    esp_zb_scheduler_alarm_cancel(link_probe_send_timer_cb, 0);
    s_link_resteer_forced = true;
    s_zigbee_connected = false;
    s_bdb_busy_since_ms = 0;
    s_last_steering_attempt_ms = 0;
    s_rejoin_candidate_ms = 0;
    s_short_addr = 0;
    report_window_close();
    schedule_network_steering(ZIGBEE_LINK_RESTEER_DELAY_MS);
}

static void zigbee_handle_device_unavailable(uint32_t *signal_p,
                                             esp_err_t status)
{
    const node_zb_device_unavailable_params_t *params =
        (const node_zb_device_unavailable_params_t *)
            esp_zb_app_signal_get_params(signal_p);

    if (params != NULL && params->short_addr != COORDINATOR_SHORT_ADDR) {
        ESP_LOGI(TAG,
                 "Zigbee: ignore device-unavailable for non-parent 0x%04x",
                 params->short_addr);
        return;
    }

    uint32_t event_count = ++s_device_unavailable_total;
    if (!s_zigbee_connected) {
        // A steering alarm may already be pending; make sure it is not lost.
        schedule_network_steering(ZIGBEE_LINK_RESTEER_DELAY_MS);
        return;
    }

    taskENTER_CRITICAL(&s_link_probe_lock);
    if (s_link_probe_state == LINK_PROBE_ACTIVE) {
        taskEXIT_CRITICAL(&s_link_probe_lock);
        ESP_LOGW(TAG,
                 "Zigbee: parent unavailable event=%lu while probe verification is pending",
                 (unsigned long)event_count);
        return;
    }
    taskEXIT_CRITICAL(&s_link_probe_lock);

    s_link_probe_requests++;
    // Detach any ordinary reporting batch. Its late confirmations must not
    // affect probe verdict or trigger full-cache repairs during verification.
    report_window_close();
    if (s_sensor_task_handle != NULL) {
        xTaskNotify(s_sensor_task_handle,
                    SENSOR_NOTIFY_LINK_PROBE_BIT, eSetBits);
    }
    link_probe_start_verification();
    ESP_LOGW(TAG,
             "Zigbee: parent unavailable event=%lu; send active probe, verify in %lu ms",
             (unsigned long)event_count,
             (unsigned long)s_link_probe_timeout_ms);
}

static void device_unavailable_verify_timer_cb(uint8_t unused)
{
    bool expired = false;
    TickType_t now = xTaskGetTickCount();

    (void)unused;

    taskENTER_CRITICAL(&s_link_probe_lock);
    if (s_link_probe_state == LINK_PROBE_ACTIVE) {
        expired = true;
        if (s_link_probe_in_flight) {
            link_probe_retire_locked(s_link_probe_expected_sequence, now);
        }
        link_probe_reset_locked();
    }
    taskEXIT_CRITICAL(&s_link_probe_lock);

    if (!expired) {
        return;
    }
    if (!s_zigbee_connected) {
        return;
    }

    s_device_unavailable_verify_resteers++;
    ESP_LOGW(TAG,
             "Zigbee: parent unavailable probe had no APS success; resteer now (verify_resteers=%lu)",
             (unsigned long)s_device_unavailable_verify_resteers);
    zigbee_link_lost(ESP_ZB_ZDO_DEVICE_UNAVAILABLE, ESP_OK);
}

void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct)
{
    uint32_t *p_sg_p = signal_struct->p_app_signal;
    esp_err_t err_status = signal_struct->esp_err_status;
    esp_zb_app_signal_type_t sig_type = *p_sg_p;

    switch (sig_type) {
    case ESP_ZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "Zigbee: Initialize stack");
        esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_INITIALIZATION);
        break;
    case ESP_ZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case ESP_ZB_BDB_SIGNAL_DEVICE_REBOOT:
        if (err_status == ESP_OK) {
            ESP_LOGI(TAG, "Zigbee: Device started");
            if (esp_zb_bdb_is_factory_new()) {
                ESP_LOGI(TAG, "Zigbee: Start steering");
                zigbee_start_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING);
            } else {
                zigbee_mark_connected("device reboot");
            }
        } else {
            esp_zb_bdb_commissioning_status_t bdb_status =
                esp_zb_get_bdb_commissioning_status();
            if (iot_log_throttle_should_log(&s_log_rejoin, zigbee_uptime_ms(),
                                            ZIGBEE_OFFLINE_LOG_INTERVAL_MS)) {
                ESP_LOGW(TAG,
                         "Zigbee: Startup/rejoin failed (0x%x), bdb status=%d; "
                         "retry steering (suppressed %u)",
                         (unsigned)err_status, (int)bdb_status,
                         (unsigned)iot_log_throttle_take_suppressed(&s_log_rejoin));
            }
            if (commissioning_status_has_usable_network(bdb_status)) {
                zigbee_accept_commissioning_network(bdb_status,
                                                    "rejoin APS verification");
            } else if (late_commissioning_failure_while_connected(bdb_status)) {
                ESP_LOGI(TAG,
                         "Zigbee: ignore late reboot commissioning status=%d while connected",
                         (int)bdb_status);
            } else if (sig_type == ESP_ZB_BDB_SIGNAL_DEVICE_REBOOT) {
                // A previously commissioned ZED first attempts a silent rejoin.
                // If that parent/rejoin attempt fails without retaining a usable
                // network address, explicitly run network steering instead of
                // waiting forever for another signal.
                rf_power_note_commission_failure();
                schedule_network_steering(ZIGBEE_LINK_RESTEER_DELAY_MS);
            }
        }
        break;
    case ESP_ZB_BDB_SIGNAL_STEERING:
        if (err_status == ESP_OK) {
            ESP_LOGI(TAG, "Zigbee: Connected to network!");
            zigbee_mark_connected("network steering");
        } else {
            esp_zb_bdb_commissioning_status_t bdb_status =
                esp_zb_get_bdb_commissioning_status();
            ESP_LOGW(TAG,
                     "Zigbee: Steering failed (0x%x), bdb status=%d; retry in 5s",
                     (unsigned)err_status, (int)bdb_status);
            if (commissioning_status_has_usable_network(bdb_status)) {
                zigbee_accept_commissioning_network(bdb_status,
                                                    "steering bdb status");
            } else if (late_commissioning_failure_while_connected(bdb_status)) {
                ESP_LOGI(TAG,
                         "Zigbee: ignore late steering commissioning status=%d while connected",
                         (int)bdb_status);
            } else {
                rf_power_note_commission_failure();
                schedule_network_steering(ZIGBEE_STEERING_FAIL_RETRY_MS);
            }
        }
        break;
    case ESP_ZB_NWK_SIGNAL_NO_ACTIVE_LINKS_LEFT:
        zigbee_link_lost(sig_type, err_status);
        break;
    case ESP_ZB_ZDO_DEVICE_UNAVAILABLE:
        zigbee_handle_device_unavailable(p_sg_p, err_status);
        break;
    case ESP_ZB_NLME_STATUS_INDICATION:
        // A healthy centralized network can emit periodic NWK status/address
        // verification indications. Link loss is handled by the explicit
        // signals above, so do not spam the log every few seconds here.
        break;
    default:
        ESP_LOGI(TAG, "Zigbee signal: %d", sig_type);
        break;
    }
}

static bool aps_confirm_is_sensor_report(const esp_zb_apsde_data_confirm_t *confirm)
{
    // Measurement reports use an 8-byte Report Attributes ASDU. The separate
    // relay-state report is a 7-byte Boolean frame and must not consume this
    // reporting window's counters/self-heal notifications.
    return confirm->asdu != NULL
        && confirm->asdu_length >= (3 + 2 + 1 + 2)
        && confirm->asdu[0] == ZCL_FRAME_REPORT_SERVER_TO_CLIENT
        && confirm->asdu[2] == ZCL_CMD_REPORT_ATTRIBUTES
        && confirm->dst_addr_mode == ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT
        && confirm->dst_addr.addr_short == COORDINATOR_SHORT_ADDR
        && confirm->dst_endpoint == EP_SENSOR
        && confirm->src_endpoint == EP_SENSOR;
}

static bool aps_confirm_is_relay_report(const esp_zb_apsde_data_confirm_t *confirm)
{
    return confirm->asdu != NULL
        && confirm->asdu_length == (3 + 2 + 1 + 1)
        && confirm->asdu[0] == ZCL_FRAME_REPORT_SERVER_TO_CLIENT
        && confirm->asdu[2] == ZCL_CMD_REPORT_ATTRIBUTES
        && confirm->asdu[3] == ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID
        && confirm->asdu[4] == 0
        && confirm->asdu[5] == ZCL_TYPE_BOOLEAN
        && confirm->asdu[6] <= 1
        && confirm->dst_addr_mode == ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT
        && confirm->dst_addr.addr_short == COORDINATOR_SHORT_ADDR
        && confirm->dst_endpoint == EP_SENSOR
        && confirm->src_endpoint == EP_SENSOR;
}

static bool aps_confirm_consume_relay_report(
    const esp_zb_apsde_data_confirm_t *confirm)
{
    uint8_t attempt_number = 0;
    bool can_retry = false;

    if (!aps_confirm_is_relay_report(confirm)) {
        return false;
    }

    // Swallow stale relay frames too; they must never become sensor reports.
    if (!relay_report_take_confirm(confirm->asdu[1], &attempt_number,
                                   &can_retry)) {
        ESP_LOGW(TAG, "RELAY state confirm ignored (no pending frame seq=%u)",
                 (unsigned)confirm->asdu[1]);
        return true;
    }

    if (confirm->status == 0) {
        ESP_LOGI(TAG, "RELAY state report acknowledged attempt=%u/%u",
                 (unsigned)attempt_number, (unsigned)RELAY_REPORT_MAX_TRIES);
        return true;
    }

    ESP_LOGW(TAG, "RELAY state report failed attempt=%u/%u status=%u",
             (unsigned)attempt_number, (unsigned)RELAY_REPORT_MAX_TRIES,
             (unsigned)confirm->status);
    if (can_retry) {
        relay_report_schedule_retry();
    }
    return true;
}

static bool aps_confirm_is_link_probe_frame(
    const esp_zb_apsde_data_confirm_t *confirm)
{
    return confirm->asdu != NULL
        && confirm->asdu_length >= (3 + 2 + 1 + 2)
        && confirm->asdu[0] == ZCL_FRAME_REPORT_SERVER_TO_CLIENT
        && confirm->asdu[2] == ZCL_CMD_REPORT_ATTRIBUTES
        && aps_confirm_is_sensor_report(confirm);
}

static bool aps_confirm_consume_link_probe(
    const esp_zb_apsde_data_confirm_t *confirm)
{
    bool current_match = false;
    bool retired_match = false;
    bool current_success = false;
    bool was_candidate = false;
    bool retry = false;
    uint8_t sequence = 0;
    TickType_t now = xTaskGetTickCount();

    if (!aps_confirm_is_link_probe_frame(confirm)) {
        return false;
    }

    sequence = confirm->asdu[1];
    taskENTER_CRITICAL(&s_link_probe_lock);
    current_match = s_link_probe_state == LINK_PROBE_ACTIVE
        && s_link_probe_in_flight
        && s_link_probe_expected_sequence == sequence;
    if (current_match) {
        current_success = confirm->status == 0;
        was_candidate = s_link_probe_candidate;
        if (current_success) {
            link_probe_reset_locked();
        } else {
            bool can_retry = s_link_probe_attempts < s_link_probe_max_attempts;
            s_link_probe_in_flight = false;
            if (can_retry) {
                retry = true;
            }
        }
    } else {
        retired_match = link_probe_take_retired_locked(sequence, now);
    }
    taskEXIT_CRITICAL(&s_link_probe_lock);

    if (current_match && current_success) {
        esp_zb_scheduler_alarm_cancel(device_unavailable_verify_timer_cb, 0);
        if (was_candidate) {
            s_candidate_rejoin_verified++;
            ESP_LOGI(TAG,
                     "Zigbee: provisional rejoin verified by active probe seq=%u (%lu/%lu)",
                     (unsigned)sequence,
                     (unsigned long)s_candidate_rejoin_verified,
                     (unsigned long)s_candidate_rejoin_total);
        } else {
            s_device_unavailable_recovered++;
            ESP_LOGI(TAG,
                     "Zigbee: parent unavailable resolved by active probe seq=%u (total=%lu recovered=%lu)",
                     (unsigned)sequence,
                     (unsigned long)s_device_unavailable_total,
                     (unsigned long)s_device_unavailable_recovered);
        }
        return true;
    }

    if (current_match) {
        s_link_probe_aps_failures++;
        if (retry) {
            ESP_LOGW(TAG,
                     "Zigbee: %s probe seq=%u failed APS; retry %u/%u in %lu ms",
                     was_candidate ? "provisional rejoin" : "active parent-link",
                     (unsigned)sequence,
                     (unsigned)(s_link_probe_attempts + 1),
                     (unsigned)s_link_probe_max_attempts,
                     (unsigned long)s_link_probe_retry_ms);
            esp_zb_scheduler_alarm_cancel(link_probe_send_timer_cb, 0);
            esp_zb_scheduler_alarm(link_probe_send_timer_cb, 0,
                                   s_link_probe_retry_ms);
        } else {
            ESP_LOGW(TAG,
                     "Zigbee: active parent-link probe seq=%u failed APS after %u attempts; wait for %lu ms verification timeout",
                     (unsigned)sequence,
                     (unsigned)s_link_probe_max_attempts,
                     (unsigned long)s_link_probe_timeout_ms);
        }
        return true;
    }

    if (retired_match) {
        ESP_LOGI(TAG,
                 "Zigbee: ignore late retired parent-link probe confirm seq=%u status=%u",
                 (unsigned)sequence, (unsigned)confirm->status);
        return true;
    }

    return false;
}

// Runs in Zigbee stack context. Keep it short: only record the APS result and
// wake the sensor task. Never send another Zigbee frame directly from here.
static void aps_data_confirm_cb(esp_zb_apsde_data_confirm_t confirm)
{
    bool app_report = false;

    // Current probe results drive verification. Retired probe results are
    // swallowed after timeout so they can never trigger ordinary full-cache
    // repairs or consume a future reporting batch's in-flight slot.
    if (aps_confirm_consume_link_probe(&confirm)) {
        return;
    }
    if (aps_confirm_consume_relay_report(&confirm)) {
        return;
    }

    if (aps_confirm_is_sensor_report(&confirm)) {
        taskENTER_CRITICAL(&s_report_state_lock);
        if (s_report_window_open && s_reports_in_flight > 0) {
            app_report = true;
            s_reports_in_flight--;
        }
        taskEXIT_CRITICAL(&s_report_state_lock);
    }

    if (app_report && confirm.status == 0) {
        s_aps_confirm_success++;
        rf_power_note_aps_result(true);
    } else if (app_report) {
        s_aps_confirm_failure++;
        rf_power_note_aps_result(false);
        if (s_sensor_task_handle != NULL) {
            xTaskNotify(s_sensor_task_handle,
                        SENSOR_NOTIFY_APS_FAIL_BIT, eSetBits);
        }
    }
}

static void zigbee_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(3000));
    ESP_LOGI(TAG, "Starting Zigbee end device...");

    esp_zb_cfg_t zb_cfg = ESP_ZB_ZED_CONFIG();
    esp_zb_init(&zb_cfg);
    int8_t startup_target_dbm = rf_power_get_dbm();
    esp_zb_set_tx_power(startup_target_dbm);
    ESP_LOGI(TAG, "Zigbee startup TX power target=%d dBm before stack start",
             (int)startup_target_dbm);
    // Temporary diagnostic: keep this ZED receiver on instead of sleepy polling.
    esp_zb_set_rx_on_when_idle(true);
    ESP_LOGI(TAG, "RX-on-when-idle=%d", esp_zb_get_rx_on_when_idle());
    esp_zb_set_primary_network_channel_set(ESP_ZB_CHANNEL_MASK);
    esp_zb_device_register(create_sensor_ep());
    esp_zb_core_action_handler_register(zb_action_handler);
    esp_zb_aps_data_confirm_handler_register(aps_data_confirm_cb);
    esp_zb_aps_data_indication_handler_register(rf_power_aps_indication_cb);
    esp_zb_start(false);

    int8_t configured_tx_power = 0;
    if (!rf_power_configure_dbm(startup_target_dbm, &configured_tx_power)) {
        ESP_LOGW(TAG,
                 "Zigbee startup TX power target=%d actual=%d; continue with caution",
                 (int)startup_target_dbm, (int)configured_tx_power);
    } else {
        ESP_LOGI(TAG, "Zigbee TX power=%d dBm", configured_tx_power);
    }

    ESP_LOGI(TAG, "Zigbee stack started");

    while (1) {
        esp_zb_main_loop_iteration();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

// ==================== ZCL reporting ====================

static void report_window_reset(void)
{
    taskENTER_CRITICAL(&s_report_state_lock);
    s_report_window_open = true;
    s_reports_in_flight = 0;
    taskEXIT_CRITICAL(&s_report_state_lock);
}

static void report_window_close(void)
{
    taskENTER_CRITICAL(&s_report_state_lock);
    s_report_window_open = false;
    s_reports_in_flight = 0;
    taskEXIT_CRITICAL(&s_report_state_lock);
}

// Update the local ZCL attribute and send a Report Attributes frame through
// the raw APSDE-DATA service. The high-level ZCL helper does not produce the
// APS user-payload transmit confirmation used by the self-heal path; the raw
// request uses APS acknowledgement and invokes aps_data_confirm_cb().
static uint8_t zcl_attr_type_for(uint16_t cluster_id, uint16_t attr_id)
{
    if (cluster_id == META_CLUSTER_ID) {
        if (attr_id == META_ATTR_TAIL_ID) {
            return ZCL_TYPE_UNSIGNED_24BIT;
        }
        return ZCL_TYPE_UNSIGNED_64BIT;
    }
    if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT ||
        cluster_id == ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT) {
        return ZCL_TYPE_SIGNED_16BIT;
    }
    if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT) {
        return ZCL_TYPE_SINGLE_PRECISION;
    }
    if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING) {
        return ZCL_TYPE_8BIT_BITMAP;
    }
    if (cluster_id == RADAR_CLUSTER_ID) {
        if (attr_id == RADAR_ATTR_TARGET_STATE_ID) {
            return ZCL_TYPE_8BIT_BITMAP;
        }
        if (attr_id == RADAR_ATTR_MOVING_ENERGY_ID ||
            attr_id == RADAR_ATTR_STATIC_ENERGY_ID) {
            return ZCL_TYPE_UNSIGNED_8BIT;
        }
        return ZCL_TYPE_UNSIGNED_16BIT;
    }
    return ZCL_TYPE_UNSIGNED_16BIT;
}
static size_t zcl_attr_size_for(uint16_t cluster_id, uint16_t attr_id)
{
    if (cluster_id == META_CLUSTER_ID) {
        if (attr_id == META_ATTR_TAIL_ID) {
            return 3U;
        }
        return sizeof(uint64_t);
    }
    if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT) {
        return sizeof(float);
    }
    if (cluster_id == ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING) {
        return sizeof(uint8_t);
    }
    if (cluster_id == RADAR_CLUSTER_ID) {
        if (attr_id == RADAR_ATTR_TARGET_STATE_ID ||
            attr_id == RADAR_ATTR_MOVING_ENERGY_ID ||
            attr_id == RADAR_ATTR_STATIC_ENERGY_ID) {
            return sizeof(uint8_t);
        }
        return sizeof(uint16_t);
    }
    return sizeof(uint16_t);
}


static esp_err_t report_one_attribute(uint16_t cluster_id,
                                      uint16_t attr_id,
                                      const void *value)
{
    uint8_t attr_type = zcl_attr_type_for(cluster_id, attr_id);
    size_t value_size = zcl_attr_size_for(cluster_id, attr_id);
    uint8_t report_sequence;
    if (!zcl_report_sequence_allocate(&report_sequence)) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t asdu[3 + 2 + 1 + 8] = {
        ZCL_FRAME_REPORT_SERVER_TO_CLIENT,
        report_sequence,
        ZCL_CMD_REPORT_ATTRIBUTES,
        (uint8_t)(attr_id & 0xff),
        (uint8_t)(attr_id >> 8),
        attr_type,
        0, 0, 0, 0,
    };
    if (value_size > sizeof(asdu) - 6U) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(&asdu[6], value, value_size);

    esp_zb_apsde_data_req_t req = {
        .dst_addr_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
        .dst_addr.addr_short = COORDINATOR_SHORT_ADDR,
        .dst_endpoint = EP_SENSOR,
        .profile_id = ESP_ZB_AF_HA_PROFILE_ID,
        .cluster_id = cluster_id,
        .src_endpoint = EP_SENSOR,
        .asdu_length = sizeof(asdu),
        .asdu = asdu,
        .tx_options = ESP_ZB_APSDE_TX_OPT_SECURITY_ENABLED | ESP_ZB_APSDE_TX_OPT_ACK_TX,
        .use_alias = false,
        .alias_src_addr = 0,
        .alias_seq_num = 0,
        .radius = REPORT_APS_RADIUS,
    };

    esp_err_t err;

    esp_zb_lock_acquire(portMAX_DELAY);
    // Reserve the confirmation slot before the request so an unusually early APS
    // confirm cannot arrive before the in-flight counter has been incremented.
    taskENTER_CRITICAL(&s_report_state_lock);
    s_reports_in_flight++;
    taskEXIT_CRITICAL(&s_report_state_lock);

    esp_zb_zcl_set_attribute_val(EP_SENSOR, cluster_id, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
                                 attr_id, (void *)value, false);
    err = esp_zb_aps_data_request(&req);
    if (err != ESP_OK) {
        taskENTER_CRITICAL(&s_report_state_lock);
        s_reports_in_flight--;
        taskEXIT_CRITICAL(&s_report_state_lock);
    }
    esp_zb_lock_release();

    return err;
}

static bool report_one_attribute_with_retry(uint16_t cluster_id,
                                            uint16_t attr_id,
                                            const void *value,
                                            const char *name)
{
    for (int attempt = 1; attempt <= REPORT_SEND_ATTEMPTS; ++attempt) {
        esp_err_t err;

        s_report_attempts++;
        err = report_one_attribute(cluster_id, attr_id, value);
        if (err == ESP_OK) {
            s_report_enqueued++;
            return true;
        }

        s_report_enqueue_failures++;
        ESP_LOGW(TAG, "REPORT_QUEUE: %s attempt %d/%d failed: %s",
                 name, attempt, REPORT_SEND_ATTEMPTS, esp_err_to_name(err));
        if (attempt < REPORT_SEND_ATTEMPTS) {
            vTaskDelay(pdMS_TO_TICKS(REPORT_RETRY_DELAY_MS));
        }
    }

    s_report_items_failed++;
    return false;
}

/*
 * 每 60 s 最多上报一次样本元数据帧，避免给边缘链路增加额外 APS 负载。
 * 三个属性都是定长数值类型；任一属性失败都记一次告警，不伪装成成功。
 */
static void report_sample_meta_if_due(void)
{
    static uint32_t last_ms;
    static uint32_t last_sequence = UINT32_MAX;

    if (last_sequence == s_sample_meta.sequence) {
        return;
    }
    uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (last_ms != 0U &&
        (uint32_t)(now_ms - last_ms) < META_REPORT_INTERVAL_MS) {
        return;
    }
    last_ms = now_ms;
    last_sequence = s_sample_meta.sequence;

    uint8_t frame[IOT_SAMPLE_FRAME_SIZE];
    iot_sample_frame_parts_t parts;
    if (!iot_sample_frame_encode(&s_sample_meta, frame, sizeof(frame))) {
        ESP_LOGW(TAG, "META_REPORT: encode failed seq=%lu",
                 (unsigned long)s_sample_meta.sequence);
        return;
    }
    iot_sample_frame_to_parts(frame, &parts);

    bool ok = report_one_attribute_with_retry(
        META_CLUSTER_ID, META_ATTR_WORD0_ID, &parts.word[0], "meta_w0");
    vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
    ok &= report_one_attribute_with_retry(
        META_CLUSTER_ID, META_ATTR_WORD1_ID, &parts.word[1], "meta_w1");
    vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
    ok &= report_one_attribute_with_retry(
        META_CLUSTER_ID, META_ATTR_TAIL_ID, &parts.tail, "meta_tail");

    if (!ok) {
        s_meta_report_failures++;
        ESP_LOGW(TAG, "META_REPORT: failed seq=%lu failures=%lu",
                 (unsigned long)s_sample_meta.sequence,
                 (unsigned long)s_meta_report_failures);
    }
}

static bool send_sensor_reports(uint8_t flags, const char *reason)
{
    bool all_ok = true;

    if (!s_zigbee_connected || link_probe_blocks_reports()) {
        ESP_LOGI(TAG, "REPORT_SEND: skipped reason=%s while Zigbee link is changing", reason);
        return false;
    }

    ESP_LOGI(TAG, "REPORT_SEND: reason=%s flags=0x%02x", reason, flags);

    if ((flags & SAMPLE_FLAG_TEMP) != 0) {
        all_ok &= report_one_attribute_with_retry(
            ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT,
            ESP_ZB_ZCL_ATTR_TEMP_MEASUREMENT_VALUE_ID,
            &s_last_sample.temp, "temperature");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
    }

    if ((flags & SAMPLE_FLAG_HUM) != 0) {
        all_ok &= report_one_attribute_with_retry(
            ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT,
            ESP_ZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_VALUE_ID,
            &s_last_sample.hum, "humidity");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
    }

    if ((flags & SAMPLE_FLAG_LUX) != 0) {
        all_ok &= report_one_attribute_with_retry(
            ESP_ZB_ZCL_CLUSTER_ID_ILLUMINANCE_MEASUREMENT,
            ESP_ZB_ZCL_ATTR_ILLUMINANCE_MEASUREMENT_MEASURED_VALUE_ID,
            &s_last_sample.lux, "illuminance");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
    }

    if ((flags & SAMPLE_FLAG_PRESSURE) != 0) {
        all_ok &= report_one_attribute_with_retry(
            ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT,
            ESP_ZB_ZCL_ATTR_PRESSURE_MEASUREMENT_VALUE_ID,
            &s_last_sample.pressure, "pressure");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
    }

    if ((flags & SAMPLE_FLAG_ECO2) != 0) {
        float co2_fraction = (float)s_last_sample.eco2 / 1000000.0f;
        all_ok &= report_one_attribute_with_retry(
            ESP_ZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT,
            ESP_ZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_ID,
            &co2_fraction, "eco2");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
    }

    if ((flags & SAMPLE_FLAG_TVOC) != 0) {
        all_ok &= report_one_attribute_with_retry(
            TVOC_CLUSTER_ID,
            TVOC_ATTR_MEASURED_VALUE_ID,
            &s_last_sample.tvoc, "tvoc");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
    }

    if ((flags & SAMPLE_FLAG_PRESENCE) != 0) {
        all_ok &= report_one_attribute_with_retry(
            ESP_ZB_ZCL_CLUSTER_ID_OCCUPANCY_SENSING,
            ESP_ZB_ZCL_ATTR_OCCUPANCY_SENSING_OCCUPANCY_ID,
            &s_last_sample.presence, "presence");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
    }

    if ((flags & SAMPLE_FLAG_RADAR) != 0) {
        all_ok &= report_one_attribute_with_retry(
            RADAR_CLUSTER_ID,
            RADAR_ATTR_TARGET_STATE_ID,
            &s_last_sample.radar_target_state, "radar_target_state");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
        all_ok &= report_one_attribute_with_retry(
            RADAR_CLUSTER_ID,
            RADAR_ATTR_MOVING_DIST_ID,
            &s_last_sample.radar_moving_dist_cm, "radar_moving_dist");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
        all_ok &= report_one_attribute_with_retry(
            RADAR_CLUSTER_ID,
            RADAR_ATTR_MOVING_ENERGY_ID,
            &s_last_sample.radar_moving_energy, "radar_moving_energy");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
        all_ok &= report_one_attribute_with_retry(
            RADAR_CLUSTER_ID,
            RADAR_ATTR_STATIC_DIST_ID,
            &s_last_sample.radar_static_dist_cm, "radar_static_dist");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
        all_ok &= report_one_attribute_with_retry(
            RADAR_CLUSTER_ID,
            RADAR_ATTR_STATIC_ENERGY_ID,
            &s_last_sample.radar_static_energy, "radar_static_energy");
        vTaskDelay(pdMS_TO_TICKS(REPORT_GAP_MS));
        all_ok &= report_one_attribute_with_retry(
            RADAR_CLUSTER_ID,
            RADAR_ATTR_DETECT_DIST_ID,
            &s_last_sample.radar_detect_dist_cm, "radar_detect_dist");
    }

    return all_ok;
}

static void log_report_stats(TickType_t now)
{
    static TickType_t last_stats_tick = 0;

    if (last_stats_tick == 0) {
        last_stats_tick = now;
        return;
    }
    if ((TickType_t)(now - last_stats_tick) < pdMS_TO_TICKS(REPORT_STATS_MS)) {
        return;
    }
    last_stats_tick = now;

    ESP_LOGI(TAG,
             "REPORT_STATS: rounds=%lu repairs=%lu i2c_th_fail=%lu i2c_lux_fail=%lu "
             "i2c_resets=%lu i2c_reinits=%lu "
             "attempts=%lu queued=%lu queue_fail=%lu items_failed=%lu aps_ok=%lu aps_fail=%lu "
             "unavail=%lu recovered=%lu candidate=%lu/%lu probe_resteer=%lu probes=%lu/%lu probe_aps_fail=%lu "
             "th_invalid=%lu lux_invalid=%lu th_streak=%lu lux_streak=%lu",
             (unsigned long)s_report_rounds,
             (unsigned long)s_report_repairs,
             (unsigned long)s_i2c_th_failures,
             (unsigned long)s_i2c_lux_failures,
             (unsigned long)s_i2c_bus_resets,
             (unsigned long)s_i2c_bus_reinits,
             (unsigned long)s_report_attempts,
             (unsigned long)s_report_enqueued,
             (unsigned long)s_report_enqueue_failures,
             (unsigned long)s_report_items_failed,
             (unsigned long)s_aps_confirm_success,
             (unsigned long)s_aps_confirm_failure,
             (unsigned long)s_device_unavailable_total,
             (unsigned long)s_device_unavailable_recovered,
             (unsigned long)s_candidate_rejoin_verified,
             (unsigned long)s_candidate_rejoin_total,
             (unsigned long)s_device_unavailable_verify_resteers,
             (unsigned long)s_link_probe_sent,
             (unsigned long)s_link_probe_requests,
             (unsigned long)s_link_probe_aps_failures,
             (unsigned long)s_sensor_th_invalid,
             (unsigned long)s_sensor_lux_invalid,
             (unsigned long)s_th_fail_streak,
             (unsigned long)s_lux_fail_streak);
}

static void radar_sample_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(6000));
    uint8_t last_state = 0xFF;
    while (1) {
#if LD2410C_USE_DRIVER
        if (s_ld2410c != NULL) {
            iot_ld2410c_sample_t sample = {0};
            if (iot_ld2410c_read(s_ld2410c, &sample, 300) == ESP_OK) {
#else
        if (s_radar_uart_ready) {
            ld2410c_sample_t sample = {0};
            if (ld2410c_uart_read(&sample, 300) == ESP_OK) {
#endif
                if (s_radar_mutex != NULL) {
                    xSemaphoreTake(s_radar_mutex, portMAX_DELAY);
                    s_radar_cache = sample;
                    if (sample.target_state == 1 || sample.target_state == 3) {
                        s_radar_motion_latched = true;
                    }
                    xSemaphoreGive(s_radar_mutex);
                }
                /* 仅跟踪状态变化用于去重；雷达数据只更新缓存，不打断传感器上报周期 */
                if (sample.target_state != last_state) {
                    last_state = sample.target_state;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

static void low_power_light_sleep(uint32_t max_sleep_ms);

typedef bool (*health_snapshot_fn_t)(iot_driver_health_t *out);

static void health_append(char *buf, size_t cap, size_t *used,
                          const char *text)
{
    if (*used + 1U >= cap) {
        return;
    }
    int written = snprintf(buf + *used, cap - *used, " %s", text);
    if (written < 0) {
        return;
    }
    if ((size_t)written >= cap - *used) {
        *used = cap - 1U;
        return;
    }
    *used += (size_t)written;
}

static void health_append_sensor(char *buf, size_t cap, size_t *used,
                                 const char *name,
                                 health_snapshot_fn_t snapshot)
{
    iot_driver_health_t health;
    char line[64];

    if (snapshot(&health) &&
        iot_driver_health_format_line(name, &health, line, sizeof(line))) {
        health_append(buf, cap, used, line);
        return;
    }

    char off[24];
    snprintf(off, sizeof(off), "%s=off", name);
    health_append(buf, cap, used, off);
}

static void log_driver_health_if_due(void)
{
    static iot_log_throttle_t throttle;

    if (!iot_log_throttle_should_log(&throttle, zigbee_uptime_ms(),
                                     HEALTH_LOG_INTERVAL_MS)) {
        return;
    }

    /* Kept in static storage: this runs on sensor_task's 6 KB stack and the
       ESP_LOGI below already needs a large vprintf frame. */
    static char fields[384];
    memset(fields, 0, sizeof(fields));
    size_t used = 0;
    health_append_sensor(fields, sizeof(fields), &used, "aht21",
                         aht21_health_snapshot);
    health_append_sensor(fields, sizeof(fields), &used, "bh1750",
                         bh1750_health_snapshot);
    health_append_sensor(fields, sizeof(fields), &used, "bmp280",
                         bmp280_health_snapshot);
    health_append_sensor(fields, sizeof(fields), &used, "ens160",
                         ens160_health_snapshot);
    health_append_sensor(fields, sizeof(fields), &used, "mpu",
                         mpu6050_health_snapshot);
    health_append_sensor(fields, sizeof(fields), &used, "radar",
                         ld2410c_health_snapshot);

    ESP_LOGI(TAG, "HEALTH heap=%lu min=%lu stack=%u%s",
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)esp_get_minimum_free_heap_size(),
             (unsigned)(uxTaskGetStackHighWaterMark(NULL) *
                        sizeof(StackType_t)),
             fields);
}

static void sensor_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(5000));

    bool aht20_ready = false;
    bool bh1750_ready = false;
    bool bmp_recover_pending = false;
    bool mpu_recover_pending = false;
#if ENS160_USE_DRIVER
    bool ens_recover_pending = false;
#endif
    if (i2c_sensor_bus_ready()) {
        aht20_ready = aht20_init_guarded();
        bh1750_ready = bh1750_init_guarded();
        ESP_LOGI(TAG, "AHT20 initial setup: %s", aht20_ready ? "OK" : "failed; will retry");
        ESP_LOGI(TAG, "BH1750 initial setup: %s",
                 bh1750_ready ? "OK" : "failed; will retry");
    } else {
        ESP_LOGE(TAG, "I2C: bus is not ready at sensor task start; will retry");
    }

    // New sensors share the same I2C bus. Initialization is lazy: every round
    // checks the handle and re-initializes after a bus rebuild.
#if BMP280_USE_DRIVER
    iot_bmp280_config_t bmp_cfg = {
        .bus = &s_sensor_bus,
        .address = 0,
        .scl_speed_hz = I2C_FREQ_HZ,
        .timeout_ms = I2C_TIMEOUT_MS,
    };
#else
    bmp280_config_t bmp_cfg = {
        .bus = s_i2c_bus, .addr = BMP280_I2C_ADDR_DEFAULT,
        .scl_speed_hz = BMP280_I2C_SPEED_DEFAULT, .timeout_ms = 100,
    };
#endif
#if ENS160_USE_DRIVER
    iot_ens160_config_t ens_cfg = {
        .bus = &s_sensor_bus,
        .address = 0,
        .scl_speed_hz = I2C_FREQ_HZ,
        .timeout_ms = I2C_TIMEOUT_MS,
    };
#else
    ens160_config_t ens_cfg = {
        .bus = s_i2c_bus, .addr = ENS160_I2C_ADDR_DEFAULT,
        .scl_speed_hz = ENS160_I2C_SPEED_DEFAULT, .timeout_ms = 100,
    };
#endif
#if MPU6050_USE_DRIVER
    iot_mpu6050_config_t mpu_cfg = {
        .bus = &s_sensor_bus,
        .address = 0,
        .scl_speed_hz = I2C_FREQ_HZ,
        .timeout_ms = I2C_TIMEOUT_MS,
    };
#else
    mpu6050_config_t mpu_cfg = {
        .bus = s_i2c_bus, .addr = MPU6050_I2C_ADDR_DEFAULT,
        .scl_speed_hz = MPU6050_I2C_SPEED_DEFAULT, .timeout_ms = 100,
    };
#endif
#if LD2410C_USE_DRIVER
    iot_ld2410c_config_t ld_cfg = {
        .transport = IOT_LD2410C_TRANSPORT_UART,
        .tx_pin = IOT_LD2410C_TX_PIN_DEFAULT,
        .rx_pin = IOT_LD2410C_RX_PIN_DEFAULT,
        .out_gpio = IOT_LD2410C_OUT_GPIO_DEFAULT,
        .active_high = true,
        .baud_rate = IOT_LD2410C_BAUD_DEFAULT,
        .timeout_ms = 300,
        .allow_gpio_fallback = true,
    };
#else
    ld2410c_config_t ld_cfg = {
        .out_gpio = LD2410C_PRESENCE_GPIO_DEFAULT, .active_high = true,
    };
#endif
    /* LD2410C UART 驱动（IO14=RX, IO20=TX, 256000 8N1）。UART0 与雷达独占。 */
    if (s_radar_mutex == NULL) {
        s_radar_mutex = xSemaphoreCreateMutex();
    }
#if !LD2410C_USE_DRIVER
    if (!s_radar_uart_ready) {
        if (ld2410c_uart_init(LD2410C_UART_TX_PIN_DEFAULT, LD2410C_UART_RX_PIN_DEFAULT) == ESP_OK) {
            s_radar_uart_ready = true;
            ESP_LOGI(TAG, "LD2410C UART setup OK (TX=IO20 RX=IO14 baud=256000)");
        } else {
            ESP_LOGW(TAG, "LD2410C UART init failed; will retry");
        }
    }
#endif
    while (1) {
        if (!i2c_sensor_bus_ready()) {
            esp_err_t bus_err = i2c_sensor_bus_rebuild("bus was unavailable");
            if (bus_err != ESP_OK) {
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            aht20_ready = aht20_init_guarded();
            bh1750_ready = bh1750_init_guarded();
            ESP_LOGI(TAG, "I2C: bus recovered; AHT20 setup=%s, BH1750 setup=%s",
                     aht20_ready ? "OK" : "failed; will retry",
                     bh1750_ready ? "OK" : "failed; will retry");
        }

        bool offline_sample = false;
        if (!s_zigbee_connected) {
#ifdef CONFIG_NODE_A_DEBUG_MODE
            /*
             * 调试构建：未入网也继续采样，仅通过 USB 串口输出 DATA 日志，
             * 不产生任何 APS 流量。生产构建保持原有的离网等待行为。
             */
            offline_sample = true;
#else
            if (iot_log_throttle_should_log(&s_log_waiting, zigbee_uptime_ms(),
                                            ZIGBEE_OFFLINE_LOG_INTERVAL_MS)) {
                ESP_LOGI(TAG, "Waiting for Zigbee network... (suppressed %u)",
                         (unsigned)iot_log_throttle_take_suppressed(&s_log_waiting));
            }
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
#endif
        }

        xTaskNotifyWait(0, UINT32_MAX, NULL, 0);
        report_window_close();

        // Normal running-link verification owns the radio window. A candidate
        // rejoin deliberately allows real samples so APS can verify the path.
        if (!offline_sample && link_probe_blocks_reports()) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        float temp = 0, hum = 0, lux = 0;
        sensor_read_status_t th_status = SENSOR_READ_BUS_ERROR;
        if (aht20_ready) {
            th_status = aht20_read_guarded(&temp, &hum);
            if (th_status == SENSOR_READ_BUS_ERROR) {
                // Reinitialize on the next round after NACK/timeout. A timeout
                // has already attempted an I2C bus reset inside read.
                aht20_ready = false;
            }
        } else {
            aht20_ready = aht20_init_guarded();
            if (aht20_ready) {
                ESP_LOGI(TAG, "AHT20 setup recovered");
                // Do not charge a healthy setup round to the failure streak.
                th_status = aht20_read_guarded(&temp, &hum);
                if (th_status == SENSOR_READ_BUS_ERROR) {
                    aht20_ready = false;
                }
            }
        }
        sensor_read_status_t lux_status = SENSOR_READ_BUS_ERROR;
        if (bh1750_ready) {
            lux_status = bh1750_read_guarded(&lux);
            if (lux_status == SENSOR_READ_BUS_ERROR) {
                bh1750_ready = false;
            }
        } else {
            bh1750_ready = bh1750_init_guarded();
            if (bh1750_ready) {
                ESP_LOGI(TAG, "BH1750 setup recovered");
                // Do not charge a healthy setup round to the failure streak.
                lux_status = bh1750_read_guarded(&lux);
                if (lux_status == SENSOR_READ_BUS_ERROR) {
                    bh1750_ready = false;
                }
            }
        }
        bool have_temp_hum = th_status == SENSOR_READ_OK;
        bool have_lux = lux_status == SENSOR_READ_OK;
        uint8_t report_flags = 0;

        if (have_temp_hum) {
            if (s_th_fail_streak != 0) {
                ESP_LOGI(TAG, "AHT20: readings recovered after %lu failed round(s)",
                         (unsigned long)s_th_fail_streak);
            }
            s_th_fail_streak = 0;
            // ZCL scaling: temp int16 in 0.01 C; humidity uint16 in 0.01 %.
            s_last_sample.temp = (int16_t)(temp * 100.0f);
            s_last_sample.hum = (uint16_t)(hum * 100.0f);
            s_last_sample.valid_flags |= SAMPLE_FLAG_TEMP | SAMPLE_FLAG_HUM;
            report_flags |= SAMPLE_FLAG_TEMP | SAMPLE_FLAG_HUM;
        } else if (th_status == SENSOR_READ_INVALID) {
            s_sensor_th_invalid++;
            s_th_fail_streak++;
        } else {
            s_i2c_th_failures++;
            s_th_fail_streak++;
            ESP_LOGW(TAG, "AHT20: temperature/humidity bus read unavailable");
        }

        if (have_lux) {
            if (s_lux_fail_streak != 0) {
                ESP_LOGI(TAG, "BH1750: readings recovered after %lu failed round(s)",
                         (unsigned long)s_lux_fail_streak);
            }
            s_lux_fail_streak = 0;
            // Illuminance uses the Zigbee log scale: 10000 * log10(lux + 1).
            float log_val = lux > 0.0f ? 10000.0f * log10f(lux + 1.0f) : 0.0f;
            s_last_sample.lux = (uint16_t)log_val;
            s_last_sample.valid_flags |= SAMPLE_FLAG_LUX;
            report_flags |= SAMPLE_FLAG_LUX;
        } else if (lux_status == SENSOR_READ_INVALID) {
            s_sensor_lux_invalid++;
            s_lux_fail_streak++;
        } else {
            s_i2c_lux_failures++;
            s_lux_fail_streak++;
            ESP_LOGW(TAG, "BH1750: illuminance bus read unavailable");
        }

        // ---- New sensors: BMP280 / ENS160 / MPU6050 / LD2410C ----
#if BMP280_USE_DRIVER
        iot_bmp280_sample_t bmp_data = {0};
#else
        bmp280_data_t bmp_data = {0};
#endif
        float bmp_pressure_hpa = 0.0f;
#if ENS160_USE_DRIVER
        iot_ens160_sample_t ens_data = {0};
#else
        ens160_data_t ens_data = {0};
#endif
#if MPU6050_USE_DRIVER
        iot_mpu6050_sample_t mpu_data = {0};
#else
        mpu6050_data_t mpu_data = {0};
#endif
#if !LD2410C_USE_DRIVER
        ld2410c_data_t ld_data = {0};
#endif
        bool bmp_ok = false, ens_ok = false, mpu_ok = false, ld_ok = false;

#if BMP280_USE_DRIVER
        if (s_bmp280 == NULL) {
            bmp_cfg.bus = &s_sensor_bus;
            if (i2c_sensor_bus_ready() && i2c_guard_take("BMP280 init")) {
                esp_err_t bmp_err = iot_bmp280_init(&bmp_cfg, &s_bmp280);
                if (bmp_err == ESP_OK) {
                    ESP_LOGI(TAG, "BMP280 setup OK");
                } else {
                    ESP_LOGW(TAG, "BMP280 driver init failed: %s",
                             esp_err_to_name(bmp_err));
                }
                bmp_recover_pending = false;
                i2c_guard_give();
            }
        } else if (bmp_recover_pending) {
            if (i2c_guard_take("BMP280 recover")) {
                esp_err_t bmp_err = iot_bmp280_recover(s_bmp280);
                if (bmp_err == ESP_OK) {
                    bmp_recover_pending = false;
                    ESP_LOGI(TAG, "BMP280 driver recovered");
                } else {
                    ESP_LOGW(TAG, "BMP280 driver recover failed: %s",
                             esp_err_to_name(bmp_err));
                }
                i2c_guard_give();
            }
        }
        if (s_bmp280 != NULL) {
            if (i2c_guard_take("BMP280 read")) {
                esp_err_t bmp_err = iot_bmp280_read(s_bmp280, &bmp_data);
                if (bmp_err == ESP_OK) {
                    bmp_ok = true;
                    bmp_pressure_hpa = bmp_data.pressure_pa / 100.0f;
                } else {
                    ESP_LOGW(TAG, "BMP280 read failed: %s",
                             esp_err_to_name(bmp_err));
                    bmp_recover_pending = true;
                }
                i2c_guard_give();
            }
        }
#else
        if (s_bmp280 == NULL) {
            bmp_cfg.bus = s_i2c_bus;
            if (i2c_guard_take("BMP280 init")) {
                if (bmp280_init(&bmp_cfg, &s_bmp280) == ESP_OK) {
                    ESP_LOGI(TAG, "BMP280 setup OK");
                }
                i2c_guard_give();
            }
        }
        if (s_bmp280 != NULL) {
            if (i2c_guard_take("BMP280 read")) {
                if (bmp280_read(s_bmp280, &bmp_data) == ESP_OK) {
                    bmp_ok = true;
                    bmp_pressure_hpa = bmp_data.pressure_hpa;
                } else {
                    ESP_LOGW(TAG, "BMP280 read failed");
                }
                i2c_guard_give();
            }
        }
#endif

#if ENS160_USE_DRIVER
        if (s_ens160 == NULL) {
            ens_cfg.bus = &s_sensor_bus;
            if (i2c_sensor_bus_ready() && i2c_guard_take("ENS160 init")) {
                esp_err_t ens_err = iot_ens160_init(&ens_cfg, &s_ens160);
                if (ens_err == ESP_OK) {
                    ESP_LOGI(TAG, "ENS160 setup OK");
                } else {
                    ESP_LOGW(TAG, "ENS160 driver init failed: %s",
                             esp_err_to_name(ens_err));
                }
                ens_recover_pending = false;
                i2c_guard_give();
            }
        } else if (ens_recover_pending) {
            if (i2c_guard_take("ENS160 recover")) {
                esp_err_t ens_err = iot_ens160_recover(s_ens160);
                if (ens_err == ESP_OK) {
                    ens_recover_pending = false;
                    ESP_LOGI(TAG, "ENS160 driver recovered");
                } else {
                    ESP_LOGW(TAG, "ENS160 driver recover failed: %s",
                             esp_err_to_name(ens_err));
                }
                i2c_guard_give();
            }
        }
        if (s_ens160 != NULL) {
            if (i2c_guard_take("ENS160 read")) {
                if (have_temp_hum) {
                    esp_err_t comp_err =
                        iot_ens160_set_temp_humidity(s_ens160, temp, hum);
                    if (comp_err != ESP_OK) {
                        ESP_LOGW(TAG,
                                 "ENS160 temp/humidity compensation failed: %s",
                                 esp_err_to_name(comp_err));
                    }
                }
                esp_err_t ens_err = iot_ens160_read(s_ens160, &ens_data);
                if (ens_err == ESP_OK) {
                    ens_ok = true;
                } else if (ens_err == ESP_ERR_INVALID_STATE) {
                    ESP_LOGD(TAG, "ENS160 not ready (warm-up or no new data)");
                } else {
                    ESP_LOGW(TAG, "ENS160 read failed: %s",
                             esp_err_to_name(ens_err));
                    ens_recover_pending = true;
                }
                i2c_guard_give();
            }
        }
#else
        if (s_ens160 == NULL) {
            ens_cfg.bus = s_i2c_bus;
            if (i2c_guard_take("ENS160 init")) {
                if (ens160_init(&ens_cfg, &s_ens160) == ESP_OK) {
                    ESP_LOGI(TAG, "ENS160 setup OK");
                }
                i2c_guard_give();
            }
        }
        if (s_ens160 != NULL) {
            if (i2c_guard_take("ENS160 read")) {
                if (have_temp_hum) {
                    ens160_set_temp_humidity(s_ens160, temp, hum);
                }
                if (ens160_read(s_ens160, &ens_data) == ESP_OK) {
                    ens_ok = true;
                } else {
                    ESP_LOGW(TAG, "ENS160 read failed");
                }
                i2c_guard_give();
            }
        }
#endif

#if MPU6050_USE_DRIVER
        if (s_mpu6050 == NULL) {
            mpu_cfg.bus = &s_sensor_bus;
            if (i2c_sensor_bus_ready() && i2c_guard_take("IMU init")) {
                esp_err_t mpu_err = iot_mpu6050_init(&mpu_cfg, &s_mpu6050);
                if (mpu_err == ESP_OK) {
                    ESP_LOGI(TAG, "IMU setup OK (MPU6500/MPU6050)");
                } else {
                    ESP_LOGW(TAG, "IMU driver init failed: %s",
                             esp_err_to_name(mpu_err));
                }
                mpu_recover_pending = false;
                i2c_guard_give();
            }
        } else if (mpu_recover_pending) {
            if (i2c_guard_take("IMU recover")) {
                esp_err_t mpu_err = iot_mpu6050_recover(s_mpu6050);
                if (mpu_err == ESP_OK) {
                    mpu_recover_pending = false;
                    ESP_LOGI(TAG, "IMU driver recovered");
                } else {
                    ESP_LOGW(TAG, "IMU driver recover failed: %s",
                             esp_err_to_name(mpu_err));
                }
                i2c_guard_give();
            }
        }
        if (s_mpu6050 != NULL) {
            if (i2c_guard_take("IMU read")) {
                esp_err_t mpu_err = iot_mpu6050_read(s_mpu6050, &mpu_data);
                if (mpu_err == ESP_OK) {
                    mpu_ok = true;
                } else {
                    ESP_LOGW(TAG, "IMU read failed: %s",
                             esp_err_to_name(mpu_err));
                    mpu_recover_pending = true;
                }
                i2c_guard_give();
            }
        }
#else
        if (s_mpu6050 == NULL) {
            mpu_cfg.bus = s_i2c_bus;
            if (i2c_guard_take("MPU6050 init")) {
                if (mpu6050_init(&mpu_cfg, &s_mpu6050) == ESP_OK) {
                    ESP_LOGI(TAG, "MPU6050 setup OK");
                }
                i2c_guard_give();
            }
        }
        if (s_mpu6050 != NULL) {
            if (i2c_guard_take("MPU6050 read")) {
                if (mpu6050_read(s_mpu6050, &mpu_data) == ESP_OK) {
                    mpu_ok = true;
                } else {
                    ESP_LOGW(TAG, "MPU6050 read failed");
                }
                i2c_guard_give();
            }
        }
#endif
        if (mpu_ok) {
            // GY-521 实测为 MPU6500；当前仅用于健康监测，未走 ZCL 上报。
            ESP_LOGD(TAG, "IMU accel=(%.2f,%.2f,%.2f)g gyro=(%.1f,%.1f,%.1f)dps",
                     mpu_data.accel_x_g, mpu_data.accel_y_g, mpu_data.accel_z_g,
                     mpu_data.gyro_x_dps, mpu_data.gyro_y_dps, mpu_data.gyro_z_dps);
        }

#if LD2410C_USE_DRIVER
        if (s_ld2410c == NULL) {
            esp_err_t ld_err = iot_ld2410c_init(&ld_cfg, &s_ld2410c);
            if (ld_err == ESP_OK) {
                ESP_LOGI(TAG, "LD2410C setup OK");
            } else {
                ESP_LOGW(TAG, "LD2410C driver init failed: %s",
                         esp_err_to_name(ld_err));
            }
        } else if (iot_ld2410c_probe(s_ld2410c) != ESP_OK) {
            esp_err_t ld_err = iot_ld2410c_recover(s_ld2410c);
            if (ld_err == ESP_OK) {
                ESP_LOGI(TAG, "LD2410C driver recovered");
            } else {
                ESP_LOGW(TAG, "LD2410C driver recover failed: %s",
                         esp_err_to_name(ld_err));
            }
        }
#else
        if (s_ld2410c == NULL) {
            if (ld2410c_init(&ld_cfg, &s_ld2410c) == ESP_OK) {
                ESP_LOGI(TAG, "LD2410C setup OK");
            }
        }
        if (s_ld2410c != NULL) {
            if (ld2410c_read(s_ld2410c, &ld_data) == ESP_OK) {
                ld_ok = true;
            } else {
                ESP_LOGW(TAG, "LD2410C read failed");
            }
        }
#endif

        /* LD2410C UART 雷达读取：从高频采样缓存取最新值（radar_sample_task 每 500ms 刷新） */
#if LD2410C_USE_DRIVER
        iot_ld2410c_sample_t radar = {0};
#else
        ld2410c_sample_t radar = {0};
#endif
        bool radar_ok = false;
#if LD2410C_USE_DRIVER
        if (s_ld2410c != NULL && s_radar_mutex != NULL) {
#else
        if (s_radar_uart_ready && s_radar_mutex != NULL) {
#endif
            if (xSemaphoreTake(s_radar_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                radar = s_radar_cache;
                xSemaphoreGive(s_radar_mutex);
                radar_ok = radar.present;
            }
        }
#if LD2410C_USE_DRIVER
        ld_ok = radar_ok;
#endif
        if (radar_ok) {
            /* 若自上次上报以来检测到过运动，则本次上报运动状态（运动锁存） */
            bool motion_latched = false;
            if (s_radar_mutex != NULL) {
                if (xSemaphoreTake(s_radar_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                    motion_latched = s_radar_motion_latched;
                    s_radar_motion_latched = false;
                    xSemaphoreGive(s_radar_mutex);
                }
            }
            if (motion_latched) {
                /* 锁存到过运动：若当前缓存是静止(2)，上报运动&静止(3)；否则上报运动(1) */
                radar.target_state = (radar.target_state == 2) ? 3 : 1;
            }
            s_last_sample.radar_target_state  = radar.target_state;
            s_last_sample.radar_moving_dist_cm = radar.moving_dist_cm;
            s_last_sample.radar_moving_energy = radar.moving_energy;
            s_last_sample.radar_static_dist_cm = radar.static_dist_cm;
            s_last_sample.radar_static_energy = radar.static_energy;
            s_last_sample.radar_detect_dist_cm = radar.detect_dist_cm;
            s_last_sample.valid_flags |= SAMPLE_FLAG_RADAR;
            report_flags |= SAMPLE_FLAG_RADAR;
        }

        if (bmp_ok) {
            // ZCL Pressure: int16 in 0.1 hPa
            s_last_sample.pressure = (int16_t)(bmp_pressure_hpa * 10.0f);
            s_last_sample.valid_flags |= SAMPLE_FLAG_PRESSURE;
            report_flags |= SAMPLE_FLAG_PRESSURE;
        }
        if (ens_ok && ens_data.valid) {
            s_last_sample.eco2 = ens_data.eco2_ppm;
            s_last_sample.tvoc = ens_data.tvoc_ppb;
            s_last_sample.valid_flags |= SAMPLE_FLAG_ECO2 | SAMPLE_FLAG_TVOC;
            report_flags |= SAMPLE_FLAG_ECO2 | SAMPLE_FLAG_TVOC;
        }
        if (ld_ok) {
#if LD2410C_USE_DRIVER
            s_last_sample.presence = radar.target_state != 0U ? 1 : 0;
#else
            s_last_sample.presence = ld_data.presence ? 1 : 0;
#endif
            s_last_sample.valid_flags |= SAMPLE_FLAG_PRESENCE;
            report_flags |= SAMPLE_FLAG_PRESENCE;
        }

        /*
         * 统一 META 行：seq/uptime 关联本轮全部通道，valid/err_mask 的位序
         * 见 iot_sample_channel_t；err 是首个失败通道的原因。单位约定：
         * temp=C、hum=%、lux=lx、pressure=hPa、eco2=ppm、tvoc=ppb、距离=cm。
         */
        iot_driver_health_t meta_health;
        bool meta_health_ok;
        iot_sample_batch_meta_init(&s_sample_meta, ++s_sample_sequence,
                                   (uint64_t)esp_timer_get_time());

        meta_health_ok = aht21_health_snapshot(&meta_health);
        iot_sample_batch_meta_set_channel_from_health(
            &s_sample_meta, IOT_SAMPLE_CHANNEL_TEMP_HUM, have_temp_hum,
            meta_health_ok ? &meta_health : NULL);

        meta_health_ok = bh1750_health_snapshot(&meta_health);
        iot_sample_batch_meta_set_channel_from_health(
            &s_sample_meta, IOT_SAMPLE_CHANNEL_LUX, have_lux,
            meta_health_ok ? &meta_health : NULL);

        meta_health_ok = bmp280_health_snapshot(&meta_health);
        iot_sample_batch_meta_set_channel_from_health(
            &s_sample_meta, IOT_SAMPLE_CHANNEL_PRESSURE, bmp_ok,
            meta_health_ok ? &meta_health : NULL);

        meta_health_ok = ens160_health_snapshot(&meta_health);
        iot_sample_batch_meta_set_channel_from_health(
            &s_sample_meta, IOT_SAMPLE_CHANNEL_AIR, ens_ok && ens_data.valid,
            meta_health_ok ? &meta_health : NULL);

        meta_health_ok = mpu6050_health_snapshot(&meta_health);
        iot_sample_batch_meta_set_channel_from_health(
            &s_sample_meta, IOT_SAMPLE_CHANNEL_IMU, mpu_ok,
            meta_health_ok ? &meta_health : NULL);

        meta_health_ok = ld2410c_health_snapshot(&meta_health);
        iot_sample_batch_meta_set_channel_from_health(
            &s_sample_meta, IOT_SAMPLE_CHANNEL_RADAR, radar_ok,
            meta_health_ok ? &meta_health : NULL);

        /* 放在所有驱动本轮 init/read 之后，避免首帧把尚未初始化的一律记成 off。 */
        log_driver_health_if_due();

        char meta_json[160];
        if (iot_sample_batch_meta_format_json(&s_sample_meta, meta_json,
                                              sizeof(meta_json))) {
            ESP_LOGI(TAG, "META: %s", meta_json);
        } else {
            ESP_LOGW(TAG, "META: format failed (seq=%lu)",
                     (unsigned long)s_sample_meta.sequence);
        }

        ESP_LOGI(TAG,
                 "DATA: {\"temp\":%.1f,\"hum\":%.1f,\"lux\":%.1f,\"pres\":%.1f,\"eco2\":%u,\"tvoc\":%u,\"addr\":\"0x%04x\","
                 "\"th_ok\":%s,\"lux_ok\":%s,\"pres_ok\":%s,\"ens_valid\":%s,\"ens_err\":%s,\"aqi\":%u,\"bmp_ok\":%s,\"pressure_hpa\":%.1f,"
                 "\"radar\":{\"state\":%u,\"move_cm\":%u,\"move_e\":%u,\"static_cm\":%u,\"static_e\":%u,\"detect_cm\":%u}}",
                 have_temp_hum ? temp : 0.0f,
                 have_temp_hum ? hum : 0.0f,
                 have_lux ? lux : 0.0f,
#if LD2410C_USE_DRIVER
                 ld_ok ? (float)(radar.target_state != 0U ? 1 : 0) : -1.0f,
#else
                 ld_ok ? (float)ld_data.presence : -1.0f,
#endif
                 ens_ok ? ens_data.eco2_ppm : 0,
                 ens_ok ? ens_data.tvoc_ppb : 0,
                 s_short_addr,
                 have_temp_hum ? "true" : "false",
                 have_lux ? "true" : "false",
                 ld_ok ? "true" : "false",
                 (ens_ok && ens_data.valid) ? "true" : "false",
                 (ens_ok && ens_data.data_error) ? "true" : "false",
                 ens_ok ? ens_data.aqi : 0,
                 bmp_ok ? "true" : "false",
                 bmp_ok ? bmp_pressure_hpa : 0.0f,
                 radar_ok ? radar.target_state : 0,
                 radar_ok ? radar.moving_dist_cm : 0,
                 radar_ok ? radar.moving_energy : 0,
                 radar_ok ? radar.static_dist_cm : 0,
                 radar_ok ? radar.static_energy : 0,
                 radar_ok ? radar.detect_dist_cm : 0);

        s_report_rounds++;
        report_window_reset();

        if (offline_sample) {
            /* 离网调试采样：没有 Zigbee 目标，跳过 send_sensor_reports。 */
            report_window_close();
            ESP_LOGI(TAG,
                     "SAMPLE: offline debug round %lu complete (no APS report)",
                     (unsigned long)s_report_rounds);
            vTaskDelay(pdMS_TO_TICKS(OFFLINE_SAMPLE_INTERVAL_MS));
            continue;
        }

        report_sample_meta_if_due();
        bool queued = send_sensor_reports(report_flags, "sample");
        log_report_stats(xTaskGetTickCount());

        if (!queued) {
            // The next sample is taken quickly. If I2C is healthy it supersedes
            // the failed values; if I2C also fails, APS repair can still use cache.
            report_window_close();
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(s_sensor_interval_ms);
        uint32_t repairs_this_round = 0;

        while (repairs_this_round < REPORT_APS_REPAIRS) {
            TickType_t now = xTaskGetTickCount();
            TickType_t remaining = (TickType_t)(deadline - now);
            uint32_t notify_value = 0;
            if ((int32_t)remaining <= 0) {
                break;
            }

            if (xTaskNotifyWait(0, UINT32_MAX, &notify_value, remaining) != pdTRUE) {
                // Normal reporting period elapsed (3 min). Enter a short active
                // light sleep so the CPU stays low-power between sampling rounds.
                low_power_light_sleep(LIGHT_SLEEP_MAX_MS);
                break;
            }

            if (!s_zigbee_connected || link_probe_blocks_reports()) {
                ESP_LOGI(TAG, "REPORT_APS: stop repair while Zigbee link is changing");
                report_window_close();
                break;
            }

            /* 网关远程修改上报间隔：重算 deadline，用新间隔继续等待 */
            if ((notify_value & SENSOR_NOTIFY_INTERVAL_BIT) != 0) {
                ESP_LOGI(TAG, "REPORT_INTERVAL: gateway changed interval to %u ms; "
                         "recomputing deadline",
                         (unsigned)s_sensor_interval_ms);
                deadline = xTaskGetTickCount() + pdMS_TO_TICKS(s_sensor_interval_ms);
                continue;
            }

            if ((notify_value & SENSOR_NOTIFY_APS_FAIL_BIT) == 0) {
                continue;
            }

            repairs_this_round++;
            s_report_repairs++;
            ESP_LOGW(TAG,
                     "REPORT_APS: send failure #%lu confirmed; repair %lu/%u",
                     (unsigned long)s_aps_confirm_failure,
                     (unsigned long)repairs_this_round,
                     REPORT_APS_REPAIRS);

            vTaskDelay(pdMS_TO_TICKS(1000 * repairs_this_round));
            if (rf_power_raise_for_aps_if_due()) {
                ESP_LOGW(TAG, "REPORT_APS: increased RF power before repair");
                vTaskDelay(pdMS_TO_TICKS(500));
            }
            report_window_reset();
            if (!send_sensor_reports(s_last_sample.valid_flags, "aps-repair")) {
                ESP_LOGE(TAG, "REPORT_APS: repair reports could not be queued");
                vTaskDelay(pdMS_TO_TICKS(1000));
                break;
            }
        }

        report_window_close();

        bool th_bus_error = th_status == SENSOR_READ_BUS_ERROR;
        bool lux_bus_error = lux_status == SENSOR_READ_BUS_ERROR;
        bool bus_reinit_due =
            (th_bus_error && s_th_fail_streak > 0 &&
             (s_th_fail_streak % I2C_BUS_REINIT_FAILURES) == 0) ||
            (lux_bus_error && s_lux_fail_streak > 0 &&
             (s_lux_fail_streak % I2C_BUS_REINIT_FAILURES) == 0);

        if (bus_reinit_due) {
            esp_err_t bus_err = i2c_sensor_bus_rebuild("consecutive sensor bus failures");
            if (bus_err == ESP_OK) {
                aht20_ready = false;
                bh1750_ready = false;
                // Old device handles were released by the rebuild; re-init lazily.
                s_bmp280 = NULL;
                bmp_recover_pending = false;
                s_ens160 = NULL;
#if ENS160_USE_DRIVER
                ens_recover_pending = false;
#endif
                s_mpu6050 = NULL;
                mpu_recover_pending = false;
                ESP_LOGI(TAG, "I2C: scheduled bus rebuild succeeded; sensors will initialize next round");
            } else {
                /* Rebuild failed before the bus was deleted; keep handles so
                 * the next attempt can release them and retry safely. */
                ESP_LOGW(TAG,
                         "I2C: scheduled bus rebuild failed: %s; keeping driver handles for retry",
                         esp_err_to_name(bus_err));
            }
        }
    }
}

// ==================== OLED display ====================
// Local SSD1306 (128x64, I2C addr 0x3C) shares the sensor I2C bus (SDA=GPIO2,
// SCL=GPIO3). It is purely cosmetic: a failure must never disturb sensor reads
// or Zigbee reporting, so the task retries init with a long backoff.
// All panel transactions take the shared I2C guard so a bus rebuild cannot
// delete the bus while the panel is initializing, flushing or being removed.
// Before a rebuild, the panel must release its device because ESP-IDF refuses
// to delete a bus that still has devices attached.
#define OLED_REFRESH_MS        5000   // P1 low-power: 5s refresh (was 2s)
#define OLED_INIT_RETRY_MS     5000
#define OLED_TAG "oled"

static void oled_task(void *arg)
{
    ESP_LOGI(OLED_TAG, "oled_task started");
    s_oled_task_running = true;

    ssd1306_config_t cfg = {
        .bus = s_i2c_bus,
        .addr = SSD1306_I2C_ADDR_DEFAULT,
        .scl_speed_hz = SSD1306_I2C_SPEED_DEFAULT,
        .timeout_ms = 100,
    };
    ssd1306_handle_t oled = NULL;
    bool init_failed = false;

    // Wait for the sensor bus to be created by app_main before probing.
    vTaskDelay(pdMS_TO_TICKS(1000));

    for (;;) {
        if (s_i2c_rebuild_request) {
            if (oled != NULL) {
                esp_err_t err = oled_deinit_guarded(oled);
                if (err == ESP_OK) {
                    oled = NULL;
                    s_oled_released = true;
                } else {
                    s_oled_released = false;
                    ESP_LOGW(OLED_TAG,
                             "SSD1306 release for bus rebuild failed: %s; retry",
                             esp_err_to_name(err));
                }
            } else {
                s_oled_released = true;
            }
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }

        if (s_i2c_bus == NULL) {
            vTaskDelay(pdMS_TO_TICKS(OLED_INIT_RETRY_MS));
            continue;
        }

        if (oled == NULL) {
            esp_err_t err = oled_init_guarded(&cfg, &oled);
            if (err != ESP_OK) {
                if (!init_failed) {
                    ESP_LOGW(OLED_TAG, "SSD1306 init failed: %s; will retry",
                             esp_err_to_name(err));
                    init_failed = true;
                }
                vTaskDelay(pdMS_TO_TICKS(OLED_INIT_RETRY_MS));
                continue;
            }
            init_failed = false;
            ESP_LOGI(OLED_TAG, "SSD1306 ready, refreshing every %d ms", OLED_REFRESH_MS);
        }

        // Snapshot the latest sample under the report lock (same guard used by
        // the ZCL callbacks), then render.
        sensor_sample_t sample;
        portENTER_CRITICAL(&s_report_state_lock);
        sample = s_last_sample;
        portEXIT_CRITICAL(&s_report_state_lock);

        char line[32];
        ssd1306_clear(oled);

        ssd1306_draw_text(oled, 0, 0, "NODE A SENSOR");
        ssd1306_draw_hline(oled, 0, 8, SSD1306_WIDTH, true);

        if (sample.valid_flags & SAMPLE_FLAG_TEMP) {
            snprintf(line, sizeof(line), "T:%.1fC H:%.1f%%",
                     sample.temp / 100.0f, sample.hum / 100.0f);
        } else {
            snprintf(line, sizeof(line), "T:--.-C H:--.-%%");
        }
        ssd1306_draw_text(oled, 0, 12, line);

        if (sample.valid_flags & SAMPLE_FLAG_PRESSURE) {
            snprintf(line, sizeof(line), "P:%.1f hPa", sample.pressure / 10.0f);
        } else {
            snprintf(line, sizeof(line), "P:--.- hPa");
        }
        ssd1306_draw_text(oled, 0, 22, line);

        if (sample.valid_flags & SAMPLE_FLAG_ECO2) {
            snprintf(line, sizeof(line), "CO2:%u TVOC:%u",
                     sample.eco2, sample.tvoc);
        } else {
            snprintf(line, sizeof(line), "CO2:---- TVOC:---");
        }
        ssd1306_draw_text(oled, 0, 32, line);

        if (sample.valid_flags & SAMPLE_FLAG_RADAR) {
            snprintf(line, sizeof(line), "R:%u %u/%ucm L:%u",
                     sample.radar_target_state,
                     sample.radar_moving_dist_cm,
                     sample.radar_static_dist_cm,
                     sample.lux);
        } else if (sample.valid_flags & SAMPLE_FLAG_PRESENCE) {
            snprintf(line, sizeof(line), "OCC:%u", sample.presence);
        } else {
            snprintf(line, sizeof(line), "R:--");
        }
        ssd1306_draw_text(oled, 0, 42, line);

        snprintf(line, sizeof(line), "ZIGBEE:%s 0x%04X",
                 s_zigbee_connected ? "OK" : "NO", s_short_addr);
        ssd1306_draw_text(oled, 0, 54, line);

        esp_err_t flush_err = oled_flush_guarded(oled);
        if (flush_err != ESP_OK) {
            ESP_LOGW(OLED_TAG, "SSD1306 flush failed: %s; reinit next round",
                     esp_err_to_name(flush_err));
            if (flush_err != ESP_ERR_TIMEOUT) {
                esp_err_t deinit_err = oled_deinit_guarded(oled);
                if (deinit_err == ESP_OK) {
                    oled = NULL;
                } else {
                    ESP_LOGW(OLED_TAG, "SSD1306 deinit failed: %s; retry next round",
                             esp_err_to_name(deinit_err));
                }
            }
            vTaskDelay(pdMS_TO_TICKS(OLED_INIT_RETRY_MS));
            continue;
        }

        vTaskDelay(pdMS_TO_TICKS(OLED_REFRESH_MS));
    }
}

// ==================== Main ====================


// ==================== P1 low power ====================

static esp_err_t power_management_init(void)
{
    esp_pm_config_t pm_config = {
        .max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        .min_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,
        // P1 debug mode (CONFIG_NODE_A_DEBUG_MODE=y): disable light sleep so the
        // USB Serial/JTAG console stays responsive for debugging. Default low-power
        // mode keeps light sleep enabled.
#ifdef CONFIG_NODE_A_DEBUG_MODE
        .light_sleep_enable = false,
#else
        .light_sleep_enable = true,
#endif
    };
    esp_err_t err = esp_pm_configure(&pm_config);
    // The compile-time default is mirrored into the runtime variable so the
    // gateway can later override it (RF_CMD_DEBUG_ON/OFF) without a rebuild.
#ifdef CONFIG_NODE_A_DEBUG_MODE
    s_debug_mode = true;
#else
    s_debug_mode = false;
#endif
#ifdef CONFIG_NODE_A_DEBUG_MODE
    ESP_LOGI(TAG, "POWER: debug mode ON (light sleep disabled, serial always on)");
#else
    ESP_LOGI(TAG, "POWER: low-power mode (light sleep enabled, serial mostly silent)");
#endif
    return err;
}

// Active light sleep helper: called in sensor sampling gaps. Keeps Zigbee
// stack, I2C and UART peripheral state intact (peripheral power-down is NOT
// enabled), so wake-up needs no re-init. USB Serial/JTAG is unavailable in
// light sleep, so an attached USB host keeps the CPU awake. Logs sleep
// duration, wake cause and RTC time for power verification.
static void low_power_light_sleep(uint32_t max_sleep_ms)
{
    static bool s_skip_logged = false;
    bool debug_mode = s_debug_mode;
#ifdef CONFIG_NODE_A_DEBUG_MODE
    debug_mode = true;
#endif

    iot_usb_sleep_decision_t decision =
        iot_usb_sleep_decide(debug_mode, iot_usb_serial_jtag_host_connected());
    if (decision != IOT_USB_SLEEP_ALLOWED) {
        if (!s_skip_logged) {
            ESP_LOGI(TAG, "LIGHT_SLEEP: skipped (%s)",
                     decision == IOT_USB_SLEEP_SKIP_DEBUG
                         ? "debug mode"
                         : "USB host connected");
            s_skip_logged = true;
        }
        (void)max_sleep_ms;
        return;
    }
    s_skip_logged = false;

    if (max_sleep_ms == 0) {
        return;
    }
    int64_t t_before = esp_timer_get_time();
    // Wake up after max_sleep_ms if nothing else wakes us earlier.
    esp_sleep_enable_timer_wakeup((uint64_t)max_sleep_ms * 1000ULL);
    esp_light_sleep_start();
    int64_t t_after = esp_timer_get_time();
    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    ESP_LOGI(TAG, "LIGHT_SLEEP: slept=%lld ms wake_cause=%d rtc=%lld",
             (long long)((t_after - t_before) / 1000), (int)cause,
             (long long)esp_timer_get_time());
}
void app_main(void)
{
    // Initialize through the common actuator driver. Its first output is the
    // safe default OFF state for the low-level-triggered relay.
    const iot_relay_config_t relay_config = {
        .gpio = RELAY_GPIO,
        .active_low = true,
    };
    ESP_ERROR_CHECK(iot_relay_init(&relay_config, &s_relay));
    ESP_LOGI(TAG, "RELAY init OK: OFF (active_low, confirmed=0)");


    ESP_LOGI(TAG, "=============================");
    ESP_LOGI(TAG, "Combined Sensor + Switch Node v3.1 (ZCL)");
    ESP_LOGI(TAG, "=============================");

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
    ESP_ERROR_CHECK(power_management_init());
    rf_power_init();

    // GPIO4 was configured and held high at the very start of app_main.

    esp_err_t i2c_err = i2c_sensor_bus_init();
    if (i2c_err != ESP_OK) {
        // A damaged or temporarily unresponsive sensor bus must not prevent
        // Zigbee from starting; the sensor task keeps rebuilding the bus.
        ESP_LOGE(TAG, "I2C init unavailable at startup: %s; Zigbee will continue",
                 esp_err_to_name(i2c_err));
    } else {
        ESP_LOGI(TAG, "I2C init OK (SDA=%d SCL=%d)", I2C_SDA_PIN, I2C_SCL_PIN);

#ifdef CONFIG_NODE_A_DEBUG_MODE
        /*
         * 诊断扫描只保留在调试构建。生产启动不能因为传感器总线异常而
         * 阻塞 Zigbee：只探测已知地址，并先确认总线没有被拉低。
         */
        int sda_level = gpio_get_level(I2C_SDA_PIN);
        int scl_level = gpio_get_level(I2C_SCL_PIN);
        if (sda_level == 0 || scl_level == 0) {
            ESP_LOGE(TAG,
                     "I2C SCAN: bus held low (SDA=%d SCL=%d); skip probe",
                     sda_level, scl_level);
        } else {
            static const uint8_t probe_addrs[] = {
                0x23, 0x38, 0x53, 0x68, 0x76, 0x77,
            };
            for (size_t i = 0; i < sizeof(probe_addrs); i++) {
                if (i2c_master_probe(s_i2c_bus, probe_addrs[i],
                                     I2C_SCAN_TIMEOUT_MS) == ESP_OK) {
                    ESP_LOGW(TAG, "I2C SCAN: found 0x%02x", probe_addrs[i]);
                }
            }
            ESP_LOGW(TAG, "I2C SCAN: known addresses checked");
        }
#else
        ESP_LOGI(TAG, "I2C scan disabled in production build");
#endif
    }

    // RF task first so power-control replies can be handled during bring-up.
    xTaskCreate(rf_power_task, "rf-power", 3072, NULL, 5, &s_rf_power_task);
    // Create the sensor task first so its notification handle exists before
    // the Zigbee task registers the APS confirm callback.
    xTaskCreate(sensor_task, "sensor", 6144, NULL, 5, &s_sensor_task_handle);
    xTaskCreate(radar_sample_task, "radar-sample", 3072, NULL, 4, NULL);
    xTaskCreate(zigbee_task, "zigbee", 16384, NULL, 5, NULL);
    ESP_LOGI(TAG, "Creating OLED task...");
    BaseType_t oled_rc = xTaskCreate(oled_task, "oled", 6144, NULL, 3, NULL);
    ESP_LOGI(TAG, "OLED task rc=%d", (int)oled_rc);
    if (oled_rc != pdPASS) {
        ESP_LOGE(TAG, "OLED task create failed: %d", (int)oled_rc);
    }

    ESP_LOGI(TAG, "Zigbee sensor node ready!");
}

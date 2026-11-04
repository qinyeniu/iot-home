/**
 * IoT-Home Node B - Control Node Firmware (ESP32-C6 SuperMini)
 *
 * Zigbee End Device + multi-actuator control node.
 *
 * Features:
 *  - ZCL On/Off light (cluster 0x0006) -> relay only (kept for gateway compatibility)
 *  - Private APS channel (0xFC10, V2 8-byte RF frame) for independent actuator
 *    commands: relay / buzzer / fan / servo / WS2812 (audio reserved for next round)
 *  - Each actuator is driven independently so the gateway/cloud can combine them
 *    freely in the future.
 *
 * Hardware (Node B / C6-3):
 *  - Relay     IN=IO4  (3.3V low-level trigger, LOW=energize / HIGH=release)
 *  - Buzzer     I/O=IO1 (5V active low, LOW=beep / HIGH=silent)
 *  - L9110 fan  INA=IO6, INB=IO7 (LOW on INA -> forward, LOW on INB -> reverse)
 *  - MG90S servo signal=IO0 (LEDC PWM 50Hz, 0.5ms..2.5ms), 5V external supply + GND
 *  - Onboard WS2812 = IO8 (RMT, GRB)
 *  - (Reserved) MAX98357A: BCLK=IO14, WS=IO20, DIN=IO5, SD=floating, GAIN=GND
 *
 * The node joins the existing Zigbee network; NVRAM is preserved.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "driver/rmt_tx.h"
#include "esp_check.h"
#include "esp_zigbee_core.h"
#include "ha/esp_zigbee_ha_standard.h"
#include "led_strip_encoder.h"

#define SWITCH_CHANNEL_MASK (1l << 26)
#define SWITCH_ENDPOINT     10

/* ---------------- Actuator GPIO mapping (Node B) ---------------- */
#define RELAY_GPIO          GPIO_NUM_4   /* low-level trigger */
#define BUZZER_GPIO         GPIO_NUM_1   /* low-level beep */
#define FAN_INA_GPIO        GPIO_NUM_6   /* forward control (low active) */
#define FAN_INB_GPIO        GPIO_NUM_7   /* reverse control (low active) */
#define SERVO_GPIO          GPIO_NUM_0   /* LEDC PWM */
#define WS2812_GPIO         GPIO_NUM_8   /* onboard RGB (RMT) */

/* ---------------- Servo (LEDC) ---------------- */
#define SERVO_LEDC_TIMER        LEDC_TIMER_0
#define SERVO_LEDC_CHANNEL      LEDC_CHANNEL_0
#define SERVO_LEDC_MODE         LEDC_LOW_SPEED_MODE
#define SERVO_PWM_FREQ_HZ       50
#define SERVO_PWM_RES_BITS      LEDC_TIMER_14_BIT
#define SERVO_PWM_MAX_DUTY      ((1 << 14) - 1)   /* 16383 */
#define SERVO_PULSE_MIN_US      500
#define SERVO_PULSE_MAX_US      2500
#define SERVO_PERIOD_US         20000             /* 50Hz */

/* ---------------- WS2812 (RMT) ---------------- */
#define WS2812_RESOLUTION_HZ    10000000          /* 10MHz, 1 tick = 0.1us */

/* ---------------- Private RF command channel ---------------- */
#define RF_POWER_CLUSTER_ID     0xFC10
#define RF_PACKET_MAGIC0        0x52              /* 'R' */
#define RF_PACKET_MAGIC1        0x46              /* 'F' */
#define RF_PACKET_VERSION       2
#define RF_PACKET_LEN           8
#define EP_SENSOR               10
#define COORDINATOR_SHORT_ADDR  0x0000

/* Node B actuator command codes (independent control) */
#define RF_CMD_NB_RELAY         0x20   /* payload[5]: 0=release 1=energize */
#define RF_CMD_NB_BUZZER        0x21   /* payload[5]: 0=off 1=on */
#define RF_CMD_NB_FAN           0x22   /* payload[5]: 0=stop 1=forward 2=reverse */
#define RF_CMD_NB_SERVO         0x23   /* payload[5..6]: pulse width us (500..2500) */
#define RF_CMD_NB_WS2812        0x24   /* payload[5..7]: R,G,B */
#define RF_CMD_NB_AUDIO         0x25   /* reserved for MAX98357A next round */

static const char *TAG = "node-b";

/* ---------------- Actuator state ---------------- */
static volatile bool s_relay_on = false;
static volatile bool s_buzzer_on = false;
static volatile uint8_t s_fan_mode = 0;   /* 0=stop 1=forward 2=reverse */
static volatile uint16_t s_servo_pulse_us = 1500;
static volatile uint32_t s_ws2812_rgb = 0x000000;  /* 0xRRGGBB */

/* ---------------- WS2812 RMT handles ---------------- */
static rmt_channel_handle_t s_ws2812_chan = NULL;
static rmt_encoder_handle_t s_ws2812_encoder = NULL;

/* ================= Relay ================= */
static void relay_set(bool on)
{
    s_relay_on = on;
    gpio_set_level(RELAY_GPIO, on ? 0 : 1);
    ESP_LOGI(TAG, "RELAY %s", on ? "ON" : "OFF");
}

/* ================= Buzzer ================= */
static void buzzer_set(bool on)
{
    s_buzzer_on = on;
    gpio_set_level(BUZZER_GPIO, on ? 0 : 1);
    ESP_LOGI(TAG, "BUZZER %s", on ? "ON" : "OFF");
}

/* ================= Fan (L9110) ================= */
static void fan_set(uint8_t mode)
{
    s_fan_mode = mode;
    switch (mode) {
    case 0:  /* stop */
        gpio_set_level(FAN_INA_GPIO, 1);
        gpio_set_level(FAN_INB_GPIO, 1);
        ESP_LOGI(TAG, "FAN STOP");
        break;
    case 1:  /* forward */
        gpio_set_level(FAN_INA_GPIO, 0);
        gpio_set_level(FAN_INB_GPIO, 1);
        ESP_LOGI(TAG, "FAN FORWARD");
        break;
    case 2:  /* reverse */
        gpio_set_level(FAN_INA_GPIO, 1);
        gpio_set_level(FAN_INB_GPIO, 0);
        ESP_LOGI(TAG, "FAN REVERSE");
        break;
    default:
        ESP_LOGW(TAG, "FAN invalid mode=%u", (unsigned)mode);
        break;
    }
}

/* ================= Servo (LEDC PWM) ================= */
static esp_err_t servo_init(void)
{
    ledc_timer_config_t timer_cfg = {
        .speed_mode = SERVO_LEDC_MODE,
        .timer_num = SERVO_LEDC_TIMER,
        .duty_resolution = SERVO_PWM_RES_BITS,
        .freq_hz = SERVO_PWM_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer_cfg), TAG, "servo timer config failed");

    ledc_channel_config_t ch_cfg = {
        .gpio_num = SERVO_GPIO,
        .speed_mode = SERVO_LEDC_MODE,
        .channel = SERVO_LEDC_CHANNEL,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = SERVO_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_RETURN_ON_ERROR(ledc_channel_config(&ch_cfg), TAG, "servo channel config failed");
    return ESP_OK;
}

static void servo_set_pulse_us(uint16_t pulse_us)
{
    if (pulse_us < SERVO_PULSE_MIN_US) {
        pulse_us = SERVO_PULSE_MIN_US;
    }
    if (pulse_us > SERVO_PULSE_MAX_US) {
        pulse_us = SERVO_PULSE_MAX_US;
    }
    s_servo_pulse_us = pulse_us;
    uint32_t duty = (uint32_t)pulse_us * SERVO_PWM_MAX_DUTY / SERVO_PERIOD_US;
    ledc_set_duty(SERVO_LEDC_MODE, SERVO_LEDC_CHANNEL, duty);
    ledc_update_duty(SERVO_LEDC_MODE, SERVO_LEDC_CHANNEL);
    ESP_LOGI(TAG, "SERVO pulse=%u us (duty=%lu)", (unsigned)pulse_us, (unsigned long)duty);
}

/* ================= WS2812 (RMT) ================= */
static esp_err_t ws2812_init(void)
{
    rmt_tx_channel_config_t tx_chan = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .gpio_num = WS2812_GPIO,
        .mem_block_symbols = 64,
        .resolution_hz = WS2812_RESOLUTION_HZ,
        .trans_queue_depth = 4,
    };
    ESP_RETURN_ON_ERROR(rmt_new_tx_channel(&tx_chan, &s_ws2812_chan), TAG, "ws2812 channel failed");

    led_strip_encoder_config_t enc_cfg = {
        .resolution = WS2812_RESOLUTION_HZ,
    };
    ESP_RETURN_ON_ERROR(rmt_new_led_strip_encoder(&enc_cfg, &s_ws2812_encoder), TAG, "ws2812 encoder failed");
    ESP_RETURN_ON_ERROR(rmt_enable(s_ws2812_chan), TAG, "ws2812 enable failed");
    return ESP_OK;
}

/* Send GRB pixels to the onboard WS2812. rgb = 0xRRGGBB */
static void ws2812_set_rgb(uint32_t rgb)
{
    s_ws2812_rgb = rgb;
    uint8_t pixels[3];
    pixels[0] = (rgb >> 16) & 0xFF;  /* G */
    pixels[1] = (rgb >> 8) & 0xFF;   /* R */
    pixels[2] = rgb & 0xFF;          /* B */
    /* Note: led_strip_encoder uses GRB order with msb_first, so we send G,R,B */
    rmt_transmit_config_t tx_cfg = {
        .loop_count = 0,
    };
    esp_err_t err = rmt_transmit(s_ws2812_chan, s_ws2812_encoder, pixels, sizeof(pixels), &tx_cfg);
    if (err == ESP_OK) {
        err = rmt_tx_wait_all_done(s_ws2812_chan, portMAX_DELAY);
    }
    ESP_LOGI(TAG, "WS2812 RGB=0x%06lx %s", (unsigned long)rgb,
             err == ESP_OK ? "OK" : "ERR");
}

/* ================= GPIO init ================= */
static void actuators_gpio_init(void)
{
    /* Relay + buzzer + fan: all outputs, safe default (HIGH = released/silent/stop) */
    gpio_config_t out_cfg = {
        .pin_bit_mask = (1ULL << RELAY_GPIO) |
                        (1ULL << BUZZER_GPIO) |
                        (1ULL << FAN_INA_GPIO) |
                        (1ULL << FAN_INB_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&out_cfg));
    gpio_set_level(RELAY_GPIO, 1);
    gpio_set_level(BUZZER_GPIO, 1);
    gpio_set_level(FAN_INA_GPIO, 1);
    gpio_set_level(FAN_INB_GPIO, 1);
}

/* ================= RF command handling ================= */
static void nb_handle_rf_command(const uint8_t *asdu)
{
    uint8_t command = asdu[3];
    switch (command) {
    case RF_CMD_NB_RELAY:
        relay_set(asdu[5] ? true : false);
        break;
    case RF_CMD_NB_BUZZER:
        buzzer_set(asdu[5] ? true : false);
        break;
    case RF_CMD_NB_FAN:
        fan_set(asdu[5]);
        break;
    case RF_CMD_NB_SERVO: {
        uint16_t pulse = ((uint16_t)asdu[5] << 8) | asdu[6];
        servo_set_pulse_us(pulse);
        break;
    }
    case RF_CMD_NB_WS2812: {
        uint32_t rgb = ((uint32_t)asdu[5] << 16) |
                      ((uint32_t)asdu[6] << 8) |
                      (uint32_t)asdu[7];
        ws2812_set_rgb(rgb);
        break;
    }
    case RF_CMD_NB_AUDIO:
        ESP_LOGI(TAG, "AUDIO cmd received but not implemented yet (reserved)");
        break;
    default:
        ESP_LOGW(TAG, "RF: unknown Node-B command=0x%02x", (unsigned)command);
        break;
    }
}

static esp_err_t zb_action_handler(esp_zb_core_action_callback_id_t callback_id,
                             const void *data)
{
    if (callback_id == ESP_ZB_CORE_SET_ATTR_VALUE_CB_ID) {
        const esp_zb_zcl_set_attr_value_message_t *msg = data;
        if (msg->info.cluster == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF &&
            msg->attribute.id == ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID &&
            msg->attribute.data.size == 1 &&
            msg->attribute.data.value != NULL) {
            bool on = (*(const uint8_t *)msg->attribute.data.value) != 0;
            relay_set(on);
        }
    }
    return true;
}

static bool rf_aps_indication_cb(esp_zb_apsde_data_ind_t ind)
{
    if (ind.cluster_id != RF_POWER_CLUSTER_ID) {
        return false;
    }
    if (ind.src_short_addr != COORDINATOR_SHORT_ADDR ||
        ind.src_endpoint != EP_SENSOR || ind.security_status == 0) {
        ESP_LOGW(TAG, "RF: reject unauthenticated peer 0x%04x",
                 (unsigned)ind.src_short_addr);
        return true;
    }
    if (ind.profile_id != ESP_ZB_AF_HA_PROFILE_ID ||
        ind.dst_endpoint != EP_SENSOR) {
        ESP_LOGW(TAG, "RF: reject private frame with wrong profile/endpoint");
        return true;
    }
    if (ind.asdu_length == RF_PACKET_LEN &&
        ind.asdu != NULL &&
        ind.asdu[0] == RF_PACKET_MAGIC0 &&
        ind.asdu[1] == RF_PACKET_MAGIC1 &&
        ind.asdu[2] == RF_PACKET_VERSION) {
        nb_handle_rf_command(ind.asdu);
    } else {
        ESP_LOGW(TAG, "RF: malformed private frame length=%lu",
                 (unsigned long)ind.asdu_length);
    }
    return true;
}

/* ================= Zigbee ================= */
static volatile bool s_join_settled = false;
static volatile bool s_rejoin_pending = false;

static bool short_address_is_usable(uint16_t short_addr)
{
    return short_addr != 0x0000 &&
           short_addr != 0xfffc &&
           short_addr != 0xfffd &&
           short_addr != 0xfffe;
}

/* Keep the gateway's last_seen cache fresh and publish the real relay state.
 * The gateway rejects actuator commands for nodes whose last report is stale. */
static void onoff_report_task(void *arg)
{
    (void)arg;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(10000));

        if (!esp_zb_lock_acquire(pdMS_TO_TICKS(1000))) {
            ESP_LOGW(TAG, "ONOFF report skipped: Zigbee lock unavailable");
            continue;
        }

        uint16_t short_addr = esp_zb_get_short_address();
        if (!short_address_is_usable(short_addr)) {
            esp_zb_lock_release();
            continue;
        }

        esp_zb_zcl_report_attr_cmd_t req = {
            .zcl_basic_cmd = {
                .dst_addr_u.addr_short = COORDINATOR_SHORT_ADDR,
                .dst_endpoint = EP_SENSOR,
                .src_endpoint = SWITCH_ENDPOINT,
            },
            .address_mode = ESP_ZB_APS_ADDR_MODE_16_ENDP_PRESENT,
            .clusterID = ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
            .direction = ESP_ZB_ZCL_CMD_DIRECTION_TO_CLI,
            .manuf_specific = 0,
            .manuf_code = 0,
            .attributeID = ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID,
        };
        esp_err_t err = esp_zb_zcl_report_attr_cmd_req(&req);
        esp_zb_lock_release();

        if (err == ESP_OK) {
            ESP_LOGI(TAG, "ONOFF report sent short=0x%04hx", short_addr);
        } else {
            ESP_LOGW(TAG, "ONOFF report failed: %s", esp_err_to_name(err));
        }
    }
}

static void bdb_steering_cb(uint8_t mode_mask)
{
    if (s_join_settled) {
        ESP_LOGW(TAG, "ignore stale steering request after association");
        return;
    }
    s_rejoin_pending = false;
    ESP_ERROR_CHECK(esp_zb_bdb_start_top_level_commissioning(mode_mask));
}

void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct)
{
    uint32_t *p_sg_p = signal_struct->p_app_signal;
    esp_err_t err_status = signal_struct->esp_err_status;
    esp_zb_app_signal_type_t sig_type = *p_sg_p;

    switch (sig_type) {
    case ESP_ZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "initialize stack");
        ESP_ERROR_CHECK(esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_INITIALIZATION));
        break;
    case ESP_ZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case ESP_ZB_BDB_SIGNAL_DEVICE_REBOOT:
        if (err_status == ESP_OK) {
            if (esp_zb_bdb_is_factory_new()) {
                ESP_LOGI(TAG, "factory-new: scan and join on channel 26");
                ESP_ERROR_CHECK(esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING));
            } else if (short_address_is_usable(esp_zb_get_short_address())) {
                s_join_settled = true;
                ESP_LOGI(TAG, "rebooted with prior Zigbee state");
                esp_zb_set_tx_power(0);
            } else {
                ESP_LOGW(TAG, "prior Zigbee state has no usable short address; rejoin");
                esp_zb_set_tx_power(-10);
                s_rejoin_pending = true;
                esp_zb_scheduler_alarm((esp_zb_callback_t)bdb_steering_cb,
                                       ESP_ZB_BDB_MODE_NETWORK_STEERING, 2000);
            }
        } else {
            ESP_LOGE(TAG, "device start failed: %s", esp_err_to_name(err_status));
        }
        break;
    case ESP_ZB_BDB_SIGNAL_STEERING:
        if (err_status == ESP_OK) {
            s_join_settled = true;
            s_rejoin_pending = false;
            esp_zb_set_tx_power(0);
            esp_zb_scheduler_alarm_cancel((esp_zb_callback_t)bdb_steering_cb,
                                          ESP_ZB_BDB_MODE_NETWORK_STEERING);
            esp_zb_ieee_addr_t ext_pan;
            esp_zb_get_extended_pan_id(ext_pan);
            ESP_LOGI(TAG,
                     "JOINED PAN=0x%04hx channel=%d short=0x%04hx xpan=%02x:%02x:%02x:%02x:%02x:%02x:%02x:%02x",
                     esp_zb_get_pan_id(), esp_zb_get_current_channel(),
                     esp_zb_get_short_address(),
                     ext_pan[7], ext_pan[6], ext_pan[5], ext_pan[4],
                     ext_pan[3], ext_pan[2], ext_pan[1], ext_pan[0]);
        } else {
            esp_zb_bdb_commissioning_status_t bdb_status =
                esp_zb_get_bdb_commissioning_status();
            uint16_t short_addr = esp_zb_get_short_address();
            ESP_LOGW(TAG,
                     "STEERING_RESULT status=%s bdb=%d short=0x%04hx",
                     esp_err_to_name(err_status), (int)bdb_status, short_addr);
            if ((bdb_status == ESP_ZB_BDB_STATUS_DEV_ANNCE_SEND_FAILURE ||
                 bdb_status == ESP_ZB_BDB_STATUS_ON_A_NETWORK) &&
                short_address_is_usable(short_addr)) {
                s_join_settled = true;
                s_rejoin_pending = false;
                esp_zb_set_tx_power(0);
                esp_zb_scheduler_alarm_cancel((esp_zb_callback_t)bdb_steering_cb,
                                              ESP_ZB_BDB_MODE_NETWORK_STEERING);
                ESP_LOGW(TAG, "provisional association accepted bdb=%d", (int)bdb_status);
            } else {
                ESP_LOGW(TAG, "retry steering in 5 seconds");
                s_join_settled = false;
                s_rejoin_pending = true;
                esp_zb_set_tx_power(-10);
                esp_zb_scheduler_alarm((esp_zb_callback_t)bdb_steering_cb,
                                       ESP_ZB_BDB_MODE_NETWORK_STEERING, 5000);
            }
        }
        break;
    case ESP_ZB_ZDO_DEVICE_UNAVAILABLE:
        if (!s_rejoin_pending) {
            s_join_settled = false;
            s_rejoin_pending = true;
            esp_zb_set_tx_power(-10);
            ESP_LOGW(TAG, "parent unavailable; rejoin at -10 dBm in 2 seconds");
            esp_zb_scheduler_alarm((esp_zb_callback_t)bdb_steering_cb,
                                   ESP_ZB_BDB_MODE_NETWORK_STEERING, 2000);
        }
        break;
    default:
        ESP_LOGI(TAG, "signal=%s(0x%x) status=%s",
                 esp_zb_zdo_signal_to_string(sig_type), sig_type,
                 esp_err_to_name(err_status));
        break;
    }
}

static void zigbee_task(void *arg)
{
    esp_zb_cfg_t cfg = {
        .esp_zb_role = ESP_ZB_DEVICE_TYPE_ED,
        .install_code_policy = false,
        .nwk_cfg.zed_cfg = {
            .ed_timeout = ESP_ZB_ED_AGING_TIMEOUT_64MIN,
            .keep_alive = 3000,
        },
    };
    esp_zb_init(&cfg);

    esp_zb_on_off_light_cfg_t ep_cfg = ESP_ZB_DEFAULT_ON_OFF_LIGHT_CONFIG();
    esp_zb_ep_list_t *ep = esp_zb_on_off_light_ep_create(SWITCH_ENDPOINT, &ep_cfg);
    ESP_ERROR_CHECK(ep != NULL ? ESP_OK : ESP_FAIL);
    esp_zb_device_register(ep);
    esp_zb_core_action_handler_register(zb_action_handler);
    esp_zb_aps_data_indication_handler_register(rf_aps_indication_cb);
    esp_zb_set_rx_on_when_idle(true);

    ESP_ERROR_CHECK(esp_zb_set_primary_network_channel_set(SWITCH_CHANNEL_MASK));
    esp_zb_set_tx_power(-10);
    /* Lab prototype: do not request a fresh TCLK exchange.
     * The coordinator may be unable to complete it, which previously
     * removed this node from the network shortly after joining. */
    esp_zb_secur_link_key_exchange_required_set(false);
    ESP_ERROR_CHECK(esp_zb_start(false));
    esp_zb_stack_main_loop();
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());

    /* Init actuators first with safe defaults (all OFF/released/stopped). */
    actuators_gpio_init();
    ESP_ERROR_CHECK(servo_init());
    ESP_ERROR_CHECK(ws2812_init());
    ws2812_set_rgb(0x000000);   /* turn off onboard RGB */

    ESP_LOGI(TAG, "IoT Node-B starting; relay OFF, buzzer OFF, fan STOP, servo 90deg, RGB OFF");
    xTaskCreate(zigbee_task, "zb_nodeb", 8192, NULL, 5, NULL);
    xTaskCreate(onoff_report_task, "zb_onoff_report", 4096, NULL, 4, NULL);
}
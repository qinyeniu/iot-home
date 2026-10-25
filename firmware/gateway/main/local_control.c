#include "local_control.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "iot_rotary_encoder.h"
#include "iot_ssd1306.h"
#include "driver/gpio.h"
#include "iot_rf_power_policy.h"
#include "iot_zb_node_model.h"

#define LC_TAG "local_ctrl"
#define LC_MENU_MAX_ITEMS  16
#define LC_MAX_NODES       10

/* Screen layout for SSD1306 128x64 */
#define LC_SCREEN_W  128
#define LC_SCREEN_H  64
#define LC_TITLE_Y    2
#define LC_MENU_TOP   14
#define LC_MENU_ROW_H 10
/* Only 4 rows fit between the title rule (y=13) and the bottom hint (y=56);
 * a 5th row at y=54 would collide with the hint. */
#define LC_MENU_MAX_VISIBLE 4
/* Idle timeout before the local menu yields the OLED back to the
 * always-on status/sensor pages. */
#define LC_IDLE_TIMEOUT_MS 15000

typedef enum {
    LC_MENU_ROOT = 0,
    LC_MENU_NODE_DETAIL,
    LC_MENU_RF,
    LC_MENU_INFO,
    LC_MENU_NODE_ACTIONS,
    LC_MENU_RF_ACTIONS,
} lc_menu_id_t;

typedef struct {
    const char *label;
    void (*on_enter)(void);
    void (*on_action)(int selected);
    int child_count;
    int child_base;
} lc_menu_item_t;

typedef struct {
    lc_menu_id_t id;
    const char *title;
    int item_start;
    int item_count;
} lc_menu_t;

/* Forward declarations */
static void menu_node_detail_enter(void);
static void menu_rf_enter(void);
static void menu_info_enter(void);
static void node_action(int selected);
static void rf_action(int selected);

/* --- State --- */
static iot_ssd1306_t *s_oled;
static local_control_api_t s_api;
static bool s_api_valid;
static QueueHandle_t s_evt_queue;
static iot_rotary_encoder_t s_rotary;
static volatile bool s_lc_active;
static volatile uint32_t s_last_activity_ms;

static lc_menu_id_t s_cur_menu = LC_MENU_ROOT;
static int s_cur_index;
static int s_node_count;
static uint16_t s_node_addrs[LC_MAX_NODES];
static int s_rf_mode;          /* 0 auto, 1 manual */
static int8_t s_rf_manual_dbm;
static bool s_cmd_busy;

/* Detail page state */
static uint16_t s_detail_addr;
static int s_detail_mode;     /* 0 = info, 1 = control */
static int s_detail_control_index;

/* --- Menu definitions --- */
static const lc_menu_item_t s_items[] = {
    /* Root: dynamic node list occupies indices 0..n-1, then system entries.
     * Node addresses are rendered at runtime. */
    { "RF Power",  menu_rf_enter, NULL, 0, 0 },
    { "System Info", menu_info_enter, NULL, 0, 0 },
    /* Node actions (control tab) */
    { "ON",  NULL, node_action, 0, 0 },
    { "OFF", NULL, node_action, 0, 0 },
    { "TOGGLE", NULL, node_action, 0, 0 },
    /* RF actions */
    { "AUTO", NULL, rf_action, 0, 0 },
    { "MANUAL", NULL, rf_action, 0, 0 },
    { "QUERY", NULL, rf_action, 0, 0 },
};

static lc_menu_t s_menus[] = {
    /* Root item count is set at runtime: node count + 2 system entries. */
    { LC_MENU_ROOT,         "IOT-HOME GW",  0, 0 },
    { LC_MENU_NODE_DETAIL,  "Node Detail",  0, 0 },
    /* RF page: AUTO / MANUAL / QUERY live at s_items[6..8]. */
    { LC_MENU_RF,           "RF Power",     6, 3 },
    /* System Info paints its own screen, no list items. */
    { LC_MENU_INFO,         "System Info",  0, 0 },
    /* Node control page: ON / OFF / TOGGLE live at s_items[3..5]. */
    { LC_MENU_NODE_ACTIONS, "Node Cmd",     3, 3 },
    { LC_MENU_RF_ACTIONS,   "RF Cmd",       6, 3 },
};

/* --- Menu drawing --- */
static void lc_draw_menu(const lc_menu_t *menu, int selected, int offset_x)
{
    iot_ssd1306_clear(s_oled);

    iot_ssd1306_draw_text(s_oled, (LC_SCREEN_W - (int)strlen(menu->title) * 6) / 2 + offset_x,
                           LC_TITLE_Y, menu->title);
    iot_ssd1306_draw_hline(s_oled, 0, 13, LC_SCREEN_W, true);

    int first = 0;
    if (menu->item_count > LC_MENU_MAX_VISIBLE) {
        first = selected - LC_MENU_MAX_VISIBLE / 2;
        if (first < 0) first = 0;
        if (first + LC_MENU_MAX_VISIBLE > menu->item_count) {
            first = menu->item_count - LC_MENU_MAX_VISIBLE;
        }
    }

    for (int i = 0; i < menu->item_count; i++) {
        int row = i - first;
        if (row < 0 || row >= LC_MENU_MAX_VISIBLE) continue;
        int y = LC_MENU_TOP + row * LC_MENU_ROW_H;
        char tmp[24];
        const char *label;

        if (menu->id == LC_MENU_ROOT) {
            /* Root layout: [0 .. node_count-1] nodes, then RF Power, then
             * System Info. Built here so the list stays in sync with however
             * many children happen to be online. */
            if (i < s_node_count) {
                snprintf(tmp, sizeof(tmp), "0x%04X", s_node_addrs[i]);
                label = tmp;
            } else if (i == s_node_count) {
                label = "RF Power";
            } else {
                label = "System Info";
            }
        } else {
            label = s_items[menu->item_start + i].label;
        }

        if (i == selected) {
            iot_ssd1306_fill_rect(s_oled, 0, y, LC_SCREEN_W, LC_MENU_ROW_H - 1, true);
            iot_ssd1306_draw_text_inv(s_oled, 2 + offset_x, y + 2, label);
        } else {
            iot_ssd1306_draw_text(s_oled, 2 + offset_x, y + 2, label);
        }
    }

    iot_ssd1306_draw_text(s_oled, 0, LC_SCREEN_H - 8, "ROT:sel PRESS:ok HOLD:back");
    iot_ssd1306_flush(s_oled);
}

/* --- Node detail page --- */
static void lc_draw_node_detail(void)
{
    iot_ssd1306_clear(s_oled);

    char title[24];
    snprintf(title, sizeof(title), "NODE 0x%04X", s_detail_addr);
    iot_ssd1306_draw_text(s_oled, (LC_SCREEN_W - (int)strlen(title) * 6) / 2,
                           LC_TITLE_Y, title);
    iot_ssd1306_draw_hline(s_oled, 0, 13, LC_SCREEN_W, true);

    if (s_detail_mode == 0) {
        /* Info mode: show sensor values as a scrollable list. */
        local_control_node_info_t info;
        bool have = s_api_valid && s_api.get_node_info != NULL &&
                    s_api.get_node_info(s_detail_addr, &info);

        if (!have) {
            iot_ssd1306_draw_text(s_oled, 2, 30, "NO DATA");
            iot_ssd1306_draw_text(s_oled, 2, 54, "HOLD: back");
            iot_ssd1306_flush(s_oled);
            return;
        }

        char line[24];
        /* 4 data rows at 16/26/36/46, leaving y=56 free for the hint. */
        int y = 16;
        snprintf(line, sizeof(line), "T:%4.1fC H:%4.1f%%",
                 (info.valid & IOT_ZB_MASK_TEMP) ? info.temp_raw / 100.0f : 0.0f,
                 (info.valid & IOT_ZB_MASK_HUM) ? info.hum_raw / 100.0f : 0.0f);
        iot_ssd1306_draw_text(s_oled, 2, y, line); y += 10;
        snprintf(line, sizeof(line), "P:%6.1f hPa",
                 (info.valid & IOT_ZB_MASK_PRESSURE) ? info.pressure_raw / 10.0f : 0.0f);
        iot_ssd1306_draw_text(s_oled, 2, y, line); y += 10;
        snprintf(line, sizeof(line), "CO2:%5u TVOC:%4u",
                 (info.valid & IOT_ZB_MASK_ECO2) ? info.eco2_ppm : 0,
                 (info.valid & IOT_ZB_MASK_TVOC) ? info.tvoc_ppb : 0);
        iot_ssd1306_draw_text(s_oled, 2, y, line); y += 10;
        snprintf(line, sizeof(line), "OCC:%u",
                 (info.valid & IOT_ZB_MASK_OCCUPANCY) ? info.occupancy : 0);
        iot_ssd1306_draw_text(s_oled, 2, y, line);
        iot_ssd1306_draw_text(s_oled, 0, 56, "ROT:cmd HOLD:back");
    } else {
        /* Control mode: ON/OFF/TOGGLE scrollable selection. */
        const char *cmds[3] = { "ON", "OFF", "TOGGLE" };
        for (int i = 0; i < 3; i++) {
            int y = LC_MENU_TOP + i * LC_MENU_ROW_H;
            if (i == s_detail_control_index) {
                iot_ssd1306_fill_rect(s_oled, 0, y, LC_SCREEN_W, LC_MENU_ROW_H - 1, true);
                iot_ssd1306_draw_text_inv(s_oled, 2, y + 2, cmds[i]);
            } else {
                iot_ssd1306_draw_text(s_oled, 2, y + 2, cmds[i]);
            }
        }
        iot_ssd1306_draw_text(s_oled, 0, LC_SCREEN_H - 8, "ROT:switch PRESS:send");
    }

    iot_ssd1306_flush(s_oled);
}

/* --- Enter functions --- */
static void menu_node_detail_enter(void)
{
    s_cur_menu = LC_MENU_NODE_DETAIL;
    s_cur_index = 0;
    s_detail_mode = 0;
    s_detail_control_index = 0;
    lc_draw_node_detail();
}

static void menu_rf_enter(void)
{
    s_cur_menu = LC_MENU_RF;
    s_cur_index = 0;
    lc_draw_menu(&s_menus[LC_MENU_RF], s_cur_index, 0);
}

static void menu_info_enter(void)
{
    s_cur_menu = LC_MENU_INFO;
    s_cur_index = 0;
    iot_ssd1306_clear(s_oled);
    iot_ssd1306_draw_text(s_oled, 2, 2, "SYSTEM INFO");
    iot_ssd1306_draw_hline(s_oled, 0, 13, LC_SCREEN_W, true);
    iot_ssd1306_draw_text(s_oled, 2, 18, "RF SPLIT BUILD");
    iot_ssd1306_draw_text(s_oled, 2, 30, "v1.0 local");
    iot_ssd1306_draw_text(s_oled, 2, 54, "HOLD: back");
    iot_ssd1306_flush(s_oled);
}

/* --- Actions --- */
static void node_action(int selected)
{
    if (s_api_valid && s_api.onoff_send != NULL) {
        const char *cmd = s_items[3 + selected].label;
        s_cmd_busy = true;
        bool ok = s_api.onoff_send(s_detail_addr, cmd);
        s_cmd_busy = false;

        if (s_api_valid && s_api.mqtt_publish != NULL) {
            char topic[48];
            char payload[96];
            snprintf(topic, sizeof(topic), "nodes/gw-001/status");
            snprintf(payload, sizeof(payload),
                     "{\"event\":\"local_node_cmd\",\"node\":\"zb-%04X\",\"command\":\"%s\",\"source\":\"local\"}",
                     s_detail_addr, cmd);
            s_api.mqtt_publish(topic, payload, false);
        }

        if (s_oled != NULL) {
            iot_ssd1306_clear(s_oled);
            iot_ssd1306_draw_text(s_oled, 2, 18, ok ? "CMD OK" : "CMD FAIL");
            for (int p = 0; p <= 100; p += 10) {
                iot_ssd1306_fill_rect(s_oled, 4, 40, (LC_SCREEN_W - 8) * p / 100, 6, true);
                iot_ssd1306_flush(s_oled);
                vTaskDelay(pdMS_TO_TICKS(8));
            }
            vTaskDelay(pdMS_TO_TICKS(200));
        }
    }
    lc_draw_node_detail();
}

static void rf_action(int selected)
{
    if (s_api_valid && s_api.mqtt_publish != NULL) {
        char payload[64];
        const char *cmd = s_items[6 + selected].label;
        if (strcmp(cmd, "AUTO") == 0) {
            snprintf(payload, sizeof(payload), "{\"command\":\"rf_set_auto\",\"source\":\"local\"}");
            s_rf_mode = 0;
        } else if (strcmp(cmd, "MANUAL") == 0) {
            snprintf(payload, sizeof(payload), "{\"command\":\"rf_set_power\",\"power_dbm\":%d,\"source\":\"local\"}", (int)s_rf_manual_dbm);
            s_rf_mode = 1;
        } else {
            snprintf(payload, sizeof(payload), "{\"command\":\"rf_query_power\",\"source\":\"local\"}");
        }
        s_api.mqtt_publish("nodes/gw-001/status", payload, false);
    }

    if (s_oled != NULL) {
        iot_ssd1306_clear(s_oled);
        iot_ssd1306_draw_text(s_oled, 2, 18, "RF CMD SENT");
        for (int p = 0; p <= 100; p += 10) {
            iot_ssd1306_fill_rect(s_oled, 4, 40, (LC_SCREEN_W - 8) * p / 100, 6, true);
            iot_ssd1306_flush(s_oled);
            vTaskDelay(pdMS_TO_TICKS(8));
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    /* Stay on the RF page so the user can fire another command without
     * navigating back into it. */
    s_cur_menu = LC_MENU_RF;
    lc_draw_menu(&s_menus[LC_MENU_RF], s_cur_index, 0);
}

/* --- Event handling --- */
static void lc_apply_rotation(int steps)
{
    if (s_cur_menu == LC_MENU_NODE_DETAIL) {
        if (s_detail_mode == 0) {
            /* Info mode: rotation switches to control mode (and back). */
            s_detail_mode = 1;
            s_detail_control_index = 0;
        } else {
            /* Control mode: cycle through ON/OFF/TOGGLE. */
            s_detail_control_index = (s_detail_control_index + steps + 300) % 3;
        }
        lc_draw_node_detail();
        return;
    }

    const lc_menu_t *menu = &s_menus[s_cur_menu];
    if (menu->item_count <= 0) {
        return;
    }
    int idx = s_cur_index + steps;
    idx %= menu->item_count;
    if (idx < 0) {
        idx += menu->item_count;
    }
    s_cur_index = idx;
    lc_draw_menu(menu, s_cur_index, 0);
}

static void lc_handle_event(const iot_rotary_event_msg_t *msg)
{
    ESP_LOGI(LC_TAG, "rotary event=%d ts=%u", (int)msg->event, (unsigned)msg->timestamp_ms);

    switch (msg->event) {
    case IOT_ROTARY_EVENT_CW:
    case IOT_ROTARY_EVENT_CCW:
        break;
    case IOT_ROTARY_EVENT_PRESS:
        if (s_cur_menu == LC_MENU_ROOT) {
            if (s_node_count > 0 && s_cur_index < s_node_count) {
                /* Enter selected node detail. */
                s_detail_addr = s_node_addrs[s_cur_index];
                menu_node_detail_enter();
            } else if (s_cur_index == s_node_count) {
                menu_rf_enter();
            } else if (s_cur_index == s_node_count + 1) {
                menu_info_enter();
            }
        } else if (s_cur_menu == LC_MENU_NODE_DETAIL) {
            if (s_detail_mode == 1) {
                node_action(s_detail_control_index);
            } else {
                /* Info mode: press switches to control. */
                s_detail_mode = 1;
                s_detail_control_index = 0;
                lc_draw_node_detail();
            }
        } else if (s_cur_menu == LC_MENU_RF) {
            rf_action(s_cur_index);
        } else if (s_cur_menu == LC_MENU_RF_ACTIONS) {
            rf_action(s_cur_index);
        } else if (s_cur_menu == LC_MENU_INFO) {
            s_cur_menu = LC_MENU_ROOT;
            s_cur_index = 0;
            lc_draw_menu(&s_menus[LC_MENU_ROOT], 0, 0);
        }
        break;
    case IOT_ROTARY_EVENT_LONG_PRESS:
        if (s_cur_menu == LC_MENU_ROOT) {
            /* Already at the top level: hand the OLED back to the always-on
             * scrolling page instead of redrawing the same menu. */
            s_lc_active = false;
        } else {
            s_cur_menu = LC_MENU_ROOT;
            s_cur_index = 0;
            lc_draw_menu(&s_menus[LC_MENU_ROOT], 0, 0);
        }
        break;
    default:
        break;
    }
}

/* --- Rotary GPIO ISR (gray-code state machine) --- */
#define LC_ROT_A_PIN GPIO_NUM_4
#define LC_ROT_B_PIN GPIO_NUM_5

static volatile uint8_t s_rot_last_a;

static void IRAM_ATTR rot_isr_handler(void *arg)
{
    (void)arg;
    uint8_t a = (uint8_t)gpio_get_level(LC_ROT_A_PIN);
    uint8_t b = (uint8_t)gpio_get_level(LC_ROT_B_PIN);
    uint8_t last_a = s_rot_last_a;
    s_rot_last_a = a;

    if (!(a == 1 && last_a == 0)) {
        return;
    }

    iot_rotary_event_msg_t msg = {
        .event = b ? IOT_ROTARY_EVENT_CW : IOT_ROTARY_EVENT_CCW,
        .timestamp_ms = (uint32_t)(esp_timer_get_time() / 1000),
    };
    BaseType_t higher = pdFALSE;
    xQueueSendFromISR(s_evt_queue, &msg, &higher);
    if (higher) {
        portYIELD_FROM_ISR(higher);
    }
}

static esp_err_t lc_rot_gpio_isr_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << LC_ROT_A_PIN) | (1ULL << LC_ROT_B_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    esp_err_t ret = gpio_config(&io);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = gpio_install_isr_service(0);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        return ret;
    }
    ret = gpio_isr_handler_add(LC_ROT_A_PIN, rot_isr_handler, NULL);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = gpio_isr_handler_add(LC_ROT_B_PIN, rot_isr_handler, NULL);
    return ret;
}

/* Refresh the root menu's dynamic node list. Called at boot and on the
 * periodic root redraw so newly joined Zigbee children show up without
 * requiring a reboot. */
static void lc_refresh_root_nodes(void)
{
    if (s_api_valid && s_api.list_nodes != NULL) {
        s_node_count = s_api.list_nodes(s_node_addrs, LC_MAX_NODES);
    } else if (s_api_valid && s_api.get_active_rf_addr != NULL) {
        uint16_t addr = s_api.get_active_rf_addr();
        if (addr != 0xFFFF && addr != 0) {
            s_node_addrs[0] = addr;
            s_node_count = 1;
        } else {
            s_node_count = 0;
        }
    } else {
        s_node_count = 0;
    }
    s_menus[LC_MENU_ROOT].item_count = s_node_count + 2;
    if (s_cur_index >= s_menus[LC_MENU_ROOT].item_count) {
        s_cur_index = s_menus[LC_MENU_ROOT].item_count - 1;
    }
    if (s_cur_index < 0) {
        s_cur_index = 0;
    }
}

/* --- UI task --- */
#define LC_ROT_DETENT_MERGE_MS 20

static void lc_ui_task(void *arg)
{
    (void)arg;
    iot_rotary_event_msg_t msg;
    int pending_rot = 0;
    int last_dir = 0;
    uint32_t last_dir_ts = 0;
    uint32_t last_root_refresh = 0;

    s_cur_menu = LC_MENU_ROOT;
    s_cur_index = 0;
    /* Root menu is built dynamically from the active node list. */
    lc_refresh_root_nodes();
    /* Nothing is painted here on purpose: the always-on scrolling page owns the
     * OLED until the user actually turns the knob or presses the button. */
    last_root_refresh = (uint32_t)(esp_timer_get_time() / 1000);

    while (1) {
        if (xQueueReceive(s_evt_queue, &msg, pdMS_TO_TICKS(20)) == pdTRUE) {
            bool was_active = s_lc_active;
            s_lc_active = true;
            s_last_activity_ms = msg.timestamp_ms;

            if (!was_active) {
                /* Waking from the always-on page: any knob/button activity just
                 * brings up the root menu at the first entry. The detent that
                 * woke the UI is consumed so the cursor does not jump. */
                s_cur_menu = LC_MENU_ROOT;
                s_cur_index = 0;
                pending_rot = 0;
                last_dir = 0;
                lc_refresh_root_nodes();
                lc_draw_menu(&s_menus[LC_MENU_ROOT], 0, 0);
                continue;
            }

            int dir = 0;
            if (msg.event == IOT_ROTARY_EVENT_CW) {
                dir = 1;
            } else if (msg.event == IOT_ROTARY_EVENT_CCW) {
                dir = -1;
            }

            if (dir != 0) {
                if (last_dir != dir ||
                    (uint32_t)(msg.timestamp_ms - last_dir_ts) >= LC_ROT_DETENT_MERGE_MS) {
                    pending_rot += dir;
                }
                last_dir = dir;
                last_dir_ts = msg.timestamp_ms;
            } else {
                if (pending_rot != 0) {
                    lc_apply_rotation(pending_rot);
                    pending_rot = 0;
                }
                lc_handle_event(&msg);
            }
        } else {
            if (pending_rot != 0) {
                lc_apply_rotation(pending_rot);
                pending_rot = 0;
            }
            uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
            if (s_lc_active && now - s_last_activity_ms >= LC_IDLE_TIMEOUT_MS) {
                s_lc_active = false;
            }
            if (s_lc_active && s_cur_menu == LC_MENU_ROOT) {
                if (now - last_root_refresh >= 500) {
                    lc_refresh_root_nodes();
                    lc_draw_menu(&s_menus[LC_MENU_ROOT], s_cur_index, 0);
                    last_root_refresh = now;
                }
            }
        }
    }
    vTaskDelete(NULL);
}

bool local_control_is_active(void)
{
    return s_lc_active;
}

/* --- Public API --- */
esp_err_t local_control_init(iot_ssd1306_t *oled,
                             const local_control_api_t *api)
{
    if (oled == NULL || api == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    s_oled = oled;
    s_api = *api;
    s_api_valid = true;
    /* Boot state: the always-on scrolling page is what the user sees first.
     * The menu only takes over once the knob or button is used. */
    s_lc_active = false;
    s_last_activity_ms = (uint32_t)(esp_timer_get_time() / 1000);
    s_node_count = 0;
    s_rf_mode = 0;
    s_rf_manual_dbm = -10;
    s_cmd_busy = false;
    s_detail_addr = 0;
    s_detail_mode = 0;
    s_detail_control_index = 0;

    s_evt_queue = xQueueCreate(8, sizeof(iot_rotary_event_msg_t));
    if (s_evt_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    iot_rotary_encoder_config_t rot_cfg = {
        .pin_a = GPIO_NUM_4,
        .pin_b = GPIO_NUM_5,
        .pin_sw = GPIO_NUM_6,
        .debounce_ms = 20,
        .long_press_ms = 800,
        .event_queue = s_evt_queue,
    };
    esp_err_t ret = iot_rotary_encoder_start(&s_rotary, &rot_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(LC_TAG, "rotary encoder init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = lc_rot_gpio_isr_init();
    if (ret != ESP_OK) {
        ESP_LOGE(LC_TAG, "rotary gpio isr init failed: %s", esp_err_to_name(ret));
        iot_rotary_encoder_stop(&s_rotary);
        return ret;
    }

    BaseType_t task_ok = xTaskCreate(lc_ui_task, "lc_ui", 4096, NULL, 5, NULL);
    if (task_ok != pdPASS) {
        iot_rotary_encoder_stop(&s_rotary);
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(LC_TAG, "local control UI started (rotary A=4 B=5 SW=6)");
    return ESP_OK;
}

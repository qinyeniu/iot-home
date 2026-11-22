#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IOT_ZB_MASK_TEMP              0x01
#define IOT_ZB_MASK_HUM               0x02
#define IOT_ZB_MASK_LUX               0x04
#define IOT_ZB_MASK_PRESSURE          0x08
#define IOT_ZB_MASK_ECO2              0x10
#define IOT_ZB_MASK_TVOC              0x20
#define IOT_ZB_MASK_OCCUPANCY         0x40
#define IOT_ZB_MASK_RADAR             0x80
// Legacy complete-sample mask stays at the basic three measurements so old
// sleepy sensors still publish promptly; new fields ride along when present.
#define IOT_ZB_MASK_ALL \
    (IOT_ZB_MASK_TEMP | IOT_ZB_MASK_HUM | IOT_ZB_MASK_LUX)

#define IOT_ZB_TEMP_INVALID           ((int16_t)0x8000)
#define IOT_ZB_VALUE_INVALID          0xFFFF
#define IOT_ZB_NODE_INVALID           0xFFu

/* ZCL cluster ids whose 0x0000 attribute carries the measured value. */
#define IOT_ZB_CLUSTER_ILLUMINANCE    0x0400u
#define IOT_ZB_CLUSTER_TEMPERATURE    0x0402u
#define IOT_ZB_CLUSTER_PRESSURE       0x0403u
#define IOT_ZB_CLUSTER_HUMIDITY       0x0405u
#define IOT_ZB_CLUSTER_OCCUPANCY      0x0406u
#define IOT_ZB_CLUSTER_CO2            0x040Du
#define IOT_ZB_CLUSTER_TVOC           0xFC11u
#define IOT_ZB_ATTR_MEASURED_VALUE    0x0000u

/**
 * True for clusters that carry a single measured value in attribute 0x0000.
 * Reports for any other attribute in these clusters (min/max/tolerance, etc.)
 * must not be applied: their defaults would overwrite the real reading.
 */
bool iot_zb_cluster_is_measurement(uint16_t cluster);

/** True only for the primary measured-value attribute id (0x0000). */
bool iot_zb_attr_is_measured_value(uint16_t attr_id);

/**
 * Maximum bytes needed by iot_zb_node_build_telemetry() for one node with
 * every field present. Callers must allocate at least this size; a smaller
 * buffer makes the builder return false instead of emitting truncated JSON.
 */
#define IOT_ZB_TELEMETRY_MAX_LEN      256

/** Topic suffix buffer for one node's sample metadata frame. */
#define IOT_ZB_META_TOPIC_MAX_LEN     24

/** A single Zigbee child node and the latest cached application state. */
typedef struct {
    uint16_t addr;
    int16_t temp_raw;
    uint16_t hum_raw;
    uint16_t lux_raw;
    int16_t pressure_raw;   /* hPa * 10, signed 0.1 hPa */
    uint16_t eco2_ppm;
    uint16_t tvoc_ppb;
    uint8_t occupancy;      /* 0/1 */
    uint8_t radar_state;            /* LD2410C: 0 none, 1 moving, 2 static, 3 both */
    uint16_t radar_move_dist_cm;
    uint8_t radar_move_energy;
    uint16_t radar_static_dist_cm;
    uint8_t radar_static_energy;
    uint16_t radar_detect_dist_cm;
    uint8_t ieee[8];
    uint8_t valid;
    uint8_t dirty;
    uint8_t active;
    uint8_t onoff_valid;
    uint8_t onoff_value;
    uint32_t first_dirty_ms;
    uint32_t last_seen_ms;
} iot_zb_node_t;

/** One LD2410C radar sample carried by a 0xFC12 report. */
typedef struct {
    uint8_t state;              /* 0 none, 1 moving, 2 static, 3 both */
    uint16_t moving_dist_cm;
    uint8_t moving_energy;
    uint16_t static_dist_cm;
    uint8_t static_energy;
    uint16_t detect_dist_cm;
} iot_zb_radar_sample_t;

/** Caller-owned backing array. The model does not allocate memory. */
typedef struct {
    iot_zb_node_t *nodes;
    uint8_t capacity;
} iot_zb_node_store_t;

/** Details from one model mutation. Not all fields apply to every operation. */
typedef struct {
    uint8_t index;
    bool found;
    bool created;
    bool became_active;
    bool was_active;
    bool first_dirty;
    bool updated;
} iot_zb_node_result_t;

/** A copied dirty node plus its slot in the caller-owned store. */
typedef struct {
    uint8_t index;
    iot_zb_node_t node;
} iot_zb_dirty_node_t;

bool iot_zb_node_store_valid(const iot_zb_node_store_t *store);

uint8_t iot_zb_node_find(const iot_zb_node_store_t *store, uint16_t addr);
uint8_t iot_zb_node_find_ieee(const iot_zb_node_store_t *store,
                              const uint8_t ieee[8]);
uint8_t iot_zb_node_get_or_create(const iot_zb_node_store_t *store,
                                  uint16_t addr);

/**
 * True when the node pointer is non-NULL and its IEEE address is not the
 * all-zero placeholder used before a join/announce fills it in.
 */
bool iot_zb_node_ieee_known(const iot_zb_node_t *node);

bool iot_zb_node_is_active(const iot_zb_node_store_t *store, uint16_t addr);
bool iot_zb_node_get_last_seen(const iot_zb_node_store_t *store,
                               uint16_t addr, uint32_t *last_seen_ms);
uint8_t iot_zb_node_count_active(const iot_zb_node_store_t *store);
uint8_t iot_zb_node_snapshot_active(const iot_zb_node_store_t *store,
                                    iot_zb_node_t *out, uint8_t max_count);

bool iot_zb_node_apply_join(const iot_zb_node_store_t *store, uint16_t addr,
                            const uint8_t ieee[8], uint32_t now_ms,
                            iot_zb_node_result_t *result);
bool iot_zb_node_apply_leave(const iot_zb_node_store_t *store,
                             const uint8_t ieee[8],
                             iot_zb_node_result_t *result);
bool iot_zb_node_apply_measurement(const iot_zb_node_store_t *store,
                                   uint16_t addr, uint8_t field_mask,
                                   uint16_t raw, uint32_t now_ms,
                                   iot_zb_node_result_t *result);
bool iot_zb_node_apply_radar(const iot_zb_node_store_t *store, uint16_t addr,
                             const iot_zb_radar_sample_t *radar,
                             uint32_t now_ms, iot_zb_node_result_t *result);
bool iot_zb_node_apply_onoff(const iot_zb_node_store_t *store, uint16_t addr,
                             uint8_t value, uint32_t now_ms,
                             iot_zb_node_result_t *result);

uint8_t iot_zb_node_take_due(const iot_zb_node_store_t *store,
                             uint32_t now_ms, uint32_t partial_delay_ms,
                             iot_zb_dirty_node_t *out, uint8_t max_count);

/** Build the telemetry payload. Returns false if output is too small. */
bool iot_zb_node_build_telemetry(const iot_zb_node_t *node,
                                 char *buffer, size_t buffer_size);

/*
 * 构造 "nodes/zb-xxxx/meta" 主题后缀（不含全局前缀）。buffer 不足或参数
 * 非法时返回 false 并写空字符串，不产生截断主题。
 */
bool iot_zb_node_build_meta_topic(uint16_t addr, char *buffer,
                                  size_t buffer_size);

#ifdef __cplusplus
}
#endif

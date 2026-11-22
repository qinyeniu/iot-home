#include "iot_zb_node_model.h"

#include <assert.h>
#include <string.h>
#include <stdio.h>

static void make_ieee(uint8_t ieee[8], uint8_t seed)
{
    for (uint8_t i = 0; i < 8; ++i) {
        ieee[i] = (uint8_t)(seed + i);
    }
}

static void test_store_lookup_and_capacity(void)
{
    iot_zb_node_t nodes[3] = {0};
    iot_zb_node_store_t store = { .nodes = nodes, .capacity = 3 };
    uint8_t ieee[8];

    assert(iot_zb_node_store_valid(&store));
    assert(!iot_zb_node_store_valid(NULL));

    make_ieee(ieee, 0x10);
    assert(iot_zb_node_find(&store, 0x1234) == IOT_ZB_NODE_INVALID);
    assert(iot_zb_node_get_or_create(&store, 0x1234) == 0);
    assert(iot_zb_node_get_or_create(&store, 0x1234) == 0);
    assert(iot_zb_node_get_or_create(&store, 0x2345) == 1);
    assert(iot_zb_node_get_or_create(&store, 0x3456) == 2);
    assert(iot_zb_node_get_or_create(&store, 0x4567) == IOT_ZB_NODE_INVALID);

    uint8_t unknown_ieee[8];

    memcpy(nodes[1].ieee, ieee, sizeof(ieee));
    make_ieee(unknown_ieee, 0xee);
    assert(iot_zb_node_find_ieee(&store, ieee) == 1);
    assert(iot_zb_node_find_ieee(&store, unknown_ieee) == IOT_ZB_NODE_INVALID);

    assert(!iot_zb_node_is_active(&store, 0x1234));
    nodes[0].active = true;
    assert(iot_zb_node_is_active(&store, 0x1234));
}

static void test_join_and_leave(void)
{
    iot_zb_node_t nodes[2] = {0};
    iot_zb_node_store_t store = { .nodes = nodes, .capacity = 2 };
    iot_zb_node_result_t result;
    uint8_t ieee[8];

    make_ieee(ieee, 0x20);
    assert(iot_zb_node_apply_join(&store, 0x82cb, ieee, 100, &result));
    assert(result.found && result.became_active && result.index == 0);
    assert(nodes[0].active && nodes[0].last_seen_ms == 100);
    assert(memcmp(nodes[0].ieee, ieee, 8) == 0);

    assert(iot_zb_node_apply_join(&store, 0x82cb, ieee, 200, &result));
    assert(result.found && !result.became_active);
    assert(nodes[0].last_seen_ms == 200);

    nodes[0].dirty = IOT_ZB_MASK_TEMP;
    assert(iot_zb_node_apply_leave(&store, ieee, &result));
    assert(result.found && result.was_active);
    assert(!nodes[0].active && nodes[0].dirty == 0);

    assert(iot_zb_node_apply_leave(&store, ieee, &result));
    assert(result.found && !result.was_active);

    make_ieee(ieee, 0x90);
    assert(iot_zb_node_apply_leave(&store, ieee, &result));
    assert(!result.found && result.index == IOT_ZB_NODE_INVALID);
}

static void test_measurement_and_onoff_reports(void)
{
    iot_zb_node_t nodes[2] = {0};
    iot_zb_node_store_t store = { .nodes = nodes, .capacity = 2 };
    iot_zb_node_result_t result;
    uint32_t last_seen = 0;

    assert(iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_TEMP, 2500, 100, &result));
    assert(result.found && result.created == false);
    assert(result.became_active && result.first_dirty && result.updated);
    assert(nodes[0].active && nodes[0].temp_raw == 2500);
    assert(nodes[0].valid == IOT_ZB_MASK_TEMP);
    assert(nodes[0].dirty == IOT_ZB_MASK_TEMP);
    assert(nodes[0].first_dirty_ms == 100);

    assert(iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_HUM, 5520, 200, &result));
    assert(!result.became_active && !result.first_dirty);
    assert(nodes[0].hum_raw == 5520);
    assert(nodes[0].first_dirty_ms == 100);

    assert(iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_LUX, 10000, 300, &result));
    assert(nodes[0].lux_raw == 10000);

    assert(iot_zb_node_get_last_seen(&store, 0x82cb, &last_seen));
    assert(last_seen == 300);

    assert(iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_PRESSURE, 10023, 320, &result));
    assert(nodes[0].pressure_raw == 10023);

    assert(iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_ECO2, 870, 340, &result));
    assert(nodes[0].eco2_ppm == 870);

    assert(iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_TVOC, 0, 360, &result));
    assert(nodes[0].tvoc_ppb == 0);

    assert(iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_OCCUPANCY, 1, 380, &result));
    assert(nodes[0].occupancy == 1);

    assert(!iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_TEMP, (uint16_t)IOT_ZB_TEMP_INVALID,
        400, &result));
    assert(!iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_HUM, IOT_ZB_VALUE_INVALID, 400, &result));
    assert(!iot_zb_node_apply_measurement(
        &store, 0x82cb, IOT_ZB_MASK_TEMP | IOT_ZB_MASK_HUM, 1, 400, &result));
    assert(!iot_zb_node_apply_measurement(&store, 0x82cb, 0, 1, 400, &result));

    /* Invalid inputs for an unused address must not allocate its slot. */
    assert(!iot_zb_node_apply_measurement(
        &store, 0x1234, IOT_ZB_MASK_TEMP, (uint16_t)IOT_ZB_TEMP_INVALID,
        400, &result));
    assert(iot_zb_node_find(&store, 0x1234) == IOT_ZB_NODE_INVALID);
    assert(!iot_zb_node_apply_onoff(&store, 0x1234, 2, 400, &result));
    assert(iot_zb_node_find(&store, 0x1234) == IOT_ZB_NODE_INVALID);
    assert(!iot_zb_node_apply_join(
        &store, 0x1234, NULL, 400, &result));
    assert(iot_zb_node_find(&store, 0x1234) == IOT_ZB_NODE_INVALID);

    assert(iot_zb_node_apply_onoff(&store, 0x82cb, 1, 500, &result));
    assert(nodes[0].onoff_valid && nodes[0].onoff_value == 1);
    assert(!iot_zb_node_apply_onoff(&store, 0x82cb, 2, 600, &result));

    /* LD2410C radar sample is applied as one block. */
    iot_zb_radar_sample_t radar = {
        .state = 2,
        .moving_dist_cm = 170,
        .moving_energy = 142,
        .static_dist_cm = 0,
        .static_energy = 142,
        .detect_dist_cm = 4608,
    };
    assert(iot_zb_node_apply_radar(&store, 0x82cb, &radar, 700, &result));
    assert(result.found && result.updated);
    assert(nodes[0].radar_state == 2);
    assert(nodes[0].radar_move_dist_cm == 170);
    assert(nodes[0].radar_move_energy == 142);
    assert(nodes[0].radar_static_dist_cm == 0);
    assert(nodes[0].radar_static_energy == 142);
    assert(nodes[0].radar_detect_dist_cm == 4608);
    assert(nodes[0].valid == (IOT_ZB_MASK_TEMP | IOT_ZB_MASK_HUM |
                              IOT_ZB_MASK_LUX | IOT_ZB_MASK_PRESSURE |
                              IOT_ZB_MASK_ECO2 | IOT_ZB_MASK_TVOC |
                              IOT_ZB_MASK_OCCUPANCY | IOT_ZB_MASK_RADAR));
    assert(nodes[0].dirty == (IOT_ZB_MASK_TEMP | IOT_ZB_MASK_HUM |
                              IOT_ZB_MASK_LUX | IOT_ZB_MASK_PRESSURE |
                              IOT_ZB_MASK_ECO2 | IOT_ZB_MASK_TVOC |
                              IOT_ZB_MASK_OCCUPANCY | IOT_ZB_MASK_RADAR));

    /* Invalid radar inputs are rejected. */
    iot_zb_radar_sample_t bad = radar;
    bad.state = 4;
    assert(!iot_zb_node_apply_radar(&store, 0x82cb, &bad, 800, &result));
    assert(!iot_zb_node_apply_radar(&store, 0x82cb, NULL, 800, &result));
    /* An unknown address is provisioned by a radar report, like other reports. */
    assert(iot_zb_node_apply_radar(&store, 0x1234, &radar, 800, &result));
    assert(iot_zb_node_find(&store, 0x1234) == 1);
    assert(nodes[1].active && nodes[1].radar_state == 2);
}

static void test_take_due_and_snapshots(void)
{
    iot_zb_node_t nodes[3] = {0};
    iot_zb_node_store_t store = { .nodes = nodes, .capacity = 3 };
    iot_zb_node_result_t result;
    iot_zb_dirty_node_t due[3];
    iot_zb_node_t active[3];

    assert(iot_zb_node_apply_measurement(
        &store, 1, IOT_ZB_MASK_TEMP, 2500, 1000, &result));

    assert(iot_zb_node_take_due(&store, 30999, 30000, due, 3) == 0);
    assert(iot_zb_node_take_due(&store, 31000, 30000, due, 3) == 1);
    assert(due[0].index == 0 && due[0].node.temp_raw == 2500);
    assert(nodes[0].dirty == 0);

    assert(iot_zb_node_apply_measurement(
        &store, 2, IOT_ZB_MASK_TEMP, 2600, 1000, &result));
    assert(iot_zb_node_apply_measurement(
        &store, 2, IOT_ZB_MASK_HUM, 5500, 1000, &result));
    assert(iot_zb_node_apply_measurement(
        &store, 2, IOT_ZB_MASK_LUX, 10000, 1000, &result));
    assert(nodes[1].dirty == IOT_ZB_MASK_ALL);

    assert(iot_zb_node_take_due(&store, 31000, 30000, due, 3) == 1);
    assert(due[0].index == 1);
    assert(nodes[1].dirty == 0);

    assert(iot_zb_node_count_active(&store) == 2);
    assert(iot_zb_node_snapshot_active(&store, active, 3) == 2);
    assert(active[0].addr == 1 && active[1].addr == 2);
}

static void test_telemetry_builder(void)
{
    iot_zb_node_t node = {0};
    char buffer[IOT_ZB_TELEMETRY_MAX_LEN];
    char small[16];

    node.addr = 0x82cb;
    node.active = true;
    node.temp_raw = 2500;
    node.hum_raw = 5520;
    node.lux_raw = 10000;
    node.pressure_raw = 10023;
    node.eco2_ppm = 870;
    node.tvoc_ppb = 0;
    node.occupancy = 1;
    node.valid = IOT_ZB_MASK_ALL | IOT_ZB_MASK_PRESSURE | IOT_ZB_MASK_ECO2 |
                 IOT_ZB_MASK_TVOC | IOT_ZB_MASK_OCCUPANCY;
    node.onoff_valid = true;
    node.onoff_value = 1;

    assert(iot_zb_node_build_telemetry(&node, buffer, sizeof(buffer)));
    assert(strcmp(buffer,
        "{\"data\":{\"temperature\":25.0,\"humidity\":55.2,"
        "\"lux\":9.0,\"pressure\":1002.3,\"eco2\":870,"
        "\"tvoc\":0,\"occupancy\":1,\"on_off\":1}}") == 0);

    /* Radar fields are emitted when the radar mask is set. */
    node.radar_state = 2;
    node.radar_move_dist_cm = 170;
    node.radar_move_energy = 142;
    node.radar_static_dist_cm = 0;
    node.radar_static_energy = 142;
    node.radar_detect_dist_cm = 4608;
    node.valid |= IOT_ZB_MASK_RADAR;
    assert(iot_zb_node_build_telemetry(&node, buffer, sizeof(buffer)));
    assert(strcmp(buffer,
        "{\"data\":{\"temperature\":25.0,\"humidity\":55.2,"
        "\"lux\":9.0,\"pressure\":1002.3,\"eco2\":870,"
        "\"tvoc\":0,\"occupancy\":1,"
        "\"radar\":{\"state\":2,\"move_cm\":170,\"move_e\":142,"
        "\"static_cm\":0,\"static_e\":142,\"detect_cm\":4608},"
        "\"on_off\":1}}") == 0);

    assert(!iot_zb_node_build_telemetry(&node, small, sizeof(small)));

    /* The declared maximum must cover the widest possible field values. */
    node.temp_raw = -4000;
    node.hum_raw = 10000;
    node.lux_raw = 0xFFFF;
    node.pressure_raw = 11000;
    node.eco2_ppm = 0xFFFF;
    node.tvoc_ppb = 0xFFFF;
    node.radar_state = 255;
    node.radar_move_dist_cm = 0xFFFF;
    node.radar_move_energy = 255;
    node.radar_static_dist_cm = 0xFFFF;
    node.radar_static_energy = 255;
    node.radar_detect_dist_cm = 0xFFFF;
    assert(iot_zb_node_build_telemetry(&node, buffer, sizeof(buffer)));
}

static void test_meta_topic_builder(void)
{
    char topic[IOT_ZB_META_TOPIC_MAX_LEN];
    char small[8];

    assert(iot_zb_node_build_meta_topic(0x941cU, topic, sizeof(topic)));
    assert(strcmp(topic, "nodes/zb-941c/meta") == 0);
    assert(iot_zb_node_build_meta_topic(0x0000U, topic, sizeof(topic)));
    assert(strcmp(topic, "nodes/zb-0000/meta") == 0);
    assert(iot_zb_node_build_meta_topic(0xffffU, topic, sizeof(topic)));
    assert(strcmp(topic, "nodes/zb-ffff/meta") == 0);

    memset(small, 0xAA, sizeof(small));
    assert(!iot_zb_node_build_meta_topic(0x941cU, small, sizeof(small)));
    assert(small[0] == '\0');
    assert(!iot_zb_node_build_meta_topic(0x941cU, NULL, sizeof(topic)));
    assert(!iot_zb_node_build_meta_topic(0x941cU, topic, 0U));
}

static void test_ieee_known(void)
{
    iot_zb_node_t node = {0};
    uint8_t ieee[8];

    assert(!iot_zb_node_ieee_known(NULL));
    assert(!iot_zb_node_ieee_known(&node));

    make_ieee(ieee, 0x30);
    memcpy(node.ieee, ieee, sizeof(ieee));
    assert(iot_zb_node_ieee_known(&node));

    /* Zero bytes inside a real IEEE are legal; only all-zero is unknown. */
    memset(node.ieee, 0, sizeof(node.ieee));
    node.ieee[3] = 0x01;
    assert(iot_zb_node_ieee_known(&node));
}

static void test_measurement_cluster_and_attr_guards(void)
{
    /* Only the primary measured-value attribute carries the sample. */
    assert(iot_zb_cluster_is_measurement(0x0400));
    assert(iot_zb_cluster_is_measurement(0x0402));
    assert(iot_zb_cluster_is_measurement(0x0403));
    assert(iot_zb_cluster_is_measurement(0x0405));
    assert(iot_zb_cluster_is_measurement(0x0406));
    assert(iot_zb_cluster_is_measurement(0x040D));
    assert(iot_zb_cluster_is_measurement(0xFC11));

    /* On/off, radar and meta clusters are not plain measurements. */
    assert(!iot_zb_cluster_is_measurement(0x0006));
    assert(!iot_zb_cluster_is_measurement(0xFC12));
    assert(!iot_zb_cluster_is_measurement(0xFC13));
    assert(!iot_zb_cluster_is_measurement(0x0000));

    assert(iot_zb_attr_is_measured_value(0x0000));
    /* min/max/tolerance and any other attribute must be ignored. */
    assert(!iot_zb_attr_is_measured_value(0x0001));
    assert(!iot_zb_attr_is_measured_value(0x0002));
    assert(!iot_zb_attr_is_measured_value(0x0006));
}

int main(void)
{
    test_store_lookup_and_capacity();
    test_join_and_leave();
    test_measurement_and_onoff_reports();
    test_take_due_and_snapshots();
    test_telemetry_builder();
    test_meta_topic_builder();
    test_ieee_known();
    test_measurement_cluster_and_attr_guards();
    puts("iot_zb_node_model host tests passed");
    return 0;
}

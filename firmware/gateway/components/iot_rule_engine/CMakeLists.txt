idf_component_register(SRCS "iot_rule_engine.c"
                       INCLUDE_DIRS "include"
                       REQUIRES nvs_flash json esp_timer iot_zb_node_model)

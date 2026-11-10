idf_component_register(SRCS "iot_provisioning_runtime.c"
                            "iot_provisioning_runtime_commit.c"
                            "iot_provisioning_runtime_commit_map.c"
                            "iot_provisioning_runtime_http.c"
                            "iot_provisioning_runtime_mqtt.c"
                            "iot_provisioning_runtime_worker.c"
                            "iot_provisioning_runtime_worker_support.c"
                            "iot_provisioning_runtime_worker_policy.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common esp_event esp_hw_support esp_http_server
                                esp_netif esp_timer esp_wifi json
                                iot_mqtt_client iot_product_config
                                iot_provisioning_command
                                iot_provisioning_http
                                iot_provisioning_recovery_quiesce
                                iot_provisioning_session iot_provisioning_wifi_event
                                iot_provisioning_wifi_owner iot_provisioning_wifi_phase
                                lwip
                       EMBED_FILES "iot_provisioning_page.html")

idf_component_register(SRCS "iot_provisioning_runtime.c"
                            "iot_provisioning_runtime_http.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_common esp_event esp_hw_support esp_http_server
                                esp_netif esp_timer esp_wifi json
                                iot_provisioning_http iot_provisioning_session lwip
                       EMBED_FILES "iot_provisioning_page.html")

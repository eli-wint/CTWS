idf_component_register(SRCS "main.cpp" "web_server.cpp"
                    INCLUDE_DIRS "."
                    REQUIRES esp_driver_gpio esp_event esp_http_server esp_netif esp_wifi led_strip log nvs_flash)

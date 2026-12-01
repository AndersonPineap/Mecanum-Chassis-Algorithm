idf_component_register(
    SRCS "main.cpp" "bridge.cpp" "wifi_link.cpp" "dashboard.cpp"
    PRIV_INCLUDE_DIRS "../../Protocol"
    EMBED_TXTFILES "web/dashboard.html" "web/dashboard.css" "web/dashboard.js"
    PRIV_REQUIRES ble_uart bootloader_support esp_driver_uart esp_event
                  esp_http_server esp_hw_support esp_netif esp_wifi lwip nvs_flash)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)

idf_component_register(
    SRCS "main.cpp" "bridge.cpp" "wifi_link.cpp"
    PRIV_REQUIRES ble_uart bootloader_support esp_driver_uart esp_event
                  esp_hw_support esp_netif esp_wifi lwip nvs_flash)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)

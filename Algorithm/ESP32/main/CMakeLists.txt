idf_component_register(SRCS "main.cpp"
    PRIV_REQUIRES esp_driver_uart esp_wifi esp_netif esp_event esp_timer
                  esp_system esp_hw_support nvs_flash lwip bootloader_support)
target_compile_definitions(${COMPONENT_LIB} PRIVATE PCB3_CHANNEL=${PCB3_CHANNEL})
idf_build_set_property(LINK_OPTIONS "-Wl,--wrap=esp_cpu_wait_for_intr" APPEND)


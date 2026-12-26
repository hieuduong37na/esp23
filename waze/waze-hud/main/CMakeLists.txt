# ESP-IDF 6 moved cJSON out of the core into the component manager.
if(IDF_VERSION_MAJOR GREATER_EQUAL 6)
    set(WAZE_HUD_JSON_COMPONENT espressif__cjson)
else()
    set(WAZE_HUD_JSON_COMPONENT json)
endif()

idf_component_register(
    SRCS
        "app_main.cpp"
        "bluetooth/ble_transport.cpp"
        "monitor/monitor_link.cpp"
        "protocol/hlp_core.c"
        "protocol/hlp_protocol.cpp"
        "protocol/hlp_decoder.cpp"
        "state/hud_state_store.cpp"
        "display/display_driver.cpp"
        "display/hud_renderer.cpp"
        "display/bitmap_font.cpp"
        "assets/generated_assets.cpp"
        "config/device_config.cpp"
        "system/system_status.cpp"
        "ota/wifi_ota_manager.cpp"
        "touch/touch_sensor.cpp"
        "vietmap/arrow_image.cpp"
        "vietmap/arrow_mask.cpp"
        "vietmap/vietmap_decoder.cpp"
        "vietmap/vietmap_link.cpp"
    INCLUDE_DIRS "."
    REQUIRES bt esp_adc esp_lcd esp_driver_gpio esp_driver_ledc esp_driver_spi esp_driver_usb_serial_jtag esp_hw_support esp_rom nvs_flash ${WAZE_HUD_JSON_COMPONENT} esp_wifi esp_http_server esp_netif app_update esp_http_client
)

target_compile_options(${COMPONENT_LIB} PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17>
    -Wall -Wextra -Werror=return-type
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    WAZE_HUD_FIRMWARE_VERSION="${PROJECT_VER}"
)

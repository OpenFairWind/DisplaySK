idf_component_register(SRCS "bsp_qemu.c" "usb_qemu.c" "eth_qemu.c" "psram_qemu.c" "console.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_lvgl_port esp_lcd lvgl
    PRIV_REQUIRES esp_eth usb esp_driver_uart esp_timer esp_psram heap)
idf_component_get_property(hid espressif__usb_host_hid COMPONENT_LIB)
target_link_libraries(${COMPONENT_LIB} PRIVATE ${hid})
# the firmware calls these; the linker sends the calls here
foreach(f
    esp_psram_impl_enable esp_psram_impl_get_physical_size esp_psram_impl_get_available_size
    esp_eth_mac_new_esp32 esp_eth_phy_new_ip101
    usb_host_install usb_host_lib_handle_events
    hid_host_install hid_host_device_open hid_host_device_close hid_host_device_start
    hid_host_device_get_params hid_host_get_device_info hid_host_get_report_descriptor
    hid_host_device_get_raw_input_report_data
    hid_class_request_get_report hid_class_request_set_idle hid_class_request_set_protocol)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=${f}")
endforeach()
# keep the wrappers: nothing here calls them by name
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,-u,__wrap_usb_host_install" "-Wl,-u,__wrap_esp_psram_impl_enable" "-Wl,-u,__wrap_esp_eth_mac_new_esp32")

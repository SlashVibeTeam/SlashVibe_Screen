set(SV_BSP_USB_DEVICE_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/src/usb_device/device.c"
    "${CMAKE_CURRENT_LIST_DIR}/src/usb_device/cdc_rx.c"
    "${CMAKE_CURRENT_LIST_DIR}/src/usb_device/cdc_tx.c"
    "${CMAKE_CURRENT_LIST_DIR}/src/usb_device/descriptors.c")
set(SV_BSP_USB_NORMAL_CONFIG_DIR "${CMAKE_CURRENT_LIST_DIR}/src/usb_device/config/normal")
set(SV_BSP_USB_RECOVERY_CONFIG_DIR "${CMAKE_CURRENT_LIST_DIR}/src/usb_device/config/recovery")
set(SV_BSP_USB_INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/include")

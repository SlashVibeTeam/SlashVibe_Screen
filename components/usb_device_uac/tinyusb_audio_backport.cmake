include("${CMAKE_CURRENT_LIST_DIR}/../bsp/sv_tinyusb_patch.cmake")

sv_apply_tinyusb_patch(src/class/audio/audio_device.c tinyusb_audio_out_backport.c tinyusb_audio.patch)
if(CONFIG_IDF_TARGET_ESP32P4 AND CONFIG_TINYUSB_MODE_DMA)
    # https://github.com/hathach/tinyusb/blob/93aa62bce0f2708c9d0794b1947f50f9f1a0ac0d/src/portable/synopsys/dwc2/dcd_dwc2.c
    sv_apply_tinyusb_patch(src/portable/synopsys/dwc2/dcd_dwc2.c sv_dcd_dwc2.c tinyusb_periodic_dma.patch)
endif()

idf_component_register(SRCS sv_usb_hdlc.cc INCLUDE_DIRS include)
set(sv_hdlc_target ${COMPONENT_LIB})
include("${CMAKE_CURRENT_LIST_DIR}/pigweed.cmake")

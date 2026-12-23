# 共通のCDC＋MIDI構成。既定値はPico-CVへの正式割当ではない開発用ID。
option(PICO_CV_USB_LOCAL_TEST_IDS "Use unassigned-to-Pico-CV development VID/PID" ON)
if(PICO_CV_USB_LOCAL_TEST_IDS)
    set(pico_cv_usb_vid 0xCAFE)
    set(pico_cv_usb_pid 0x400B)
else()
    set(PICO_CV_USB_VID "" CACHE STRING "USB VID authorized for this build (0xNNNN)")
    set(PICO_CV_USB_PID "" CACHE STRING "USB PID authorized for this build (0xNNNN)")
    foreach(id PICO_CV_USB_VID PICO_CV_USB_PID)
        if(NOT "${${id}}" MATCHES "^0[xX][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f]$")
            message(FATAL_ERROR "${id} must be explicitly set as 0xNNNN")
        endif()
    endforeach()
    set(pico_cv_usb_vid "${PICO_CV_USB_VID}")
    set(pico_cv_usb_pid "${PICO_CV_USB_PID}")
endif()

set(PICO_CV_USB_DEVICE_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(pico_cv_add_usb_device target product_name)
    target_sources(${target} PRIVATE "${PICO_CV_USB_DEVICE_DIR}/usb_descriptors.c")
    target_include_directories(${target} PRIVATE "${PICO_CV_USB_DEVICE_DIR}")
    target_compile_definitions(${target} PRIVATE
        PICO_CV_USB_VID=${pico_cv_usb_vid}
        PICO_CV_USB_PID=${pico_cv_usb_pid}
        PICO_CV_USB_PRODUCT_NAME="${product_name}")
    target_link_libraries(${target} PRIVATE pico_unique_id tinyusb_device)
endfunction()

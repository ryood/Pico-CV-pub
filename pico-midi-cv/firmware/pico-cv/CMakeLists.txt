# Generated Cmake Pico project file

cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Initialise pico_sdk from installed location
# (note this can come from environment, CMake cache etc)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.2.0-a4)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico2 CACHE STRING "Board type")

# Pull in Raspberry Pi Pico SDK (must be before project)
include(pico_sdk_import.cmake)

project(pico-cv C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()
include(cmake/RhythmPatterns.cmake)

# Add executable. Default name is the project name, version 0.1

add_executable(pico-cv
        src/main.c
        src/arp.c
        src/rhythm.c
        src/midi_control.c
        src/midi_input.c
        src/ui.c
        src/ui_oled.c
        src/ui_hardware.c
        src/settings_store.c
        src/settings_flash.c
        src/preset_store.c
        src/preset_flash.c
        src/preset_playback.c
        src/glide.c
        src/glide_time_control.c
        src/glide_pot_adc.c
        src/mcp4922.c
        src/midi_parser.c
        src/usb_midi_packet.c
        src/note_manager.c
        src/note_output.c
        src/note_playback.c
        src/pitch_cv.c
)

pico_set_program_name(pico-cv "pico-cv")
pico_cv_use_rhythm_patterns(pico-cv)
pico_set_program_version(pico-cv "0.1")

# CDCはTinyUSBが提供する。演奏ターゲットからはブロッキングするstdioを使わない。
pico_enable_stdio_uart(pico-cv 0)
pico_enable_stdio_usb(pico-cv 0)

include(../usb-device/usb_device.cmake)
option(PICO_CV_CDC_DIAGNOSTICS "Enable non-blocking CDC MIDI counters" OFF)
if(PICO_CV_CDC_DIAGNOSTICS)
    target_compile_definitions(pico-cv PRIVATE PICO_CV_CDC_DIAGNOSTICS)
endif()

# Add the standard library to the build
target_link_libraries(pico-cv PRIVATE
        pico_stdlib
        hardware_spi
        hardware_uart
        hardware_adc
        hardware_flash
        hardware_i2c)
pico_cv_add_usb_device(pico-cv "Pico-CV")

# Add the standard include files to the build
target_include_directories(pico-cv PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/include
)

target_compile_options(pico-cv PRIVATE -Wall -Wextra -Werror)

set(preset_flash_guard "${CMAKE_CURRENT_LIST_DIR}/cmake/preset_flash_guard.ld")
target_link_options(pico-cv PRIVATE "LINKER:-T,${preset_flash_guard}")
set_property(TARGET pico-cv APPEND PROPERTY LINK_DEPENDS "${preset_flash_guard}")
# RP2350-E10の絶対ブロックは保存領域と別の専用セクタに置く。
set_property(TARGET pico-cv APPEND PROPERTY PICOTOOL_EXTRA_UF2_ARGS "--abs-block" "0x103FBF00")
pico_add_extra_outputs(pico-cv)

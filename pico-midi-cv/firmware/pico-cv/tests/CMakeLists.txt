cmake_minimum_required(VERSION 3.13)

project(pico_cv_host_tests C)
include(../cmake/RhythmPatterns.cmake)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(note_manager_test
    note_manager_test.c
    ../src/note_manager.c
)

add_executable(note_output_test
    note_output_test.c
    ../src/note_output.c
    ../src/note_playback.c
    ../src/note_manager.c
    ../src/glide.c
    ../src/pitch_cv.c
)

add_executable(glide_test
    glide_test.c
    ../src/note_output.c
    ../src/note_playback.c
    ../src/note_manager.c
    ../src/glide.c
    ../src/pitch_cv.c
)

add_executable(glide_time_control_test
    glide_time_control_test.c
    ../src/glide_time_control.c
    ../src/glide.c
    ../src/pitch_cv.c
)

add_executable(midi_control_test
    midi_control_test.c
    ../src/ui.c
    ../src/rhythm.c
    ../src/midi_control.c
    ../src/midi_parser.c
    ../src/note_output.c
    ../src/note_playback.c
    ../src/note_manager.c
    ../src/glide.c
    ../src/pitch_cv.c
)

add_executable(ui_test
    ui_test.c
    ../src/ui.c
    ../src/rhythm.c
    ../src/ui_oled.c
    ../src/midi_control.c
    ../src/glide.c
    ../src/pitch_cv.c
    ../src/note_output.c
    ../src/note_playback.c
    ../src/note_manager.c
)

add_executable(settings_store_test
    settings_store_test.c
    ../src/settings_store.c
    ../src/ui.c
    ../src/rhythm.c
    ../src/midi_control.c
    ../src/glide.c
    ../src/pitch_cv.c
    ../src/note_output.c
    ../src/note_playback.c
    ../src/note_manager.c
)

add_executable(preset_store_test
    preset_store_test.c
    ../src/settings_store.c
    ../src/preset_store.c
    ../src/preset_playback.c
    ../src/arp.c
    ../src/ui.c
    ../src/rhythm.c
    ../src/midi_control.c
    ../src/glide.c
    ../src/pitch_cv.c
    ../src/note_output.c
    ../src/note_playback.c
    ../src/note_manager.c
)

add_executable(usb_midi_packet_test
    usb_midi_packet_test.c
    ../src/usb_midi_packet.c
    ../src/midi_parser.c
)

add_executable(midi_input_test
    midi_input_test.c
    ../src/midi_input.c
    ../src/midi_control.c
    ../src/midi_parser.c
    ../src/glide.c
    ../src/pitch_cv.c
    ../src/note_output.c
    ../src/note_playback.c
    ../src/note_manager.c
)

add_executable(midi_loop_test
    midi_loop_test.c
    ../src/midi_input.c
    ../src/midi_control.c
    ../src/ui.c
    ../src/rhythm.c
    ../src/glide.c
    ../src/pitch_cv.c
    ../src/note_output.c
    ../src/note_playback.c
    ../src/note_manager.c
)

add_executable(note_output_standalone_test
    note_output_standalone_test.c
    ../src/note_output.c
    ../src/glide.c
    ../src/pitch_cv.c
)

add_executable(arp_test
    arp_test.c
    ../src/glide_time_control.c
    ../src/arp.c
    ../src/note_manager.c
    ../src/note_playback.c
    ../src/note_output.c
    ../src/glide.c
    ../src/pitch_cv.c
    ../src/midi_control.c
    ../src/midi_input.c
    ../src/ui.c
    ../src/rhythm.c
)

foreach(test_target arp_test midi_loop_test midi_control_test ui_test settings_store_test preset_store_test)
    pico_cv_use_rhythm_patterns(${test_target})
endforeach()

foreach(test_target arp_test note_output_standalone_test midi_loop_test midi_input_test usb_midi_packet_test note_manager_test note_output_test glide_test glide_time_control_test midi_control_test ui_test settings_store_test preset_store_test)
    target_include_directories(${test_target} PRIVATE ../include)
    if(MSVC)
        # テスト本体の前にCRTを非対話モードへ設定する。assertと終了コードは維持する。
        set_source_files_properties(${test_target}.c PROPERTIES
            COMPILE_DEFINITIONS "main=pico_cv_test_main")
        target_sources(${test_target} PRIVATE msvc_test_main.c)
        target_compile_options(${test_target} PRIVATE /utf-8 /W4 /WX /UNDEBUG)
    else()
        target_compile_options(${test_target} PRIVATE
            -Wall -Wextra -Wpedantic -Werror -UNDEBUG
        )
    endif()
endforeach()

enable_testing()
add_test(NAME arp_test COMMAND arp_test)
add_test(NAME note_output_standalone_test COMMAND note_output_standalone_test)
add_test(NAME midi_input_test COMMAND midi_input_test)
add_test(NAME usb_midi_packet_test COMMAND usb_midi_packet_test)
add_test(NAME note_manager_test COMMAND note_manager_test)
add_test(NAME note_output_test COMMAND note_output_test)
add_test(NAME glide_test COMMAND glide_test)

add_test(NAME glide_time_control_test COMMAND glide_time_control_test)
add_test(NAME midi_control_test COMMAND midi_control_test)
add_test(NAME ui_test COMMAND ui_test)
add_test(NAME settings_store_test COMMAND settings_store_test)
add_test(NAME preset_store_test COMMAND preset_store_test)
add_test(NAME midi_loop_test COMMAND midi_loop_test)
add_test(NAME rhythm_generator_test
    COMMAND "${CMAKE_COMMAND}" "-DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/rhythm-generator-test"
        "-DMODULE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/../cmake"
        "-DGENERATOR=${CMAKE_GENERATOR}" -P "${CMAKE_CURRENT_SOURCE_DIR}/rhythm_generator_test.cmake")

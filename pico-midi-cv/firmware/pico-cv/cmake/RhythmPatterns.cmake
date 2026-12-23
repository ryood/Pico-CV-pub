# Firmwareとホストテストで共通のリズム定義を生成する。
set(rhythm_definition "${CMAKE_CURRENT_LIST_DIR}/../rhythm_patterns.txt")
set(rhythm_generator "${CMAKE_CURRENT_LIST_DIR}/GenerateRhythmPatterns.cmake")
set(rhythm_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/rhythm-generated")
set(rhythm_count_header "${rhythm_generated_dir}/rhythm_count.h")
set(rhythm_data_header "${rhythm_generated_dir}/rhythm_data.inc")

add_custom_command(
    OUTPUT "${rhythm_count_header}" "${rhythm_data_header}"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${rhythm_definition}"
            "-DOUTPUT_DIR=${rhythm_generated_dir}" -P "${rhythm_generator}"
    DEPENDS "${rhythm_definition}" "${rhythm_generator}"
    VERBATIM
)
add_custom_target(rhythm_patterns_generate
    DEPENDS "${rhythm_count_header}" "${rhythm_data_header}")

function(pico_cv_use_rhythm_patterns target)
    add_dependencies(${target} rhythm_patterns_generate)
    target_include_directories(${target} PRIVATE "${rhythm_generated_dir}")
endfunction()

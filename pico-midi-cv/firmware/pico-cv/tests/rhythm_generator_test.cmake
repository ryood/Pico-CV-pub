# ユーザー定義の検証と、ビルド規則による自動再生成を確認する。
cmake_minimum_required(VERSION 3.13)

set(source "${TEST_DIR}/source")
set(build "${TEST_DIR}/build")
set(definition "${source}/rhythm_patterns.txt")
set(generated "${build}/rhythm-generated")
file(MAKE_DIRECTORY "${source}/cmake")
file(COPY "${MODULE_DIR}/RhythmPatterns.cmake"
          "${MODULE_DIR}/GenerateRhythmPatterns.cmake" DESTINATION "${source}/cmake")
file(WRITE "${source}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.13)
project(rhythm_generator_probe NONE)
include(cmake/RhythmPatterns.cmake)
]=])

function(run_expected expected)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result
        OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    # CMakeのメッセージは長いパスの後で改行されることがある。
    string(REGEX REPLACE "[ \t\r\n]+" " " diagnostic "${output}\n${errors}")
    if(expected STREQUAL "")
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "Unexpected failure:\n${output}\n${errors}")
        endif()
    elseif(result EQUAL 0 OR NOT diagnostic MATCHES "${expected}")
        message(FATAL_ERROR "Expected failure matching '${expected}':\n${output}\n${errors}")
    endif()
endfunction()

set(build_command "${CMAKE_COMMAND}" --build "${build}" --config Debug
    --target rhythm_patterns_generate)
file(WRITE "${definition}" "# [ ; comment\r\n\r\nSTRAIGHT: N N\r\n")
run_expected("" "${CMAKE_COMMAND}" -S "${source}" -B "${build}" -G "${GENERATOR}")
run_expected("" ${build_command})

execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 1)
file(APPEND "${definition}" "COPY ONE: N\tN\nMY ACID: T X R S A")
run_expected("" ${build_command})
file(READ "${generated}/rhythm_count.h" count)
file(READ "${generated}/rhythm_data.inc" data)
if(NOT count MATCHES "RHYTHM_COUNT 3" OR
   NOT data MATCHES "COPY ONE.*steps_1, 2, 0" OR
   NOT data MATCHES "MY ACID.*steps_2, 5, attributes_2" OR
   NOT data MATCHES "RHYTHM_ATTR_SLIDE [|] RHYTHM_ATTR_ACCENT")
    message(FATAL_ERROR "Unexpected regenerated data:\n${count}\n${data}")
endif()

execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 1)
file(APPEND "${definition}" "\nBAD: Q\n")
run_expected("rhythm_patterns.txt:6: 'BAD': invalid step" ${build_command})
run_expected("rhythm_patterns.txt:6: 'BAD': invalid step" ${build_command})

function(check_invalid content reason)
    file(WRITE "${definition}" "# Header\n\n${content}")
    run_expected("${reason}" "${CMAKE_COMMAND}" "-DINPUT=${definition}"
        "-DOUTPUT_DIR=${generated}" -P "${MODULE_DIR}/GenerateRhythmPatterns.cmake")
endfunction()

check_invalid("A: N\nA: R" "rhythm_patterns.txt:4: 'A': duplicate")
check_invalid("EMPTY: \t" "rhythm_patterns.txt:3: 'EMPTY': empty")
check_invalid("MISSING N" "rhythm_patterns.txt:3: expected NAME")
check_invalid("LONG NAME: N" "rhythm_patterns.txt:3: 'LONG NAME': use 1-8")
check_invalid("Name: N" "rhythm_patterns.txt:3: 'Name': use 1-8")
check_invalid("" "no rhythm patterns defined")
string(REPEAT T 255 ties)
check_invalid("LONG: N${ties}" "maximum 255 steps")

file(WRITE "${definition}" "SILENT: RRR\nTIES: TT\nMAX: ${ties}\n")
foreach(index RANGE 4 255)
    file(APPEND "${definition}" "PAT ${index}: N\n")
endforeach()
execute_process(COMMAND "${CMAKE_COMMAND}" "-DINPUT=${definition}"
    "-DOUTPUT_DIR=${generated}" -P "${MODULE_DIR}/GenerateRhythmPatterns.cmake"
    RESULT_VARIABLE result ERROR_VARIABLE warnings)
string(REGEX REPLACE "[ \t\r\n]+" " " warnings "${warnings}")
file(READ "${generated}/rhythm_count.h" count)
file(READ "${generated}/rhythm_data.inc" data)
if(NOT result EQUAL 0 OR NOT warnings MATCHES "'SILENT': no NOTE" OR
   NOT warnings MATCHES "'TIES': no NOTE" OR NOT count MATCHES "RHYTHM_COUNT 255" OR
   NOT data MATCHES "MAX.*steps_2, 255, 0")
    message(FATAL_ERROR "255-entry/step catalog or warning check failed:\n${warnings}")
endif()
file(APPEND "${definition}" "EXCESS: N\n")
run_expected("maximum 255 patterns" "${CMAKE_COMMAND}" "-DINPUT=${definition}"
    "-DOUTPUT_DIR=${generated}" -P "${MODULE_DIR}/GenerateRhythmPatterns.cmake")

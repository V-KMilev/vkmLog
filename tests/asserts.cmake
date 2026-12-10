# VKM_LOG_ASSERTS reaches every file that links the library: a consumer's project, fixture/consumer/, configured with the switch on and then off, builds a program of its own in a Release build, which holds that its asserts run with the switch on and not off, and whose guard, run, stops with it on and logs an error and goes on with it off (cmake -P, -DSOURCE_DIR=<the library's root> -DOUT=<a folder to build in> -DGENERATOR=<the build's> -DMAKE_PROGRAM=<its build tool> -DCXX=<its compiler> -DTOOLCHAIN=<its toolchain file, if it is a cross build> -DEMULATOR=<what runs its programs, if it is a cross build> -DSUFFIX=<a program's file suffix> -DBREAKS=<whether a stop is a breakpoint, as on Windows>).

# Run with -P, which sets no policies.
cmake_minimum_required(VERSION 3.28)

set(_tools "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}" "-DCMAKE_CXX_COMPILER=${CXX}")
if(TOOLCHAIN)
    list(APPEND _tools "-DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN}")
endif()

foreach(_switch ON OFF)
    set(_expected 1)
    if(_switch STREQUAL OFF)
        set(_expected 0)
    endif()
    set(_build "${OUT}/${_switch}")
    file(REMOVE_RECURSE "${_build}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${SOURCE_DIR}/tests/fixture/consumer" -B "${_build}" -G "${GENERATOR}" ${_tools}
            -DCMAKE_BUILD_TYPE=Release "-DVKM_LOG_DIR=${SOURCE_DIR}" -DVKM_LOG_ASSERTS=${_switch}
            -DVKM_LOG_TEST_EXPECTED=${_expected}
        RESULT_VARIABLE _status
        OUTPUT_VARIABLE _output
        ERROR_VARIABLE  _output
    )
    if(NOT _status EQUAL 0)
        message(FATAL_ERROR "The consumer with VKM_LOG_ASSERTS ${_switch} does not configure:\n${_output}")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${_build}" --config Release --target vkm_log_consumer
        RESULT_VARIABLE _status
        OUTPUT_VARIABLE _output
        ERROR_VARIABLE  _output
    )
    if(NOT _status EQUAL 0)
        message(FATAL_ERROR "With VKM_LOG_ASSERTS ${_switch}, the consumer's file does not see it so:\n${_output}")
    endif()
    # A breakpoint may wait for a debugger, so where a stop is one its run is left to the Linux builds.
    if(_switch STREQUAL ON AND BREAKS)
        continue()
    endif()
    execute_process(
        COMMAND ${EMULATOR} "${_build}/vkm_log_consumer${SUFFIX}"
        RESULT_VARIABLE _status
        OUTPUT_VARIABLE _output
        ERROR_VARIABLE  _output
    )
    if(_switch STREQUAL ON AND (_status EQUAL 0 OR NOT _output MATCHES "\\[FATAL\\] VKM ASSERT Failed!"))
        message(FATAL_ERROR "With VKM_LOG_ASSERTS ON, the consumer's guard did not stop as an assert (${_status}):\n${_output}")
    endif()
    if(_switch STREQUAL OFF AND (NOT _status EQUAL 0 OR NOT _output MATCHES "\\[ERROR\\] VKM ASSERT Failed!"))
        message(FATAL_ERROR "With VKM_LOG_ASSERTS OFF, the consumer's guard did not log an error and yield false (${_status}):\n${_output}")
    endif()
endforeach()
file(REMOVE_RECURSE "${OUT}")

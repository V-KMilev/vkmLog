if(NOT TARGET vkm_test)
    message(FATAL_ERROR
        "vkm_log's suite requires the target 'vkm_test', which the consuming project must add before "
        "add_subdirectory(vkmLog) with VKM_LOG_BUILD_TESTS on; see README.md."
    )
endif()

# What the suite builds: beside the library, where Windows looks for the DLL a program needs, and with the library's warnings.
function(vkm_log_test_target target)
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:${PROJECT_NAME}>
        LIBRARY_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:${PROJECT_NAME}>
    )
    target_compile_options(${target} PRIVATE ${_vkm_log_warnings})
endfunction()

file(GLOB _vkm_log_test_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)
add_executable(vkm_log_tests ${_vkm_log_test_sources})
target_link_libraries(vkm_log_tests PRIVATE
    ${PROJECT_NAME}
    vkm_test
)
target_compile_definitions(vkm_log_tests PRIVATE VKM_TEST_SUITE="vkm_log")
vkm_log_test_target(vkm_log_tests)

# Every test the binary lists becomes a ctest when ctest runs: a test added is a test run, with no list to keep.
vkm_discover_tests(vkm_log_tests vkm_log)

# A CTest beside the suite's own: labeled as they are, skipped where it returns 77 as they are, and ended if it hangs.
function(vkm_log_add_test name)
    add_test(NAME "${name}" COMMAND ${ARGN})
    set_tests_properties("${name}" PROPERTIES LABELS vkm_log SKIP_RETURN_CODE 77 TIMEOUT 60)
endfunction()

# The library as a consumer builds it.
vkm_test_includes("vkm_log: every include is its own or the standard library's, the system's in logger.cpp alone, and no public header includes a private one" ${PROJECT_NAME}
    ALLOW
        "pthread.h|sched.h|signal.h|windows.h|corecrt_startup.h in logger.cpp"
)
# The consumer is configured with the compiler the build found, and with the build's toolchain only where it crosses, as there the toolchain alone names the target: a native build's, read again, would look for the compiler with what only that build knows.
set(_vkm_log_cross_toolchain "")
if(CMAKE_CROSSCOMPILING)
    set(_vkm_log_cross_toolchain ${CMAKE_TOOLCHAIN_FILE})
endif()
vkm_log_add_test("vkm_log: VKM_LOG_ASSERTS reaches every file that links the library: on, a consumer's asserts run in a Release build and its guard stops, and off they do not and its guard logs and goes on"
    ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/asserts "-DGENERATOR=${CMAKE_GENERATOR}"
        -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM} -DCXX=${CMAKE_CXX_COMPILER} -DTOOLCHAIN=${_vkm_log_cross_toolchain}
        -DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR} -DSUFFIX=${CMAKE_EXECUTABLE_SUFFIX} -DBREAKS=${WIN32} -P ${CMAKE_CURRENT_SOURCE_DIR}/asserts.cmake
)
vkm_log_add_test("vkm_log: a log, assert or guard call that does not fit its format, an assert or guard with no reason, or a category spelled like a level does not compile"
    ${CMAKE_COMMAND} -DCXX=${CMAKE_CXX_COMPILER} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/fixture/formats.cpp -P ${CMAKE_CURRENT_SOURCE_DIR}/format.cmake
)

vkm_log_add_test("vkm_log: a refused guard yields a constant false: optimised under NDEBUG, GCC sees no read past a struct on the path the guard skips"
    ${CMAKE_CXX_COMPILER} -std=c++17 -O3 -DNDEBUG -Wall -Wextra -Werror -I ${PROJECT_SOURCE_DIR}
        -c ${CMAKE_CURRENT_SOURCE_DIR}/fixture/guarded.cpp -o ${CMAKE_CURRENT_BINARY_DIR}/guarded.o
)

# A program of its own: how one ends is Windows' own, and there the suite has no child process to end.
add_executable(vkm_log_ends fixture/ends.cpp)
target_link_libraries(vkm_log_ends PRIVATE ${PROJECT_NAME})
vkm_log_test_target(vkm_log_ends)
vkm_log_add_test("vkm_log: a program's end writes every line it logged, and a static's destructor's after them"
    ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:vkm_log_ends> -DLOG=${CMAKE_CURRENT_BINARY_DIR}/ends.log
        -DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR} -P ${CMAKE_CURRENT_SOURCE_DIR}/ends.cmake
)

# A program of its own: it replaces operator new and how a thread starts, which the suite's own replacements and threads would meet.
add_executable(vkm_log_throws fixture/throws.cpp)
target_link_libraries(vkm_log_throws PRIVATE
    ${PROJECT_NAME}
    ${CMAKE_DL_LIBS}
)
vkm_log_test_target(vkm_log_throws)
vkm_log_add_test("vkm_log: a close that throws while it holds the writer lets go of it, so the next close does not wait for good"
    vkm_log_throws
)

# A program that does not link the log and libraries that do, which it loads: how the log's thread goes when its library does, and when the program is ended at once, is each platform's own.
add_library(vkm_log_guest MODULE fixture/guest.cpp)
target_link_libraries(vkm_log_guest PRIVATE ${PROJECT_NAME})
add_library(vkm_log_second MODULE fixture/second.cpp)
target_link_libraries(vkm_log_second PRIVATE ${PROJECT_NAME})
add_executable(vkm_log_host fixture/host.cpp)
target_link_libraries(vkm_log_host PRIVATE
    ${CMAKE_DL_LIBS}
    Threads::Threads
)
vkm_log_test_target(vkm_log_guest)
vkm_log_test_target(vkm_log_second)
vkm_log_test_target(vkm_log_host)
vkm_log_add_test("vkm_log: a program that unloads the library that logged keeps the log's library loaded, where its writer runs, and ends well"
    vkm_log_host $<TARGET_FILE:vkm_log_guest> ${CMAKE_CURRENT_BINARY_DIR}/unload.log unload $<TARGET_FILE_NAME:${PROJECT_NAME}>
)
vkm_log_add_test("vkm_log: a program ended at once ends, on Windows though a library's destructor then logs an error"
    vkm_log_host $<TARGET_FILE:vkm_log_guest> ${CMAKE_CURRENT_BINARY_DIR}/quick.log quick
)
vkm_log_add_test("vkm_log: a library that opens the log and logs an error as it is loaded does not hold its program"
    vkm_log_host $<TARGET_FILE:vkm_log_guest> ${CMAKE_CURRENT_BINARY_DIR}/early.log early
)
vkm_log_add_test("vkm_log: a library that logs as it is loaded, while another thread closes the file, does not hold its program"
    vkm_log_host $<TARGET_FILE:vkm_log_guest> ${CMAKE_CURRENT_BINARY_DIR}/late.log late
        $<TARGET_FILE:vkm_log_second>
)

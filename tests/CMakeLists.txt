if(NOT TARGET vkm_test)
    message(FATAL_ERROR
        "vkm_log's suite requires the target 'vkm_test', which the consuming project must add before "
        "add_subdirectory(vkmLog) with VKM_LOG_BUILD_TESTS on; see README.md."
    )
endif()

# Windows looks for a program's DLLs beside it.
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

vkm_discover_tests(vkm_log_tests vkm_log)

# Adds a CTest with the library's label. It is skipped when it returns 77.
function(vkm_log_add_test name)
    add_test(NAME "${name}" COMMAND ${ARGN})
    set_tests_properties("${name}" PROPERTIES LABELS vkm_log SKIP_RETURN_CODE 77)
endfunction()

# These check the library as a consumer builds it.
vkm_test_includes("vkm_log: every file includes only headers that it is allowed to" ${PROJECT_NAME}
    ALLOW
        "pthread.h|sched.h|signal.h|windows.h|corecrt_startup.h in logger.cpp"
)
# A cross build's toolchain file alone names the target. A native build's is not passed on, because it looks for the compiler with values that only that build knows.
set(_vkm_log_cross_toolchain "")
if(CMAKE_CROSSCOMPILING)
    set(_vkm_log_cross_toolchain ${CMAKE_TOOLCHAIN_FILE})
endif()
vkm_log_add_test("vkm_log: VKM_LOG_ASSERTS turns asserts on or off in every file that links the library"
    ${CMAKE_COMMAND} -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/asserts "-DGENERATOR=${CMAKE_GENERATOR}"
        -DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM} -DCXX=${CMAKE_CXX_COMPILER} -DTOOLCHAIN=${_vkm_log_cross_toolchain}
        -DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR} -DSUFFIX=${CMAKE_EXECUTABLE_SUFFIX} -DBREAKS=${WIN32} -P ${CMAKE_CURRENT_SOURCE_DIR}/asserts.cmake
)
vkm_log_add_test("vkm_log: a wrong log call, assert or guard does not compile"
    ${CMAKE_COMMAND} -DCXX=${CMAKE_CXX_COMPILER} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/fixture/formats.cpp -P ${CMAKE_CURRENT_SOURCE_DIR}/format.cmake
)

vkm_log_add_test("vkm_log: the compiler can see that a refused guard skips the code behind it"
    ${CMAKE_CXX_COMPILER} -std=c++17 -O3 -DNDEBUG -Wall -Wextra -Werror -I ${PROJECT_SOURCE_DIR}
        -c ${CMAKE_CURRENT_SOURCE_DIR}/fixture/guarded.cpp -o ${CMAKE_CURRENT_BINARY_DIR}/guarded.o
)

# A program of its own, because on Windows the suite has no child process to end.
add_executable(vkm_log_ends fixture/ends.cpp)
target_link_libraries(vkm_log_ends PRIVATE ${PROJECT_NAME})
vkm_log_test_target(vkm_log_ends)
vkm_log_add_test("vkm_log: every line reaches the file when the program ends, even one from a static's destructor"
    ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:vkm_log_ends> -DLOG=${CMAKE_CURRENT_BINARY_DIR}/ends.log
        -DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR} -P ${CMAKE_CURRENT_SOURCE_DIR}/ends.cmake
)

# A program of its own, because it replaces operator new and the way a thread starts.
add_executable(vkm_log_throws fixture/throws.cpp)
target_link_libraries(vkm_log_throws PRIVATE
    ${PROJECT_NAME}
    ${CMAKE_DL_LIBS}
)
# For vkm_test/sanitizer.h alone. It does not link vkm_test, which has an operator new of its own.
target_include_directories(vkm_log_throws PRIVATE $<TARGET_PROPERTY:vkm_test,INTERFACE_INCLUDE_DIRECTORIES>)
vkm_log_test_target(vkm_log_throws)
vkm_log_add_test("vkm_log: a close that throws does not make the next close wait forever"
    vkm_log_throws
)

# This program does not link the log, but loads libraries that do.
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
vkm_log_add_test("vkm_log: the log's library stays loaded when the library that used it is unloaded"
    vkm_log_host $<TARGET_FILE:vkm_log_guest> ${CMAKE_CURRENT_BINARY_DIR}/unload.log unload $<TARGET_FILE_NAME:${PROJECT_NAME}>
)
vkm_log_add_test("vkm_log: a program that logged can end at once by quick_exit"
    vkm_log_host $<TARGET_FILE:vkm_log_guest> ${CMAKE_CURRENT_BINARY_DIR}/quick.log quick
)
vkm_log_add_test("vkm_log: a library can open the log and log an error while it is being loaded"
    vkm_log_host $<TARGET_FILE:vkm_log_guest> ${CMAKE_CURRENT_BINARY_DIR}/early.log early
)
vkm_log_add_test("vkm_log: a library can log while it is being loaded and another thread closes the file"
    vkm_log_host $<TARGET_FILE:vkm_log_guest> ${CMAKE_CURRENT_BINARY_DIR}/late.log late
        $<TARGET_FILE:vkm_log_second>
)

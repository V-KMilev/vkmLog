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
vkm_log_add_test("vkm_log: a log call that does not fit its format, or a category spelled like a level, does not compile"
    ${CMAKE_COMMAND} -DCXX=${CMAKE_CXX_COMPILER} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/fixture/formats.cpp -P ${CMAKE_CURRENT_SOURCE_DIR}/format.cmake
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

# A project that adds the library as a consumer does. Windows looks for a program's DLLs beside it.
cmake_minimum_required(VERSION 3.28)
project(vkm_log_consumer LANGUAGES CXX)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
add_subdirectory(${VKM_LOG_DIR} vkm_log)

add_executable(vkm_log_consumer asserts.cpp)
target_link_libraries(vkm_log_consumer PRIVATE vkm_log)
target_compile_definitions(vkm_log_consumer PRIVATE VKM_LOG_TEST_EXPECTED=${VKM_LOG_TEST_EXPECTED})

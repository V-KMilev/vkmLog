cmake_minimum_required(VERSION 3.28.0)

project(vkm_log VERSION 0.0.6 LANGUAGES CXX)

# Not an MSVC-style driver either: clang-cl is Clang, but reads -Wall as every warning there is.
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$" OR NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
    message(FATAL_ERROR
        "vkm_log builds with GCC or Clang through a GNU-style driver, not ${CMAKE_CXX_COMPILER} "
        "(${CMAKE_CXX_COMPILER_ID}): set CMAKE_CXX_COMPILER to g++ or clang++; see README.md."
    )
endif()

message("[VKM_LOG] Building vkm_log v${PROJECT_VERSION}")

file(GLOB_RECURSE _vkm_log_sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/vkm_log/*.cpp)

add_library(${PROJECT_NAME} SHARED ${_vkm_log_sources})

# The repository's root, above vkm_log/, so an include names the library: "vkm_log/logger.h". Split so it resolves against this tree during development and against <prefix>/include in an installed SDK.
target_include_directories(${PROJECT_NAME} PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:include>
)

target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_17)

# One switch for every VKM_ASSERT: on, the target carries it to each file that links the library, whose asserts then run whatever the build type; off, each file's NDEBUG decides.
option(VKM_LOG_ASSERTS "Keep VKM_ASSERT on in every file that links vkm_log, whatever the build type" OFF)
if(VKM_LOG_ASSERTS)
    target_compile_definitions(${PROJECT_NAME} PUBLIC VKM_LOG_ASSERTS)
endif()

# The log's writer is a thread, which runs the library's code to the process's end: on Linux the library is never unloaded, as on Windows it pins itself.
find_package(Threads REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE Threads::Threads)
if(NOT WIN32)
    target_link_options(${PROJECT_NAME} PRIVATE LINKER:-z,nodelete)
endif()

# Its warning set. Clang reads the doc blocks: a @param naming no parameter is an error.
set(_vkm_log_warnings
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wformat=2
    -Wnon-virtual-dtor
    -Woverloaded-virtual
)
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    list(APPEND _vkm_log_warnings -Werror=documentation)
endif()
target_compile_options(${PROJECT_NAME} PRIVATE ${_vkm_log_warnings})

# The suite (tests/), on vkmTest: ci/ asks for it, as a consumer may.
option(VKM_LOG_BUILD_TESTS "Build the vkm_log test suite" OFF)
if(VKM_LOG_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

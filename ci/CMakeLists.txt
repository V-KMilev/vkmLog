# vkm_log built alone, as CI builds it (.github/workflows/ci.yml): a consumer that adds vkmTest, which the suite runs on, then the library with its suite.
#
#   cmake -S ci -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build
#   ctest --test-dir build --output-on-failure
cmake_minimum_required(VERSION 3.28)
project(vkm_log_ci LANGUAGES CXX)
# Standard C++17 for everything it adds, the standard the README states and the engine builds in; not GNU's dialect, which CMake asks for by default: an extension the library leaned on would fail here first.
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(vkmTest
    GIT_REPOSITORY https://github.com/V-KMilev/vkmTest.git
    GIT_TAG        cf76658ea27d3cd85d32411721e3487b35807ec0 # v1.0.0
)
FetchContent_MakeAvailable(vkmTest)

enable_testing()
set(VKM_LOG_ASSERTS ON CACHE BOOL "Every VKM_ASSERT on, unless a run asks for a build without them")
set(VKM_LOG_BUILD_TESTS ON)
add_subdirectory(.. vkm_log)

# A warning in the library or its suite fails the build, as CONTRIBUTING.md asks; one in what it fetches does not.
foreach(_dir .. ../tests)
    get_property(_targets DIRECTORY ${_dir} PROPERTY BUILDSYSTEM_TARGETS)
    set_property(TARGET ${_targets} PROPERTY COMPILE_WARNING_AS_ERROR ON)
endforeach()

// asserts.cmake compiles this in a Release build, where VKM_LOG_ASSERTS alone decides whether the asserts run.

#include "vkm_log/assert.h"

#ifndef NDEBUG
    #error "a Release build defines NDEBUG, which this file needs to see the switch alone"
#endif

static_assert(
    Vkm::Log::ASSERTS == (VKM_LOG_TEST_EXPECTED != 0),
    "VKM_LOG_ASSERTS reaches this file as the switch was set"
);

// With the switch on, the guard stops the program. With it off, the program returns 0.
int main() {
    return VKM_GUARD(false, "the consumer's guard") ? 1 : 0;
}

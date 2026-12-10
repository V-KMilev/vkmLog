// Compiled by asserts.cmake as a consumer's program in a Release build, which defines NDEBUG: whether its asserts run is the switch's alone.

#include "vkm_log/assert.h"

#ifndef NDEBUG
    #error "a Release build defines NDEBUG, which this file needs to see the switch alone"
#endif

static_assert(
    Vkm::Log::ASSERTS == (VKM_LOG_TEST_EXPECTED != 0),
    "VKM_LOG_ASSERTS reaches this file as the switch was set"
);

// With the switch on, the guard stops; off, it logs at Error and yields false, and the program answers 0.
int main() {
    return VKM_GUARD(false, "the consumer's guard") ? 1 : 0;
}

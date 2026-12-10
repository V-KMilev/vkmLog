// VKM_ASSERT and VKM_GUARD as a build that defines NDEBUG and turns VKM_LOG_ASSERTS on sees them, whatever this suite's build defines.
#ifndef NDEBUG
    #define NDEBUG
#endif
#ifndef VKM_LOG_ASSERTS
    #define VKM_LOG_ASSERTS
#endif

#include "vkm_log/assert.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

TEST("with VKM_LOG_ASSERTS on, a VKM_ASSERT runs under NDEBUG too: a false one stops, and ASSERTS says so") {
    CHECK(Vkm::Log::ASSERTS);
    int evaluated = 0;
    VKM_ASSERT(++evaluated > 0, "runs %d", evaluated);
    CHECK(evaluated == 1);
    CHECK(Vkm::Test::inChild([] { VKM_ASSERT(false, "stops"); }) == Vkm::Test::Ended::Stopped);
}

TEST("with VKM_LOG_ASSERTS on, a VKM_GUARD under NDEBUG is VKM_ASSERT: a false one stops, and a true one yields true, its condition evaluated once") {
    int evaluated = 0;
    CHECK(VKM_GUARD(++evaluated > 0, "holds %d", evaluated));
    CHECK(evaluated == 1);
    CHECK(Vkm::Test::inChild([] {
        if (!VKM_GUARD(false, "stops")) return;
    }) == Vkm::Test::Ended::Stopped);
}

// Tests VKM_ASSERT and VKM_GUARD with NDEBUG defined and VKM_LOG_ASSERTS on, whatever this suite's own build defines.
#ifndef NDEBUG
    #define NDEBUG
#endif
#ifndef VKM_LOG_ASSERTS
    #define VKM_LOG_ASSERTS
#endif

#include "vkm_log/assert.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

TEST("with VKM_LOG_ASSERTS on, a false VKM_ASSERT stops the program in a release build too") {
    CHECK(Vkm::Log::ASSERTS);
    int evaluated = 0;
    VKM_ASSERT(++evaluated > 0, "runs %d", evaluated);
    CHECK(evaluated == 1);
    CHECK(Vkm::Test::inChild([] { VKM_ASSERT(false, "stops"); }) == Vkm::Test::Ended::Stopped);
}

TEST("with VKM_LOG_ASSERTS on, a false VKM_GUARD stops the program in a release build too") {
    int evaluated = 0;
    CHECK(VKM_GUARD(++evaluated > 0, "holds %d", evaluated));
    CHECK(evaluated == 1);
    CHECK(Vkm::Test::inChild([] {
        if (!VKM_GUARD(false, "stops")) return;
    }) == Vkm::Test::Ended::Stopped);
}

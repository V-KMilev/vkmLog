// format.cmake compiles this, and nothing links it. As it is written, every call fits its format. Each VKM_TEST_MISFIT_* makes one call wrong.
// VKM_TEST_LOG_ONLY and VKM_TEST_ASSERT_ONLY leave one call, for the test of a file's category.

#include "vkm_log/assert.h"
#include "vkm_log/logger.h"

void logs(int count, const char* name) {
#if defined(VKM_TEST_MISFIT_LOG)
    LOG_INFO("%d of %s", name, count);
#elif defined(VKM_TEST_MISFIT_ASSERT)
    VKM_ASSERT(count > 0, "%s", count);
#elif defined(VKM_TEST_MISFIT_GUARD)
    if (!VKM_GUARD(count > 0, "%s", count)) return;
#elif defined(VKM_TEST_MISFIT_ASSERT_BARE)
    VKM_ASSERT(count > 0);
#elif defined(VKM_TEST_MISFIT_GUARD_BARE)
    if (!VKM_GUARD(count > 0)) return;
#elif defined(VKM_TEST_MISFIT_CATEGORY)
    LOG_WARNING_C("Debug", "%d", count);
#elif defined(VKM_TEST_LOG_ONLY)
    LOG_INFO("%d of %s", count, name);
#elif defined(VKM_TEST_ASSERT_ONLY)
    VKM_ASSERT(count > 0, "%s", name);
#else
    LOG_INFO("%d of %s", count, name);
    LOG_INFO("%zu of %lld", sizeof(name), static_cast<long long>(count));
    LOG_INFO("no arguments");
    LOG_INFO_C("NET", "%d", count);
    VKM_ASSERT(count > 0, "%s", name);
    VKM_ASSERT(count > 0, "a reason alone");
    if (!VKM_GUARD(count > 0, "%s", name)) return;
#endif
}

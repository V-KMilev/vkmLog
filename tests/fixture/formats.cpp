// Compiled, never linked, by format.cmake: as written, calls that fit their formats, %zu and %lld among them; with VKM_TEST_MISFIT_LOG, VKM_TEST_MISFIT_ASSERT or VKM_TEST_MISFIT_GUARD, one call whose arguments do not fit its format; with VKM_TEST_MISFIT_ASSERT_BARE or VKM_TEST_MISFIT_GUARD_BARE, an assert or a guard that gives no reason; with VKM_TEST_MISFIT_CATEGORY, a category spelled like a level; with VKM_TEST_LOG_ONLY or VKM_TEST_ASSERT_ONLY, a log call or an assert alone, for a file's category.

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

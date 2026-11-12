// Compiled, never linked, by format.cmake: as written, calls that fit their formats, %zu and %lld among them; with VKM_TEST_MISFIT_LOG, one call whose arguments do not fit its format; with VKM_TEST_MISFIT_CATEGORY, a category spelled like a level; with VKM_TEST_LOG_ONLY, a log call alone, for a file's category.

#include "vkm_log/logger.h"

void logs(int count, const char* name) {
#if defined(VKM_TEST_MISFIT_LOG)
    LOG_INFO("%d of %s", name, count);
#elif defined(VKM_TEST_MISFIT_CATEGORY)
    LOG_WARNING_C("Debug", "%d", count);
#elif defined(VKM_TEST_LOG_ONLY)
    LOG_INFO("%d of %s", count, name);
#else
    LOG_INFO("%d of %s", count, name);
    LOG_INFO("%zu of %lld", sizeof(name), static_cast<long long>(count));
    LOG_INFO("no arguments");
    LOG_INFO_C("NET", "%d", count);
#endif
}

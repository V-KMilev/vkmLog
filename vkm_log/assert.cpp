#include "vkm_log/assert.h"

#include <cstdarg>
#include <cstdlib>
#include <string>
#include <string_view>

#include "vkm_log/detail/format.h"

namespace Vkm::Log {

void stopProgram() {
#ifdef _WIN32
    __debugbreak();
#else
    std::abort();
#endif
}

namespace {

VKM_LOG_PRINTF(7, 0) void sayFailed(
    Level level,
    const char* suffix,
    const char* category,
    const char* condition,
    const char* file,
    int line,
    const char* format,
    va_list args
) {
    char space[MESSAGE_SPACE];
    std::string longer;
    const std::string_view reason = formatted(format, args, space, longer);

    write(
        level,
        suffix,
        category,
        "VKM ASSERT Failed!\t[%s:%d] Expected: '%s', Info: %.*s",
        file,
        line,
        condition,
        static_cast<int>(reason.size()),
        reason.data()
    );
}

} // namespace

void assertFail(
    const char* suffix,
    const char* category,
    const char* condition,
    const char* file,
    int line,
    const char* format,
    ...
) {
    va_list args;
    va_start(args, format);
    sayFailed(Level::Fatal, suffix, category, condition, file, line, format, args);
    va_end(args);
    stopProgram();
}

void guardFail(
    bool asserts,
    const char* suffix,
    const char* category,
    const char* condition,
    const char* file,
    int line,
    const char* format,
    ...
) {
    va_list args;
    va_start(args, format);
    sayFailed(asserts ? Level::Fatal : Level::Error, suffix, category, condition, file, line, format, args);
    va_end(args);
    if (asserts) stopProgram();
}

} // namespace Vkm::Log

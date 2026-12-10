#pragma once

#include <cstdarg>
#include <cstdio>
#include <string>
#include <string_view>

#include "vkm_log/logger.h"

namespace Vkm::Log {

inline constexpr size_t MESSAGE_SPACE = 512;  ///< The longest message, with its end, that is formatted where its call stands: one pass, and nothing from the heap.

/**
 * @brief @p format applied to @p args, whatever its length.
 *
 * @param space  Where the text goes while it fits.
 * @param longer Where it goes when it does not, and where the C library refuses the format.
 * @return The text, in @p space or @p longer; when the C library refuses the format, (cannot format "<format>") in its place.
 */
VKM_LOG_PRINTF(1, 0) inline std::string_view formatted(
    const char* format,
    va_list args,
    char (&space)[MESSAGE_SPACE],
    std::string& longer
) {
    va_list again;
    va_copy(again, args);
    const int length = std::vsnprintf(space, MESSAGE_SPACE, format, args);
    if (length < 0) {
        longer = std::string("(cannot format \"") + format + "\")";
    } else if (static_cast<size_t>(length) >= MESSAGE_SPACE) {
        longer.resize(static_cast<size_t>(length) + 1);
        std::vsnprintf(longer.data(), longer.size(), format, again);
        longer.pop_back();
    }
    va_end(again);
    if (length < 0 || static_cast<size_t>(length) >= MESSAGE_SPACE) return longer;
    return std::string_view(space, static_cast<size_t>(length));
}

} // namespace Vkm::Log

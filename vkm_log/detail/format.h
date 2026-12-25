#pragma once

#include <cstdarg>
#include <cstdio>
#include <string>
#include <string_view>

#include "vkm_log/logger.h"

namespace Vkm::Log {

inline constexpr size_t MESSAGE_SPACE = 512;  ///< The longest message, with its ending zero, that takes nothing from the heap.

/**
 * @brief Apply @p format to @p args, whatever the length of the result.
 *
 * @param space  Holds the text when it fits.
 * @param longer Holds the text when it does not fit, or the note about a refused format.
 * @return The text, in @p space or in @p longer. When the C library refuses the format, it is (cannot format "<format>").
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

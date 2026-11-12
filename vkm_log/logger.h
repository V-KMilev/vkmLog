#pragma once

#include <cstdio>

/**
 * @brief Makes the compiler check a printf-style function's arguments against its format.
 *
 * The two numbers are the places of the format and of its first argument, counted from 1.
 */
// MinGW's stdio takes the formats that __MINGW_PRINTF_FORMAT names. GCC's plain printf means the old C runtime's there.
#ifdef __MINGW32__
    #define VKM_LOG_PRINTF(formatAt, firstAt) \
        __attribute__((format(__MINGW_PRINTF_FORMAT, formatAt, firstAt)))
#else
    #define VKM_LOG_PRINTF(formatAt, firstAt) __attribute__((format(printf, formatAt, firstAt)))
#endif

namespace Vkm::Log {

/// How much a line matters, from least to most.
enum class Level {
    Debug,
    Info,
    Warning,
    Error,
    Fatal,
    Count
};

/**
 * @brief Write a message to the console, which is stderr, and to the open file, if @p level is at least the one given to open().
 *
 * Each line of the message becomes a line of the log, and a newline at its end adds no empty one. errno stays as the caller had it.
 *
 * Once a file has opened, the log's writer thread writes the lines, in the order of their time stamps, and a call waits for neither the console nor the file. A call at Error or Fatal returns only when its line and every line before it are written. Any call waits for room while QUEUE_BYTES (log_file.h) of lines are waiting, and for the writer while another thread opens or closes the file, forks or ends the program. With no writer, as before a file first opens, the call writes its line itself.
 *
 * If the file or the console refuses a line, the lines go on at the other one, and the log says so there.
 *
 * @param suffix   Null or empty for the one given to open(). It may hold no ']' and no line break.
 * @param category The tag between the suffix and the level; null or empty for none. It may hold no ']' and no line break. One spelled like a level, in any case, is written in parentheses, as "(Debug)", and the log says so once.
 * @param format   A printf format, followed by its arguments. If the C library cannot apply it, the message is (cannot format "<format>").
 */
void write(Level level, const char* suffix, const char* category, const char* format, ...)
    VKM_LOG_PRINTF(4, 5);

namespace Detail {

inline constexpr const char* LEVEL_NAMES[] = {
    "DEBUG",
    "INFO",
    "WARNING",
    "ERROR",
    "FATAL"
};  ///< From Debug to Fatal, as a line has them in brackets.

static_assert(
    sizeof(LEVEL_NAMES) / sizeof(LEVEL_NAMES[0]) == static_cast<std::size_t>(Level::Count),
    "a name for each level"
);

/// Whether @p name is a level's name, in any case; a null name is none.
constexpr bool isLevelName(const char* name) {
    if (!name) return false;
    for (const char* level : LEVEL_NAMES) {
        std::size_t at = 0;
        while (level[at] != '\0' && (name[at] == level[at] || name[at] == level[at] + ('a' - 'A'))) ++at;
        if (level[at] == '\0' && name[at] == '\0') return true;
    }
    return false;
}

/// Give back @p category, or fail to compile when it is spelled like a level.
template <bool SPELLS_LEVEL>
constexpr const char* checkedCategory(const char* category) {
    static_assert(
        !SPELLS_LEVEL,
        "a log category is no level's name, in any case, which a reader would take for the line's level"
    );
    return category;
}

} // namespace Detail

} // namespace Vkm::Log

/**
 * @brief The library's name, which its lines carry in place of the suffix given to open().
 *
 * Define it once for the whole target, never per file.
 */
#ifndef VKM_LOG_SUFFIX
    #define VKM_LOG_SUFFIX nullptr
#endif

/**
 * @brief The subsystem that each line of a file carries.
 *
 * Define it on the file's first line, before any include.
 */
#ifndef VKM_LOG_CATEGORY
    #define VKM_LOG_CATEGORY nullptr
#endif

/**
 * @brief The category that a macro passes on: a string literal or null.
 *
 * One spelled like a level does not compile.
 */
#define VKM_LOG_DETAIL_CATEGORY(category) \
    Vkm::Log::Detail::checkedCategory<Vkm::Log::Detail::isLevelName(category)>(category)

/// A call of write() with the code's own suffix.
#define VKM_LOG_DETAIL_WRITE(level, category, ...) \
    Vkm::Log::write(level, VKM_LOG_SUFFIX, VKM_LOG_DETAIL_CATEGORY(category), __VA_ARGS__)

/**
 * @brief Each macro takes a format and its arguments.
 *
 * A _C macro first takes the line's category, as a string literal. A header uses those, because its other lines get the category of the file that includes it.
 */
#define LOG_DEBUG(...)   VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Debug,   VKM_LOG_CATEGORY, __VA_ARGS__)
#define LOG_INFO(...)    VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Info,    VKM_LOG_CATEGORY, __VA_ARGS__)
#define LOG_WARNING(...) VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Warning, VKM_LOG_CATEGORY, __VA_ARGS__)
#define LOG_ERROR(...)   VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Error,   VKM_LOG_CATEGORY, __VA_ARGS__)
#define LOG_FATAL(...)   VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Fatal,   VKM_LOG_CATEGORY, __VA_ARGS__)

#define LOG_INFO_C(category, ...)    VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Info,    category, __VA_ARGS__)
#define LOG_WARNING_C(category, ...) VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Warning, category, __VA_ARGS__)
#define LOG_ERROR_C(category, ...)   VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Error,   category, __VA_ARGS__)

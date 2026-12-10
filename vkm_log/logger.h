#pragma once

#include <cstdio>

// A printf-style function's format, checked against its arguments: the 1-based places of the format and of its first argument. On MinGW, as `__MINGW_PRINTF_FORMAT` from <cstdio> names the formats MinGW's stdio applies, since GCC's printf there means the old C runtime's.
#ifdef __MINGW32__
    #define VKM_LOG_PRINTF(formatAt, firstAt) \
        __attribute__((format(__MINGW_PRINTF_FORMAT, formatAt, firstAt)))
#else
    #define VKM_LOG_PRINTF(formatAt, firstAt) __attribute__((format(printf, formatAt, firstAt)))
#endif

namespace Vkm::Log {

/// How much a line matters, least first.
enum class Level {
    Debug,
    Info,
    Warning,
    Error,
    Fatal,
    Count
};

/**
 * @brief Write the message to the console, stderr, and the file, a line for each of its lines, if @p level is at least the one open() set.
 *
 * Once a file has opened, the log's writer thread writes the line, after every line stamped before it: the call returns once the line is handed over, waiting for neither the console nor the file, and at Error or Fatal once it is written, with every line before it. A call that finds QUEUE_BYTES (log_file.h) of lines waiting for the writer waits for room, which the log says once for the file, and one made while another thread opens or closes the file, forks or ends the program waits for the writer to write what it has. Where no writer takes the line, as before a file first opens, the call writes it itself.
 *
 * A file that will not take a line is said on the console once, and takes no more; a console that will not is said in the file, once for each file opened; a windowed Windows program started with no console has none to fail. errno is as the caller left it.
 *
 * @param suffix   This line's suffix in place of the one open() set; null or empty for that one. It holds no ']' or line break, which a line's form cannot carry.
 * @param category The tag between the suffix and the level; null or empty for none. It holds no ']' or line break. One spelled like a level's name, in any case, which a reader would take for the line's level, as parseLine takes the upper-case one, is said once in a line of the log's own and written in parentheses as given, "(Debug)".
 * @param format   printf's, with the arguments after it; one the C library cannot apply is named in the message's place.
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
};  ///< The names lines carry for the levels, Debug to Fatal, between brackets, as parseLine reads them.

static_assert(
    sizeof(LEVEL_NAMES) / sizeof(LEVEL_NAMES[0]) == static_cast<std::size_t>(Level::Count),
    "a name for each level"
);

/// Whether @p name spells a level's name, in any case; null spells none.
constexpr bool isLevelName(const char* name) {
    if (!name) return false;
    for (const char* level : LEVEL_NAMES) {
        std::size_t at = 0;
        while (level[at] != '\0' && (name[at] == level[at] || name[at] == level[at] + ('a' - 'A'))) ++at;
        if (level[at] == '\0' && name[at] == '\0') return true;
    }
    return false;
}

/// @p category, as a macro hands it on; one spelled like a level's name does not compile.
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

// A library's name, on its lines in place of the suffix open() set. A library defines it once for its whole target (target_compile_definitions), never per file.
#ifndef VKM_LOG_SUFFIX
    #define VKM_LOG_SUFFIX nullptr
#endif

// A file's subsystem, on each of its lines: the file defines it on its first line, before any include.
#ifndef VKM_LOG_CATEGORY
    #define VKM_LOG_CATEGORY nullptr
#endif

// The category a macro hands on: a string literal or null, refused at compile time when it spells a level's name.
#define VKM_LOG_DETAIL_CATEGORY(category) \
    Vkm::Log::Detail::checkedCategory<Vkm::Log::Detail::isLevelName(category)>(category)

// What each macro expands to: write with the code's suffix and a category.
#define VKM_LOG_DETAIL_WRITE(level, category, ...) \
    Vkm::Log::write(level, VKM_LOG_SUFFIX, VKM_LOG_DETAIL_CATEGORY(category), __VA_ARGS__)

// Each takes a format and its arguments; the _C forms name the category for one line, as a header must, as a string literal.
#define LOG_DEBUG(...)   VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Debug,   VKM_LOG_CATEGORY, __VA_ARGS__)
#define LOG_INFO(...)    VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Info,    VKM_LOG_CATEGORY, __VA_ARGS__)
#define LOG_WARNING(...) VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Warning, VKM_LOG_CATEGORY, __VA_ARGS__)
#define LOG_ERROR(...)   VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Error,   VKM_LOG_CATEGORY, __VA_ARGS__)
#define LOG_FATAL(...)   VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Fatal,   VKM_LOG_CATEGORY, __VA_ARGS__)

#define LOG_INFO_C(category, ...)    VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Info,    category, __VA_ARGS__)
#define LOG_WARNING_C(category, ...) VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Warning, category, __VA_ARGS__)
#define LOG_ERROR_C(category, ...)   VKM_LOG_DETAIL_WRITE(Vkm::Log::Level::Error,   category, __VA_ARGS__)

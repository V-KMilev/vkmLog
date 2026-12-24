#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

#include "vkm_log/logger.h"

namespace Vkm::Log {

inline constexpr std::size_t               QUEUE_BYTES  = 1024 * 1024;                         ///< How many bytes of lines may wait for the writer thread. A call that finds this many waits for room.
inline constexpr std::size_t               SLOWEST_DISK = 2 * 1024 * 1024;                     ///< Bytes a second that the slowest disk the log is meant for writes: an SD card of the slowest speed class.
inline constexpr std::chrono::milliseconds CRASH_WAIT{2 * QUEUE_BYTES * 1000 / SLOWEST_DISK};  ///< How long flushAtCrash() waits for the writer. The slowest disk needs that long for two full queues: the one that the writer took, and the one behind it.

/**
 * @brief Open @p path as the log's file, so lines go to it as well as to the console from now on.
 *
 * Before the first open(), a caller's lines reach the console alone, at Info and above, with an empty suffix when the call names none. The log's own lines also wait for the file. The first open() that opens a file starts the writer thread, which runs until the process ends. Other threads may log during the call.
 *
 * @param path   New lines are added at the file's end, and a missing folder is made. A last line that was cut short gets its end first, if the file can be read.
 * @param suffix The suffix of a line whose call names none. It may hold no ']' and no line break.
 * @param level  The lowest level that is written, Debug to Fatal. The log's own lines are written whatever it is.
 * @return Whether @p path opened. If it did not, the console says why, and so does the next file that opens. The suffix and the level hold all the same, and open() may be called again. While a file is open, until close(), open() is refused and changes nothing.
 */
bool open(const std::filesystem::path& path, std::string_view suffix, Level level);

/**
 * @brief Write every line handed over so far and close the file, so it can be moved or removed.
 *
 * A caller's lines then reach the console alone, with the suffix and level given to open(). The next file also gets the log's own lines from between. If a file that still took lines will not close, the console says so. With no file open, the call only waits until the lines are written. Other threads may log during the call.
 */
void close();

/**
 * @brief Wait until every line handed over so far is written to the console and the file.
 *
 * Call it before reading the log's file, or after a line that must be kept even when the program is ended at once (docs/how-it-works.md, "When the program ends"). Never call it in a frame, because it waits for the disk. A line at Error or Fatal does not need it.
 */
void flush();

/**
 * @brief Let the writer write every line handed over so far; for a crash handler.
 *
 * It takes no lock, allocates nothing, and waits CRASH_WAIT at most. Call it first in a signal handler or an unhandled-exception filter. The handler itself must not call write(), which takes the lock.
 *
 * @return True when the lines were written, or when there were none. False when the crash came while a log call held the lock, or on the writer's own thread, or when the disk took longer than CRASH_WAIT.
 */
bool flushAtCrash();

/**
 * @brief The file that is open, or an empty path while none is.
 *
 * The path is absolute, unless the working folder cannot be read. It stays when the file refuses a line.
 */
std::filesystem::path filePath();

/**
 * @brief Where the lines since the file opened begin in it, in bytes; 0 while no file is open.
 *
 * The end that open() gave a line that was cut short comes before it.
 */
std::uintmax_t runStart();

/**
 * @brief The name that a line carries for @p level.
 *
 * @param level Any value.
 * @return "DEBUG", "INFO", "WARNING", "ERROR" or "FATAL", and "UNKNOWN" for any other value.
 */
std::string_view levelName(Level level);

/// One line of a log, in views into the text it was read from.
struct Line {
    std::string_view time;                 ///< "YYYY-MM-DD HH:MM:SS.mmm", local time.
    std::string_view suffix;               ///< VKM-LOG in the log's own lines.
    std::string_view category;             ///< Empty when the line has none.
    Level            level = Level::Info;
    std::string_view message;
};

/**
 * @brief Split a line as write() makes it: "[time] [suffix] [category] [LEVEL] message".
 *
 * The level is the third field in brackets, or the fourth when there is a category, so a message that starts with brackets keeps them.
 *
 * @param text One line, without its newline. A carriage return at its end is dropped.
 * @return The fields, as views into @p text. Nothing when neither the third nor the fourth bracketed field is a level's name.
 */
std::optional<Line> parseLine(std::string_view text);

} // namespace Vkm::Log

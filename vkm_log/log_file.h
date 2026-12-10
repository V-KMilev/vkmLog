#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

#include "vkm_log/logger.h"

namespace Vkm::Log {

inline constexpr std::size_t QUEUE_BYTES = 1024 * 1024;  ///< A call that finds this much waiting for the writer thread to take it waits for room.

/**
 * @brief Write lines to @p path as well as the console from now on, by the writer thread that write() hands them to, which the first open() that opens a file starts and nothing ends.
 *
 * Until the first open(), a caller's lines reach the console alone, at Info and up, with an empty suffix; the log's own reach the console too and wait for the file. A thread may call it while others log: it waits for the writer to write what it has.
 *
 * @param path   The log file, appended to; a last line left cut short there, as a program ended at once may leave one, gets its end first where open() can read the file; its folder is made when missing.
 * @param suffix A line's suffix when its call names none: the program's name, with no ']' or line break.
 * @param level  The least a line must be to be written, Debug to Fatal; the log's own lines are written whatever it is.
 * @return Whether @p path opened. When @p path will not open, the console says why, and so does the next file opened, the suffix and level hold all the same, and open() may be called again with another path; while a file is open, until close, open() is refused.
 */
bool open(const std::filesystem::path& path, std::string_view suffix, Level level);

/**
 * @brief End the file lines go to, every line handed over written first, so it can be moved or removed, which Windows refuses an open file.
 *
 * From now on a caller's lines reach the console alone, at the suffix and level open() set, until open() opens another file, which takes the log's own first. A file that will not close while it still takes lines is said on the console. With no file open it ends nothing, once the lines handed over are written. A thread may call it while others log.
 */
void close();

/**
 * @brief Wait until every line handed over so far is written, to the console and the file, with what the log had to say of the writing.
 *
 * For what reads the file after logging to it, as a test does, and after a line that a program ended at once must keep (README.md); never from a frame, which it would hold for the disk. A line at Error or Fatal needs none: its own call waits. A program's end, by exit or a return from main, and close write them too.
 */
void flush();

/**
 * @brief Let the writer write every line handed over so far, for a crash handler, which may run while the crashed thread holds the log's lock: it takes no lock and allocates nothing, and waits a second at most.
 *
 * Called first from a signal handler or an unhandled-exception filter, before the program is ended, it keeps the last lines a crash would lose; the handler itself logs nothing through write, which takes the lock.
 *
 * @return Whether they were written: not where the crash came inside a log call, which holds what the writer needs, or on the writer's own thread, or where the disk took longer than that second, which two full queues take at 2 MiB a second.
 */
bool flushAtCrash();

/**
 * @brief The open file, absolute wherever the working folder can be read; empty while none is.
 *
 * It takes lines as well as the console until it fails to.
 */
std::filesystem::path filePath();

/// Where the lines since the file opened begin: its size then, past the line end open() gave a last line left cut short; 0 while no file is open.
std::uintmax_t runStart();

/**
 * @brief The name a line carries for @p level, as write() puts it between brackets.
 *
 * @param level Any value; one outside Debug to Fatal, such as Level::Count, has no level's name.
 * @return "DEBUG", "INFO", "WARNING", "ERROR" or "FATAL"; "UNKNOWN" outside them.
 */
std::string_view levelName(Level level);

/// One line as write() puts it, each field a view into the text it was read from.
struct Line {
    std::string_view time;                 ///< "YYYY-MM-DD HH:MM:SS.mmm", local time.
    std::string_view suffix;               ///< The suffix open() set, the one the call named, or VKM-LOG on the log's own lines.
    std::string_view category;             ///< Empty when the line has none.
    Level            level = Level::Info;
    std::string_view message;              ///< All after the level, its own brackets kept.
};

/**
 * @brief Split @p text as write() puts a line: "[time] [suffix] [category] [LEVEL] message".
 *
 * The level is the third bracketed field, or the fourth when a category comes first, so a message opening with brackets of its own keeps them.
 *
 * @param text One line, without its newline; a carriage return before it, as another tool may write, is not part of the message.
 * @return Its fields, viewing @p text; nothing when neither its third nor its fourth leading bracketed field is a level's name.
 */
std::optional<Line> parseLine(std::string_view text);

} // namespace Vkm::Log

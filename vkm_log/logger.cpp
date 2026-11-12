#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
#include <limits>
#include <mutex>
#include <new>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef NOGDI
        #define NOGDI
    #endif
    #include <windows.h>

    #include <corecrt_startup.h>
#else
    #include <pthread.h>
    #include <sched.h>
    #include <signal.h>
#endif

#include "vkm_log/detail/format.h"

namespace Vkm::Log {

namespace {

constexpr std::string_view          OWN_SUFFIX = "VKM-LOG";                                ///< The suffix of the log's own lines.
constexpr std::time_t               NO_SECOND  = std::numeric_limits<std::time_t>::min();  ///< A second that no clock gives.
constexpr std::chrono::milliseconds CRASH_LOOK{1};                                         ///< How often flushAtCrash() looks whether the writer is done: the writer would need a lock to wake it.
#ifdef _WIN32
constexpr std::chrono::milliseconds ENDED_LOOK{10};                                        ///< How often a call that waits for the writer looks whether Windows has ended the writer's thread.
#endif

static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "a count a crash handler reads");

enum class Writer {
    None,      ///< No writer yet, so each line is written by its call.
    Starting,  ///< The thread is made, but has yet to run. Lines are handed to it, and a call that must wait for a write does the writing itself.
    Running,
    Gone       ///< No writer will write again, so each line is written by its call.
};

enum class Start {
    Waiting,  ///< The writer's thread has yet to run, and the program's end has yet to come.
    Begun,    ///< The writer's thread ran first.
    Ended     ///< The program's end came first, so a thread that still runs touches nothing of the log's.
};

struct State {
    std::filesystem::path      path;                         ///< Empty while no file is open.
    std::uintmax_t             runStart    = 0;
    std::string                suffix;                       ///< The suffix of a line whose call names none.
    std::time_t                stampSecond = NO_SECOND;      ///< The second that stampText holds.
    std::array<char, 20>       stampText   = {};             ///< "YYYY-MM-DD HH:MM:SS", kept so that the calendar is worked out once a second, not once a line.
    std::atomic<Level>         level       = Level::Info;    ///< The lowest level that is written. Read before the mutex is taken.
    std::ofstream              file;                         ///< Written by the writer while it runs and no thread holds it, or else by a caller that holds the mutex.
    bool                       fileTakes   = false;          ///< Whether the file is open and has taken every line given to it. Only the thread that writes the file changes it, under the mutex, so that thread alone may read it without.
    bool                       consoleSaid = false;          ///< Whether the log has said, since the last close, that the console fails.
    bool                       fullSaid    = false;          ///< Whether the log has said, since the last close, that the queue was full.
    std::vector<std::string>   refused;                      ///< The categories spelled like a level that the log has named, each once.
    std::string                pending;                      ///< The log's own lines that no file took, for the next file.
    std::string                queued;                       ///< The lines that the writer has yet to take. With no writer, the line that its call is writing.
    std::string                taken;                        ///< The lines that the writer is writing, with the mutex free.
    std::atomic<std::uint64_t> handed      = 0;              ///< Bytes handed to the writer so far. Changes under the mutex, and flushAtCrash reads it without.
    std::atomic<std::uint64_t> written     = 0;              ///< How many of those are written, with anything the log had to say about writing them. Guarded as handed is.
    Writer                     writer      = Writer::None;
    std::atomic<Start>         start       = Start::Waiting; ///< Settled without the mutex, because a thread that Windows ended may hold the mutex for good.
    bool                       holding     = false;          ///< Whether a thread holds the writer, to open or close the file, to fork or to end the program. Callers then wait to hand over more lines.
#ifdef _WIN32
    HANDLE                     thread      = nullptr;        ///< The writer's thread, which Windows signals when it has ended it. Never closed.
#endif
    std::condition_variable    forWriter;                    ///< Wakes the writer when lines are queued.
    std::condition_variable    forCallers;                   ///< Wakes callers when lines were taken or written, or when a hold ended.
    std::mutex                 mutex;                        ///< Guards everything except the level, the start, taken, and the reads of the two counts. Guards the file and the console too while no writer writes them.
};

std::atomic<State*> g_state = nullptr;  ///< Null until the log is first used. flushAtCrash reads it here, because it must not make the state.

void say(State& log, const std::unique_lock<std::mutex>& lock, Level level, std::string_view said);
void endAtExit();
#ifndef _WIN32
void beforeFork();
void afterForkInParent();
void afterForkInChild();
#endif

class Kept {
    public:
        Kept() {
            g_state = new (m_storage) State();

            State& log = state();
            const std::unique_lock<std::mutex> lock(log.mutex);
#ifdef _WIN32
            // Windows ends every other thread before a DLL's own exit handlers run, so the log's end is registered with the program's, which run earlier.
            // Those keep the address of endAtExit, and the writer runs the library's code until the process ends, so the library is pinned.
            HMODULE self = nullptr;
            const BOOL pinned = GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(this),
                &self
            );
            if (!pinned) {
                const std::string error = std::to_string(GetLastError());
                const std::string said  = "Cannot pin the log's library (error " + error
                    + "): once the last library linking it unloads, the writer runs code that is gone.";
                say(log, lock, Level::Warning, said);
            }
            const bool ends = _crt_atexit(endAtExit) == 0;
#else
            const bool ends  = std::atexit(endAtExit) == 0;
            const int  forks = pthread_atfork(beforeFork, afterForkInParent, afterForkInChild);
            if (forks != 0) {
                const std::string why  = std::strerror(forks);
                const std::string said = "Cannot register the log's fork handlers (" + why
                    + "): a child forked while another thread logs may wait for good in a log call.";
                say(log, lock, Level::Warning, said);
            }
#endif
            if (!ends) {
                const std::string_view said = "Cannot register the log's end at exit: queued lines are lost.";
                say(log, lock, Level::Warning, said);
            }
        }
        // Trivial, because the state is never destroyed: another static's destructor may still write a line.
        ~Kept() = default;

        Kept(const Kept& other) = delete;
        Kept& operator=(const Kept& other) = delete;

        Kept(Kept && other) = delete;
        Kept& operator=(Kept && other) = delete;

        State& state() { return *std::launder(reinterpret_cast<State*>(m_storage)); }

    private:
        alignas(State) unsigned char m_storage[sizeof(State)] = {};
};

State& state() {
    // Made on first use, so it is ready for a line that is written while other files' statics are made.
    static Kept s_kept;
    return s_kept.state();
}

void appendStamp(State& log, const std::unique_lock<std::mutex>&, std::string& to) {
    const auto now = std::chrono::system_clock::now();
    const std::time_t clock = std::chrono::system_clock::to_time_t(now);
    if (clock != log.stampSecond) {
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &clock);
#else
        localtime_r(&clock, &local);
#endif
        std::strftime(log.stampText.data(), log.stampText.size(), "%Y-%m-%d %H:%M:%S", &local);
        log.stampSecond = clock;
    }
    // From the same reading as the seconds, because a second reading may already be in the next second.
    const auto sinceEpoch  = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
    const int  millisecond = static_cast<int>(sinceEpoch.count() % 1000);

    char fraction[8];
    std::snprintf(fraction, sizeof(fraction), ".%03d", millisecond);
    to += log.stampText.data();
    to += fraction;
}

void appendLines(
    State& log,
    const std::unique_lock<std::mutex>& lock,
    std::string& to,
    Level level,
    std::string_view suffix,
    const char* category,
    std::string_view message
) {
    const size_t headAt = to.size();
    to += '[';
    appendStamp(log, lock, to);
    to += "] [";
    to += suffix;
    to += ']';
    if (category && *category) {
        to += " [";
        to += category;
        to += ']';
    }
    to += " [";
    to += levelName(level);
    to += "] ";
    const size_t headSize = to.size() - headAt;

    if (!message.empty() && message.back() == '\n') message.remove_suffix(1);
    size_t at = 0;
    do {
        if (at > 0) to.append(to, headAt, headSize);
        size_t end = message.find('\n', at);
        if (end == std::string_view::npos) end = message.size();
        std::string_view line = message.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        to += line;
        to += '\n';
        at = end + 1;
    } while (at <= message.size());
}

std::string pathText(const std::filesystem::path& path) {
    // UTF-8 can spell every path. libc++ on Windows throws for a character that the system's code page lacks.
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

int toFile(State& log, const std::string& lines) {
    // The caller is the file's one writer, as for put, so no lock is passed.
    log.file << lines;
    // The stream is never destroyed, so no destructor writes what it holds.
    log.file.flush();
    if (log.file) return 0;
    return errno != 0 ? errno : EIO;
}

struct Trouble {
    int  file    = 0;      ///< The error from toFile; 0 for none.
    bool console = false;  ///< Whether the console refused a line.
};

Trouble put(State& log, const std::string& lines) {
    // No lock is passed: the caller is the one writer of the file and the console, which is the writer thread, with the mutex free, or else a caller that holds it. Every line must end in its newline.
    // Each line is one write, so what else writes to the console lands between lines, unless the program buffers stderr and the line is longer than the buffer. The flush shows it at once when stderr is buffered.
    // Judged by these writes alone, because a print of the program's own may have set stderr's error flag.
    bool refused = false;
    for (size_t at = 0, end = 0; at < lines.size(); at = end) {
        end = lines.find('\n', at) + 1;
        if (std::fwrite(lines.data() + at, 1, end - at, stderr) != end - at) refused = true;
        if (std::fflush(stderr) != 0) refused = true;
    }
#ifdef _WIN32
    // A windowed program that was started with no console has no stderr, which is no failure.
    if (_fileno(stderr) < 0) refused = false;
#endif

    return {log.fileTakes ? toFile(log, lines) : 0, refused};
}

bool writerTakes(const State& log, const std::unique_lock<std::mutex>&) {
    return log.writer == Writer::Starting || log.writer == Writer::Running;
}

void sayTrouble(State& log, const std::unique_lock<std::mutex>& lock, const Trouble& trouble) {
    if (trouble.file != 0) {
        log.fileTakes = false;
        const std::string said = "Cannot write to " + pathText(log.path) + " (" + std::strerror(trouble.file)
            + "); lines go to the console alone.";
        say(log, lock, Level::Error, said);
    }
    // Said once for each file opened.
    if (trouble.console && !log.consoleSaid) {
        log.consoleSaid = true;
        say(log, lock, Level::Error, "Cannot write to the console; lines go to the file alone.");
    }
}

void say(State& log, const std::unique_lock<std::mutex>& lock, Level level, std::string_view said) {
    std::string lines;
    appendLines(log, lock, lines, level, OWN_SUFFIX, nullptr, said);
    if (!log.fileTakes) log.pending += lines;

    if (!writerTakes(log, lock)) {
        sayTrouble(log, lock, put(log, lines));
        return;
    }
    // No wait for room here, so the writer can say lines of its own.
    log.queued += lines;
    log.handed += lines.size();
    log.forWriter.notify_one();
}

void runWriter(State& log) {
    // Settled before the mutex is taken. As the program ends, Windows ends this thread wherever it is, and a mutex that it held would stay locked for good.
    // If the program's end came first, this thread touches nothing. One that an open() under the loader's lock made may first run only then.
    Start waiting = Start::Waiting;
    if (!log.start.compare_exchange_strong(waiting, Start::Begun)) return;

    // Bytes written but not yet counted in log.written: a write counts only once what the log says about it is written too.
    std::uint64_t owed = 0;

#ifndef _WIN32
    // A batch thread that wakes preempts no running thread but an idle one (SCHED_IDLE), so a call that wakes it on their shared processor returns first.
    const sched_param priority{};
    pthread_setschedparam(pthread_self(), SCHED_BATCH, &priority);
#endif
    std::unique_lock<std::mutex> lock(log.mutex);
#ifdef _WIN32
    const HANDLE process = GetCurrentProcess();
    if (!DuplicateHandle(process, GetCurrentThread(), process, &log.thread, SYNCHRONIZE, FALSE, 0)) {
        const std::string error = std::to_string(GetLastError());
        const std::string said  = "Cannot keep the writer thread's handle (error " + error
            + "): a program ended at once may wait for good in a log call.";
        say(log, lock, Level::Warning, said);
    }
#endif
    // endAtExit waits for this when it finds that the thread has begun.
    log.writer = Writer::Running;
    log.forCallers.notify_all();
    while (true) {
        log.forWriter.wait(lock, [&log] { return log.writer == Writer::Running && !log.queued.empty(); });

        // Written with the mutex free, so no call waits for the console or the file.
        log.taken.swap(log.queued);
        lock.unlock();
        log.forCallers.notify_all();
        const Trouble trouble = put(log, log.taken);
        lock.lock();

        owed += log.taken.size();
        log.taken.clear();
        const std::uint64_t handed = log.handed;
        sayTrouble(log, lock, trouble);
        if (log.handed != handed) continue;
        log.written += owed;
        owed = 0;
        log.forCallers.notify_all();
    }
}

void startWriter(State& log, const std::unique_lock<std::mutex>& lock) {
    log.queued.reserve(QUEUE_BYTES);
    log.taken.reserve(QUEUE_BYTES);
#ifndef _WIN32
    // The writer starts with this mask, so signals that are sent to the program go to the program's own threads.
    // Those that the writer's own running raises, by a fault or a write, stay as the starter has them, so a crash handler still runs.
    constexpr int RAISED[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGSYS, SIGPIPE, SIGXFSZ, SIGTTOU};

    sigset_t sent;
    sigset_t starters;
    sigfillset(&sent);
    for (const int raised : RAISED) sigdelset(&sent, raised);
    pthread_sigmask(SIG_BLOCK, &sent, &starters);
#endif
    try {
        // Detached, because it runs as long as the process. A forked child starts a writer of its own, so the start is set anew.
        log.start = Start::Waiting;
        std::thread(runWriter, std::ref(log)).detach();
        log.writer = Writer::Starting;
    } catch (const std::system_error& error) {
        log.writer = Writer::Gone;
        const std::string said = std::string("Cannot start the log's writer thread (") + error.what()
            + "); each line is written by its call.";
        say(log, lock, Level::Warning, said);
    }
#ifndef _WIN32
    pthread_sigmask(SIG_SETMASK, &starters, nullptr);
#endif
}

void writeQueued(State& log, const std::unique_lock<std::mutex>& lock) {
    // Only while the writer is not writing. While it is starting, say() queues what the log says about a write, and this loop writes that too.
    while (!log.queued.empty()) {
        const Trouble trouble = put(log, log.queued);
        log.queued.clear();
        sayTrouble(log, lock, trouble);
    }
    log.written = log.handed.load();
}

#ifdef _WIN32

void dropEndedWriter(State& log, const std::unique_lock<std::mutex>& lock) {
    // When a process ends without exit, Windows ends every thread but one. What the writer was writing is lost, and what it had yet to take is written here.
    if (log.writer != Writer::Running || WaitForSingleObject(log.thread, 0) != WAIT_OBJECT_0) return;
    // The thread that held the writer may have been ended too, so the hold is let go here.
    log.writer  = Writer::Gone;
    log.holding = false;
    writeQueued(log, lock);
}

#endif

template <typename Ready>
void await(State& log, std::unique_lock<std::mutex>& lock, Ready ready) {
    if (ready()) return;
    // A thread that has yet to run is not waited for, because under Windows' loader lock it cannot run.
    if (log.writer == Writer::Starting) writeQueued(log, lock);
#ifdef _WIN32
    // Windows tells nobody that it ends the writer's thread, and ends it a moment after it is told to. So this looks for that end now and then.
    while (!ready()) {
        dropEndedWriter(log, lock);
        if (!ready()) log.forCallers.wait_for(lock, ENDED_LOOK);
    }
#else
    log.forCallers.wait(lock, ready);
#endif
}

void letGo(State& log, const std::unique_lock<std::mutex>&) {
    log.holding = false;
    log.forCallers.notify_all();
}

void hold(State& log, std::unique_lock<std::mutex>& lock) {
    await(log, lock, [&log] { return !log.holding; });
    // Callers now wait to hand over more lines, so the hold comes however busy they are.
    log.holding = true;
    try {
        await(log, lock, [&log] { return log.written == log.handed.load(); });
    } catch (...) {
        // Writing in the writer's place may throw, and no Held is made then that could let go of the hold.
        letGo(log, lock);
        throw;
    }
}

class Held {
    public:
        Held(State& log, std::unique_lock<std::mutex>& lock) : m_log(log), m_lock(lock) { hold(log, lock); }
        // Runs when the scope is left by a throw too, so no call is left waiting for good.
        ~Held() { letGo(m_log, m_lock); }

        Held(const Held& other) = delete;
        Held& operator=(const Held& other) = delete;

        Held(Held && other) = delete;
        Held& operator=(Held && other) = delete;

    private:
        State&                              m_log;
        const std::unique_lock<std::mutex>& m_lock;
};

void awaitRoom(State& log, std::unique_lock<std::mutex>& lock) {
    const auto full = [&log, &lock] { return writerTakes(log, lock) && log.queued.size() >= QUEUE_BYTES; };
    if (full() && !log.fullSaid) {
        log.fullSaid = true;
        const std::string bytes = std::to_string(QUEUE_BYTES);
        const std::string said  = "A log call waited for the writer, whose queue of " + bytes
            + " bytes was full; no line is lost. Said once for this file.";
        say(log, lock, Level::Warning, said);
    }
    await(log, lock, [&log, &full] { return !log.holding && !full(); });
}

void endAtExit() {
    State& log = state();
    std::unique_lock<std::mutex> lock(log.mutex);
    const Held held(log, lock);
    // A thread that has yet to run never will. One that has begun may hold the mutex, so this waits until it is idle: Windows ends it next, and a DLL's destructor that logs after that must find the mutex free.
    Start waiting = Start::Waiting;
    const bool begun = log.writer == Writer::Starting && !log.start.compare_exchange_strong(waiting, Start::Ended);
    if (begun) await(log, lock, [&log] { return log.writer == Writer::Running && log.written == log.handed.load(); });
    // A later line, as from a static's destructor, is written by its call.
    log.writer = Writer::Gone;
}

#ifndef _WIN32

void beforeFork() {
    // A fork copies only the thread that forks, so the writer is held, with nothing half written, and the mutex stays locked across the fork.
    State& log = state();
    std::unique_lock<std::mutex> lock(log.mutex);
    hold(log, lock);
    lock.release();
}

void afterForkInParent() {
    State& log = state();
    // Locked by beforeFork.
    const std::unique_lock<std::mutex> lock(log.mutex, std::adopt_lock);
    letGo(log, lock);
}

void afterForkInChild() {
    State& log = state();
    // Locked by beforeFork.
    const std::unique_lock<std::mutex> lock(log.mutex, std::adopt_lock);
    // Made anew without destroying the old ones, which hold marks of the parent's waiting threads that nothing here would take away.
    new (&log.forWriter) std::condition_variable();
    new (&log.forCallers) std::condition_variable();
    // The child starts a writer when it opens a file of its own, unless the parent's was gone.
    if (log.writer != Writer::Gone) log.writer = Writer::None;
    log.holding = false;
}

#endif

std::string markedLevelName(State& log, const std::unique_lock<std::mutex>& lock, const char* category) {
    // Such a category could be read as the line's level, so it stands in parentheses, and the log says each one once.
    if (!Detail::isLevelName(category)) return {};
    std::string marked = std::string("(") + category + ")";
    if (std::find(log.refused.begin(), log.refused.end(), category) == log.refused.end()) {
        log.refused.emplace_back(category);
        const std::string said = std::string("Category \"") + category + "\" is spelled like a level, "
            + "which a reader would take for the line's level: written as " + marked + ".";
        say(log, lock, Level::Error, said);
    }
    return marked;
}

} // namespace

std::string_view levelName(Level level) {
    const size_t index = static_cast<size_t>(level);
    return index < std::size(Detail::LEVEL_NAMES) ? Detail::LEVEL_NAMES[index] : "UNKNOWN";
}

std::optional<Line> parseLine(std::string_view text) {
    // Another tool may have ended its lines in "\r\n".
    if (!text.empty() && text.back() == '\r') text.remove_suffix(1);

    // Time, suffix, category, level.
    constexpr size_t MAX_FIELDS = 4;

    std::array<std::string_view, MAX_FIELDS> fields;
    std::array<size_t, MAX_FIELDS>           after{};  // Where the text after each field starts.
    size_t count = 0;
    size_t at    = 0;
    while (count < MAX_FIELDS && at < text.size() && text[at] == '[') {
        const size_t closer = text.find(']', at);
        if (closer == std::string_view::npos) break;
        fields[count] = text.substr(at + 1, closer - at - 1);
        at            = closer + 1;
        if (at < text.size() && text[at] == ' ') ++at;
        after[count++] = at;
    }

    // The category is optional, so the level is the third field or the fourth.
    for (size_t field = 2; field < count; ++field) {
        for (size_t index = 0; index < std::size(Detail::LEVEL_NAMES); ++index) {
            if (fields[field] != Detail::LEVEL_NAMES[index]) continue;
            Line line;
            line.time     = fields[0];
            line.suffix   = fields[1];
            line.category = field == 3 ? fields[2] : std::string_view();
            line.level    = static_cast<Level>(index);
            line.message  = text.substr(after[field]);
            return line;
        }
    }
    return std::nullopt;
}

bool open(const std::filesystem::path& path, std::string_view suffix, Level level) {
    State& log = state();
    std::unique_lock<std::mutex> lock(log.mutex);
    const Held held(log, lock);
    if (!log.path.empty()) {
        const std::string said = "open is refused: the log already opened " + pathText(log.path) + ".";
        say(log, lock, Level::Warning, said);
        return false;
    }
    log.suffix = suffix;
    log.level  = level;

    // A folder that cannot be made is the reason why the file will not open.
    std::error_code folderError;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), folderError);

    // In binary, so a line ends in '\n' alone on every platform.
    log.file.open(path, std::ios::app | std::ios::binary);
    if (!log.file.is_open()) {
        const std::string why  = folderError ? folderError.message() : std::strerror(errno);
        const std::string said = "Cannot open " + pathText(path) + " (" + why + ").";
        say(log, lock, Level::Warning, said);
        return false;
    }
    std::error_code absoluteError;
    std::error_code sizeError;

    // Absolute, so it still names the file after the program changes its working folder.
    log.path      = std::filesystem::absolute(path, absoluteError);
    log.runStart  = std::filesystem::file_size(path, sizeError);
    log.fileTakes = true;
    if (absoluteError) log.path = path;
    if (sizeError) log.runStart = 0;

    // The log's own lines from before go to the file that does open.
    std::string waiting;
    waiting.swap(log.pending);

    // A last line that was cut short gets its end first, so this run's lines start lines of their own. A file with no size, such as a FIFO or a device, is not read.
    char last = '\n';
    if (log.runStart > 0) std::ifstream(path, std::ios::binary).seekg(-1, std::ios::end).get(last);
    const bool cut = last != '\n';
    if (cut) waiting.insert(waiting.begin(), '\n');
    if (!waiting.empty()) {
        const int refused = toFile(log, waiting);
        // The refused lines wait for the next file, except the end of the cut line, which belongs to this one.
        if (refused != 0) log.pending.insert(0, waiting, cut ? 1 : 0);
        sayTrouble(log, lock, {refused, false});
    }
    // Only once the file took the line end, so runStart names no byte that the file lacks.
    if (cut && log.fileTakes) ++log.runStart;

    if (log.writer == Writer::None) startWriter(log, lock);
    return true;
}

void write(Level level, const char* suffix, const char* category, const char* format, ...) {
    State& log = state();
    if (level < log.level) return;

    // The caller may log between a failing call and reading its errno.
    const int callerErrno = errno;

    char space[MESSAGE_SPACE];
    std::string longer;

    va_list args;
    va_start(args, format);
    const std::string_view message = formatted(format, args, space, longer);
    va_end(args);

    std::unique_lock<std::mutex> lock(log.mutex);
    const std::string marked = markedLevelName(log, lock, category);
    if (!marked.empty()) category = marked.c_str();

    // Stamped after the wait for room, so lines reach the queue in the order of their stamps.
    awaitRoom(log, lock);
    const std::string_view lineSuffix = (suffix && *suffix) ? suffix : std::string_view(log.suffix);
    const size_t before = log.queued.size();
    appendLines(log, lock, log.queued, level, lineSuffix, category, message);
    if (!writerTakes(log, lock)) {
        // The queue holds this line alone.
        writeQueued(log, lock);
    } else {
        log.handed += log.queued.size() - before;
        log.forWriter.notify_one();

        if (level >= Level::Error) {
            const std::uint64_t mine = log.handed;
            await(log, lock, [&log, mine] { return log.written >= mine; });
        }
    }
    errno = callerErrno;
}

void flush() {
    State& log = state();
    std::unique_lock<std::mutex> lock(log.mutex);
    const std::uint64_t handed = log.handed;
    await(log, lock, [&log, handed] { return log.written >= handed; });
}

void close() {
    State& log = state();
    std::unique_lock<std::mutex> lock(log.mutex);
    const Held held(log, lock);
    if (log.path.empty()) return;

    // If the close fails, what the system had yet to write is lost. Lines go to the console next, so it says so.
    const bool taking = log.fileTakes;
    log.fileTakes = false;
    log.file.close();
    if (taking && log.file.fail()) {
        const std::string said = "Cannot close " + pathText(log.path) + " (" + std::strerror(errno) + ").";
        say(log, lock, Level::Error, said);
    }
    log.path.clear();
    log.runStart    = 0;
    log.consoleSaid = false;
    log.fullSaid    = false;
}

bool flushAtCrash() {
    const State* log = g_state;
    if (log == nullptr) return true;

    const std::uint64_t handed = log->handed;
    const auto deadline = std::chrono::steady_clock::now() + CRASH_WAIT;
    while (log->written < handed) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(CRASH_LOOK);
    }
    return true;
}

std::filesystem::path filePath() {
    State& log = state();
    std::lock_guard<std::mutex> guard(log.mutex);
    return log.path;
}

std::uintmax_t runStart() {
    State& log = state();
    std::lock_guard<std::mutex> guard(log.mutex);
    return log.runStart;
}

} // namespace Vkm::Log

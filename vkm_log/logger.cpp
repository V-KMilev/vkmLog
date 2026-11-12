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

constexpr std::string_view          OWN_SUFFIX   = "VKM-LOG";                                ///< The suffix of the lines in which the log says its own trouble.
constexpr std::time_t               NO_SECOND    = std::numeric_limits<std::time_t>::min();  ///< A second no clock gives.
constexpr std::size_t               SLOWEST_DISK = 2 * 1024 * 1024;                          ///< Bytes a second the slowest disk the log is for writes: the least an SD card of the slowest speed class writes.
constexpr std::chrono::milliseconds CRASH_WAIT{2 * QUEUE_BYTES * 1000 / SLOWEST_DISK};       ///< How long flushAtCrash waits for the writer: the most it holds, a full queue taken and a full queue behind it, at the slowest disk's rate; a second.
#ifdef _WIN32
constexpr std::chrono::milliseconds ENDED_LOOK{10};                                          ///< How often a call that waits for the writer looks whether Windows has ended its thread, which it tells no one: what a line costs a library's destructor once a program ends at once.
#endif

// flushAtCrash reads how far the writer is with no lock, from a handler a crash runs.
static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "a count a crash handler reads");

enum class Writer {
    None,      ///< There is none in this process yet: each line is written by its call; the first open() that opens a file starts one.
    Starting,  ///< Made, and yet to run: lines are handed to it, and a call that must wait for a write does the writing itself.
    Running,   ///< It writes the lines handed to it.
    Gone       ///< None will write again, as the program's end has written every line, or its thread was ended or would not start: each line is written by its call.
};

enum class Start {
    Waiting,  ///< The writer's thread has yet to run, and the program's end has yet to come.
    Begun,    ///< The writer's thread ran first: it goes on to wait for lines.
    Ended     ///< The program's end came first: the thread, once it runs, touches nothing of the log's.
};

struct State {
    std::filesystem::path      path;                         ///< The file that is open; empty while none is.
    std::uintmax_t             runStart    = 0;
    std::string                suffix;                       ///< A line's suffix when its call names none.
    std::time_t                stampSecond = NO_SECOND;      ///< The second stampText holds.
    std::array<char, 20>       stampText   = {};             ///< The last second stamped, as "YYYY-MM-DD HH:MM:SS": the calendar and the time zone are worked out once a second, not once a line.
    std::atomic<Level>         level       = Level::Info;    ///< The least a line must be to be written, read before the mutex is taken.
    std::ofstream              file;                         ///< Written by the writer while it runs and no thread holds it, else by a caller holding the mutex.
    bool                       fileTakes   = false;          ///< Whether the file is open and has taken every line given to it; changed under the mutex by the one that writes the file, which alone reads it without.
    bool                       consoleSaid = false;          ///< Whether the console's failure has been said since the last close.
    bool                       fullSaid    = false;          ///< Whether a call's wait for room has been said since the last close.
    std::vector<std::string>   refused;                      ///< The categories spelled like a level that write was given, each said once.
    std::string                pending;                      ///< The log's own lines no file took, for the next file opened.
    std::string                queued;                       ///< The lines handed to the writer that it has yet to take; with no writer, the line its call is writing.
    std::string                taken;                        ///< The lines the writer is writing, the mutex free.
    std::atomic<std::uint64_t> handed      = 0;              ///< The bytes handed to the writer so far; changed under the mutex, read by flushAtCrash without it.
    std::atomic<std::uint64_t> written     = 0;              ///< How many of them it has written, with what the log had to say of the writing; as handed.
    Writer                     writer      = Writer::None;
    std::atomic<Start>         start       = Start::Waiting; ///< Which came first of the writer's thread and the program's end, settled without the mutex, which a thread Windows ended may hold for good.
    bool                       holding     = false;          ///< Whether a thread holds the writer to what it was handed, to open or close the file, fork or end the program: callers wait to hand it more.
#ifdef _WIN32
    HANDLE                     thread      = nullptr;        ///< The writer's thread, taken as it starts to run and never let go: signalled once Windows has ended it.
#endif
    std::condition_variable    forWriter;                    ///< Wakes the writer: lines are queued.
    std::condition_variable    forCallers;                   ///< Wakes callers: the writer took lines or wrote them, or a hold ended.
    std::mutex                 mutex;                        ///< Guards all but the level, the start, taken and the counts' reads, and the file and the console while no writer writes them.
};

std::atomic<State*> g_state = nullptr;  ///< The state once made, for flushAtCrash, which must not make it: null until the log's first use.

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
            // Windows ends every other thread before a DLL's own exit handlers run: the program's, which exit runs first, still find the writer. They keep the handler's address, and the writer runs the library's code to the process's end, so the library is pinned: once the log is first used it stays loaded.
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
        // Trivial: the state is never destroyed, so a line written from another static's destructor, once the log's statics would be gone, still finds it; the handler it registers at exit has the writer write every line.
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
    // Made on first use, so a line written while other files' statics are made finds it ready.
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
    // From the same reading as the seconds: a second reading may have crossed into the next second.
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
    // UTF-8, which spells every path: libc++ on Windows throws for a character the system's code page lacks.
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

int toFile(State& log, const std::string& lines) {
    // Called as put is, by the file's one writer, so no lock is passed.
    log.file << lines;
    // Flushed: the stream is never destroyed, so no destructor writes what it holds.
    log.file.flush();
    if (log.file) return 0;
    return errno != 0 ? errno : EIO;
}

struct Trouble {
    int  file    = 0;      ///< toFile's answer; 0 when the file takes no lines.
    bool console = false;  ///< Whether the console refused a line of the write.
};

Trouble put(State& log, const std::string& lines) {
    // Called by the file's and the console's one writer: the writer thread, with the mutex free, or else a caller holding it; so no lock is passed. Every line ends in its newline, as appendLines makes it, which this loop needs. The log is diagnostics: stdout is the program's own, for what it answers, which no log line joins. A line is one write, unless it outgrows stdio's buffer where the program buffers stderr (a block of the console's, 4 KiB on a pipe), so what else writes to the console lands between lines, not inside one. Flushed, so a buffered stderr shows each line as it is written. The console is judged by these writes alone, not by stderr's error flag, which a print of the program's own may have set.
    bool refused = false;
    for (size_t at = 0, end = 0; at < lines.size(); at = end) {
        end = lines.find('\n', at) + 1;
        if (std::fwrite(lines.data() + at, 1, end - at, stderr) != end - at) refused = true;
        if (std::fflush(stderr) != 0) refused = true;
    }
#ifdef _WIN32
    // A program built for a window and started with no console has no stderr, which is no failure.
    if (_fileno(stderr) < 0) refused = false;
#endif

    // A stream that failed once stays failed: the file is said once, and kept, so open() is still refused.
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
    // A console that refused one line likely refuses the rest: said once for each file opened.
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
    // Handed over with no wait, so the writer can say its own.
    log.queued += lines;
    log.handed += lines.size();
    log.forWriter.notify_one();
}

void runWriter(State& log) {
    // Settled before the mutex is taken: Windows ends this thread wherever it is once the program ends, as a DLL's destructors run, and one ended holding the mutex holds it for good. A thread the program's end came before, as one an open() under the loader's lock made, which runs only as the program ends, touches nothing.
    Start waiting = Start::Waiting;
    if (!log.start.compare_exchange_strong(waiting, Start::Begun)) return;

    // Written, and not yet counted so: a write the log has something to say of counts once that is written too.
    std::uint64_t owed = 0;

#ifndef _WIN32
    // A batch thread's waking preempts no running thread but an idle-policy one (SCHED_IDLE): a call below Error from any other that wakes it on the processor the two share returns before it runs.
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
    // Told to the program's end, which waits for this thread to wait for lines once it has begun.
    log.writer = Writer::Running;
    log.forCallers.notify_all();
    while (true) {
        log.forWriter.wait(lock, [&log] { return log.writer == Writer::Running && !log.queued.empty(); });

        // Written with the mutex free, so a call waits for neither the console nor the file.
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
    // A thread starts with its starter's mask: the signals sent to the program are blocked while this one starts, so they stay its own threads' to take. Those the writer's own running raises, a fault's and a write's, are left as the starter has them, so they do what they did when a call wrote its line: a crash handler runs, a console whose reader has gone ends the program.
    constexpr int RAISED[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGSYS, SIGPIPE, SIGXFSZ, SIGTTOU};

    sigset_t sent;
    sigset_t starters;
    sigfillset(&sent);
    for (const int raised : RAISED) sigdelset(&sent, raised);
    pthread_sigmask(SIG_BLOCK, &sent, &starters);
#endif
    try {
        // Detached: it runs as long as the process, and nothing waits for it to end, only for what it writes. A forked child's is its own, so it starts afresh.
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
    // In the writer's place, which is not writing; what the log says of a write is queued while the writer is starting, and written here too.
    while (!log.queued.empty()) {
        const Trouble trouble = put(log, log.queued);
        log.queued.clear();
        sayTrouble(log, lock, trouble);
    }
    log.written = log.handed.load();
}

#ifdef _WIN32

void dropEndedWriter(State& log, const std::unique_lock<std::mutex>& lock) {
    // Windows ends every thread but one of a process that ends without exit: what the writer was writing is lost with it, what it had yet to take is written here, and each later line by its call.
    if (log.writer != Writer::Running || WaitForSingleObject(log.thread, 0) != WAIT_OBJECT_0) return;
    // A hold whose holder was ended with it is let go: nobody is left to.
    log.writer  = Writer::Gone;
    log.holding = false;
    writeQueued(log, lock);
}

#endif

template <typename Ready>
void await(State& log, std::unique_lock<std::mutex>& lock, Ready ready) {
    if (ready()) return;
    // A writer whose thread has yet to run, as on a busy machine or under Windows' loader, is not waited for.
    if (log.writer == Writer::Starting) writeQueued(log, lock);
#ifdef _WIN32
    // Windows ends the writer's thread with no word to anyone, and a moment after it is told to (each thread takes its end as it next runs): so the wait looks again for that end now and then, and does not end only on the writer's word.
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
    // Callers wait to hand it more meanwhile, so the hold comes however busy they are; the log's own trouble is still said.
    log.holding = true;
    try {
        await(log, lock, [&log] { return log.written == log.handed.load(); });
    } catch (...) {
        // Writing in the writer's place may throw, as when memory runs out: let go here, as no Held is made to let go of a hold that throws.
        letGo(log, lock);
        throw;
    }
}

class Held {
    public:
        Held(State& log, std::unique_lock<std::mutex>& lock) : m_log(log), m_lock(lock) { hold(log, lock); }
        // On any way out, a throw included, so no call is left waiting for good.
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
    // A writer whose thread has yet to run never will; one that has begun, so may hold the mutex, is waited for until it waits for lines, holding nothing: Windows ends it next, and a DLL's destructor that logs then must find the mutex free.
    Start waiting = Start::Waiting;
    const bool begun = log.writer == Writer::Starting && !log.start.compare_exchange_strong(waiting, Start::Ended);
    if (begun) await(log, lock, [&log] { return log.writer == Writer::Running && log.written == log.handed.load(); });
    // Idle from here: a line logged after, as from a static's destructor, is written by its call.
    log.writer = Writer::Gone;
}

#ifndef _WIN32

void beforeFork() {
    // A fork copies this thread alone: the writer held, with nothing half written, and the mutex kept across the fork.
    State& log = state();
    std::unique_lock<std::mutex> lock(log.mutex);
    hold(log, lock);
    lock.release();
}

void afterForkInParent() {
    State& log = state();
    // The lock beforeFork kept across the fork, let go as this ends.
    const std::unique_lock<std::mutex> lock(log.mutex, std::adopt_lock);
    letGo(log, lock);
}

void afterForkInChild() {
    State& log = state();
    // The lock beforeFork kept across the fork, let go as this ends.
    const std::unique_lock<std::mutex> lock(log.mutex, std::adopt_lock);
    // Made anew, never destroyed: each holds the mark of every thread of the parent's that waited on it, and none of those is here to take its mark away.
    new (&log.forWriter) std::condition_variable();
    new (&log.forCallers) std::condition_variable();
    // The child has no writer: its lines are written by their calls until it opens a file of its own, which starts one unless the parent's was gone.
    if (log.writer != Writer::Gone) log.writer = Writer::None;
    log.holding = false;
}

#endif

std::string markedLevelName(State& log, const std::unique_lock<std::mutex>& lock, const char* category) {
    // A category spelled like a level would be taken for the level, as parseLine takes the upper-case one: said once, and written in parentheses, which spell none.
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
    // A file another tool wrote may end its lines in "\r\n".
    if (!text.empty() && text.back() == '\r') text.remove_suffix(1);

    // The bracketed fields at the front, up to four: time, suffix, category, level.
    constexpr size_t MAX_FIELDS = 4;

    std::array<std::string_view, MAX_FIELDS> fields;
    std::array<size_t, MAX_FIELDS>           after{};  // Where the text past each field starts.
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

    // A folder that cannot be made is why the file will not open, and its reason the one to give.
    std::error_code folderError;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), folderError);

    // Binary: a line ends in '\n' alone on every platform, as parseLine and a reader of the file expect.
    log.file.open(path, std::ios::app | std::ios::binary);
    if (!log.file.is_open()) {
        const std::string why  = folderError ? folderError.message() : std::strerror(errno);
        const std::string said = "Cannot open " + pathText(path) + " (" + why + ").";
        say(log, lock, Level::Warning, said);
        return false;
    }
    std::error_code absoluteError;
    std::error_code sizeError;

    // Absolute, so it still names the file once the program changes its working folder.
    log.path      = std::filesystem::absolute(path, absoluteError);
    log.runStart  = std::filesystem::file_size(path, sizeError);
    log.fileTakes = true;
    if (absoluteError) log.path = path;
    if (sizeError) log.runStart = 0;

    // The log's own trouble from before, such as a path that would not open, reaches the file that does.
    std::string waiting;
    waiting.swap(log.pending);

    // A last line a program ended at once cut short gets its end first, so this run's lines start lines of their own. A file with no size, a FIFO or a device, is not read.
    char last = '\n';
    if (log.runStart > 0) std::ifstream(path, std::ios::binary).seekg(-1, std::ios::end).get(last);
    const bool cut = last != '\n';
    if (cut) waiting.insert(waiting.begin(), '\n');
    if (!waiting.empty()) {
        const int refused = toFile(log, waiting);
        // Lines the file refused wait for the next, but the end it was to give a cut line, which is its own.
        if (refused != 0) log.pending.insert(0, waiting, cut ? 1 : 0);
        sayTrouble(log, lock, {refused, false});
    }
    // Past the end only once the file took it, so runStart names no byte the file lacks.
    if (cut && log.fileTakes) ++log.runStart;

    if (log.writer == Writer::None) startWriter(log, lock);
    return true;
}

void write(Level level, const char* suffix, const char* category, const char* format, ...) {
    State& log = state();
    if (level < log.level) return;

    // A caller may log between a failing call and reading why.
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

    // Room first, then the stamp: lines reach the queue in the order they are stamped.
    awaitRoom(log, lock);
    const std::string_view lineSuffix = (suffix && *suffix) ? suffix : std::string_view(log.suffix);
    const size_t before = log.queued.size();
    appendLines(log, lock, log.queued, level, lineSuffix, category, message);
    if (!writerTakes(log, lock)) {
        // No writer takes the line: the queue holds it alone, and it is written here.
        writeQueued(log, lock);
    } else {
        log.handed += log.queued.size() - before;
        log.forWriter.notify_one();

        // A line at Error or above is written before its call returns, after every line handed over before it.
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

    // A close that fails loses what the system had yet to write: said on the console, where lines go next.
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
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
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

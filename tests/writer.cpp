// Tests the writer thread: what a call waits for, and when a line is written.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if !defined(_WIN32)
    #include <csignal>
    #include <fcntl.h>
    #include <sched.h>
    #include <sys/stat.h>
    #include <sys/wait.h>
    #include <unistd.h>
#endif

#include "vkm_log/detail/format.h"
#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

// GCC and Clang each have their own way to say that ThreadSanitizer is built in.
#if defined(__SANITIZE_THREAD__)
    #define VKM_LOG_TEST_THREAD_SANITIZER
#elif defined(__has_feature)
    #if __has_feature(thread_sanitizer)
        #define VKM_LOG_TEST_THREAD_SANITIZER
    #endif
#endif

namespace {

namespace fs = std::filesystem;

using Vkm::Log::Level;
using Vkm::Test::readText;
using Vkm::Test::scratch;

int countOf(const std::string& text, const std::string& part) {
    int    count = 0;
    size_t at    = text.find(part);
    while (at != std::string::npos) {
        ++count;
        at = text.find(part, at + part.size());
    }
    return count;
}

void logEntries(int lines, int from = 0) {
    // Each line is at least 100 bytes long with its head, which the counts below rely on.
    const std::string padding(50, '.');
    for (int line = from; line < from + lines; ++line) {
        Vkm::Log::write(Level::Info, nullptr, nullptr, "%s entry %d", padding.c_str(), line);
    }
}

bool holdsInOrder(const std::string& text, int lines) {
    size_t at = 0;
    for (int line = 0; line < lines; ++line) {
        at = text.find(" entry " + std::to_string(line) + "\n", at);
        if (at == std::string::npos) return false;
    }
    return countOf(text, " entry ") == lines;
}

#if !defined(_WIN32)

constexpr int PIPE_BYTES   = 65536;                                                             ///< What each pipe here is made to hold. It is set, because pages of 64 KiB make the default 1 MiB.
constexpr int STUCK_LINES  = static_cast<int>(Vkm::Log::QUEUE_BYTES / 2 / 100);                 ///< Lines of about 100 bytes that fill half the queue, and more than a pipe.
constexpr int PAST_LINES   = STUCK_LINES + STUCK_LINES / 4;                                     ///< Such lines that are more than a pipe holds, and less than the queue does.
constexpr int WAITED_LINES = static_cast<int>(2 * (Vkm::Log::QUEUE_BYTES + PIPE_BYTES) / 100);  ///< Such lines that are more than the queue, the batch that the writer is writing and a pipe hold together.

static_assert(STUCK_LINES * 100 > PIPE_BYTES, "the lines that fill the pipe outgrow it");

constexpr int RAISED[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGSYS, SIGPIPE, SIGXFSZ, SIGTTOU};  ///< What a thread's own running raises, by a fault or a write.

std::string lastEntry(int lines) { return " entry " + std::to_string(lines - 1) + "\n"; }

bool makePipe(int (&ends)[2]) {
    return pipe(ends) == 0 && fcntl(ends[1], F_SETPIPE_SZ, PIPE_BYTES) == PIPE_BYTES;
}

int makeStuck(const fs::path& path) {
    // A FIFO takes only what a pipe holds until it is read.
    REQUIRE(mkfifo(path.c_str(), 0600) == 0);
    const int reader = open(path.c_str(), O_RDONLY | O_NONBLOCK);
    REQUIRE(reader >= 0);
    REQUIRE(fcntl(reader, F_SETPIPE_SZ, PIPE_BYTES) == PIPE_BYTES);
    return reader;
}

std::string readUntil(int reader, const std::string& last) {
    std::string text;
    const auto lastComes = [&] {
        char chunk[65536];
        while (text.find(last) == std::string::npos) {
            const ssize_t count = read(reader, chunk, sizeof(chunk));
            if (count <= 0) return false;
            text.append(chunk, static_cast<size_t>(count));
        }
        return true;
    };
    WAIT_FOR(lastComes());
    return text;
}

std::string wall() { return std::string(3 * PIPE_BYTES, '.'); }

std::vector<pid_t> threadIds(pid_t process = getpid()) {
    std::vector<pid_t> ids;
    for (const fs::directory_entry& entry : fs::directory_iterator("/proc/" + std::to_string(process) + "/task")) {
        ids.push_back(static_cast<pid_t>(std::stol(entry.path().filename().string())));
    }
    return ids;
}

std::string statusOf(pid_t thread, std::string_view field) {
    std::ifstream status("/proc/" + std::to_string(thread) + "/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind(field, 0) == 0) return line.substr(field.size());
    }
    return {};
}

// On Linux no thread of the log wakes by itself, so one that waits does so until the test does something.
bool atRest(pid_t process = getpid()) {
    // How often each thread has run so far, or nothing when one runs.
    const auto look = [process]() -> std::optional<std::string> {
        std::string runs;
        for (const pid_t thread : threadIds(process)) {
            if (thread == gettid()) continue;
            const std::string state = statusOf(thread, "State:\t");
            if (state.empty() || state[0] == 'R' || state[0] == 'D') return std::nullopt;
            runs += statusOf(thread, "voluntary_ctxt_switches:");
        }
        return runs;
    };
    // The threads are looked at one after the other, so only a second look that finds the same says that none ran between.
    const std::optional<std::string> first = look();
    return first && look() == first;
}

void logWall(const char* end) {
    // More than a pipe and its reader take at once, so the writer is held on it until it is read. It took the line alone, in a batch of its own.
    Vkm::Log::write(Level::Info, nullptr, nullptr, "%s%s", wall().c_str(), end);
    WAIT_FOR(atRest());
}

void forkOnce() {
    const pid_t child = fork();
    if (child == 0) _exit(0);
    waitpid(child, nullptr, 0);
}

pid_t openWithWriter(const fs::path& path) {
    const std::vector<pid_t> before = threadIds();
    if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) return 0;
    // No call waits for this line and nothing here asks for a flush, so once it is written the writer runs.
    const size_t from = static_cast<size_t>(Vkm::Log::runStart());
    Vkm::Log::write(Level::Info, nullptr, nullptr, "the writer runs");
    WAIT_FOR(readText(path).find("the writer runs", from) != std::string::npos);

    // The newest thread, because ThreadSanitizer starts one of its own with a program's first thread.
    pid_t writer = 0;
    for (const pid_t id : threadIds()) {
        if (std::find(before.begin(), before.end(), id) == before.end()) writer = std::max(writer, id);
    }
    return writer;
}

std::string logPastThePipe(int reader) {
    // A call that waited for the file would wait for good, because nothing reads it yet.
    logEntries(STUCK_LINES);
    WAIT_FOR(atRest());
    logEntries(PAST_LINES - STUCK_LINES, STUCK_LINES);
    return readUntil(reader, lastEntry(PAST_LINES));
}

int g_crashed = -1;  ///< The writing end of a pipe, where a test's crash handler says that it has begun.

void endAfterCrash(int) {
    const char begun = 'c';
    if (::write(g_crashed, &begun, 1) != 1) _exit(2);
    _exit(Vkm::Log::flushAtCrash() ? 0 : 1);
}

std::string readToEnd(int reader) {
    std::string text;
    char chunk[65536];
    ssize_t count = 0;
    while ((count = read(reader, chunk, sizeof(chunk))) > 0) text.append(chunk, static_cast<size_t>(count));
    return text;
}

#endif

} // namespace

TEST("a call that logs below Error does not wait for the file") {
#if defined(_WIN32)
    Vkm::Test::skip("no FIFO, a file that takes nothing until it is read");
#else
    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));

    CHECK(holdsInOrder(logPastThePipe(reader), PAST_LINES));
    close(reader);
#endif
}

TEST("a call at Error returns only once its line and every line before it are written") {
#if defined(_WIN32)
    Vkm::Test::skip("no FIFO, a file that takes nothing until it is read");
#else
    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    logWall(" first");

    std::atomic<bool> returned{false};
    std::thread caller([&returned] {
        Vkm::Log::write(Level::Error, nullptr, nullptr, "%s the error", wall().c_str());
        returned = true;
    });
    // The writer is held on the first line, and once that is read, on the error's line.
    WAIT_FOR(atRest());
    CHECK(!returned);
    std::string text = readUntil(reader, " first\n");
    WAIT_FOR(atRest());
    CHECK(!returned);
    text += readUntil(reader, " the error\n");
    caller.join();
    const size_t error = text.find("[ERROR] ");
    REQUIRE(text.find(" the error\n", error) != std::string::npos);
    CHECK(text.find(" first\n") < error);
    close(reader);
#endif
}

TEST("flush() returns only once every line before it is written") {
#if defined(_WIN32)
    Vkm::Test::skip("no FIFO, a file that takes nothing until it is read");
#else
    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    logWall(" first");
    Vkm::Log::write(Level::Info, nullptr, nullptr, "%s second", wall().c_str());

    std::atomic<bool> returned{false};
    std::thread caller([&returned] {
        Vkm::Log::flush();
        returned = true;
    });
    // The writer is held on the first line, and once that is read, on the second.
    WAIT_FOR(atRest());
    CHECK(!returned);
    std::string text = readUntil(reader, " first\n");
    WAIT_FOR(atRest());
    CHECK(!returned);
    text += readUntil(reader, " second\n");
    caller.join();
    const size_t second = text.find(" second\n");
    REQUIRE(second != std::string::npos);
    CHECK(text.find(" first\n") < second);
    close(reader);
#endif
}

TEST("a call waits for room when the queue is full, and no line is lost") {
#if defined(_WIN32)
    Vkm::Test::skip("no FIFO, a file that takes nothing until it is read");
#else
    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));

    std::atomic<bool> returned{false};
    std::thread caller([&returned] {
        logEntries(WAITED_LINES);
        returned = true;
    });
    WAIT_FOR(atRest());
    CHECK(!returned);
    const std::string text = readUntil(reader, lastEntry(WAITED_LINES));
    caller.join();
    CHECK(holdsInOrder(text, WAITED_LINES));
    CHECK(countOf(text, "[VKM-LOG] [WARNING] A log call waited for the writer") == 1);
    close(reader);
#endif
}

TEST("close() writes every waiting line before it closes the file") {
    const fs::path path = scratch() / "run.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    logEntries(2000);
    Vkm::Log::close();
    CHECK(holdsInOrder(readText(path), 2000));
}

TEST("a forked child writes its lines to its parent's file without a writer thread") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork");
#else
    constexpr int LINES = 100;

    const fs::path path = scratch() / "run.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    Vkm::Log::write(Level::Info, nullptr, nullptr, "from the parent, before");

    // inChild ends the child at once, so nothing writes its lines for it. A writer would show as one more thread.
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        const size_t alone = threadIds().size();
        forkOnce();
        logEntries(LINES);
        if (threadIds().size() != alone) std::_Exit(1);
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
    Vkm::Log::write(Level::Info, nullptr, nullptr, "from the parent, after");
    Vkm::Log::flush();

    const std::string text = readText(path);
    const size_t before    = text.find("[INFO] from the parent, before\n");
    const size_t after     = text.find("[INFO] from the parent, after\n");
    REQUIRE(before != std::string::npos);
    REQUIRE(after != std::string::npos);
    CHECK(holdsInOrder(text, LINES));
    CHECK(before < text.find(" entry 0\n"));
    CHECK(text.find(lastEntry(LINES)) < after);
#endif
}

TEST("a child forked while other threads log can log") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork");
#else
    constexpr int LOGGERS = 4;
    constexpr int FORKS   = 20;

    // The loggers' lines go nowhere, because they log without a limit while the children run.
    REQUIRE(Vkm::Log::open("/dev/null", "VKM-TESTS", Level::Info));
    std::fflush(stderr);
    const int console = dup(fileno(stderr));
    const int nowhere = open("/dev/null", O_WRONLY);
    dup2(nowhere, fileno(stderr));
    close(nowhere);

    std::atomic<bool> done{false};
    std::vector<std::thread> loggers;
    for (int logger = 0; logger < LOGGERS; ++logger) {
        loggers.emplace_back([&done] {
            while (!done) Vkm::Log::write(Level::Info, nullptr, nullptr, "logged");
        });
    }
    int returned = 0;
    for (int round = 0; round < FORKS && returned == round; ++round) {
        // A child that copied a mutex that a thread of its parent held would hang.
        const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
            Vkm::Log::write(Level::Error, nullptr, nullptr, "from the child");
        });
        if (ended == Vkm::Test::Ended::Returned) ++returned;
    }
    done = true;
    for (std::thread& logger : loggers) logger.join();
    Vkm::Log::close();
    dup2(console, fileno(stderr));
    close(console);
    CHECK(returned == FORKS);
#endif
}

TEST("a forked child that opens its own file gets its own writer thread") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork");
#elif defined(VKM_LOG_TEST_THREAD_SANITIZER)
    Vkm::Test::skip("ThreadSanitizer follows no thread started after a fork from a process with threads");
#else
    constexpr int WAITERS = 3;
    constexpr int FORKS   = 10;

    // With one processor, the threads that a fork wakes have seldom run by the time of the fork, so the child's log is a copy of one that threads wait on.
    cpu_set_t one;
    CPU_ZERO(&one);
    CPU_SET(sched_getcpu(), &one);
    REQUIRE(sched_setaffinity(0, sizeof(one), &one) == 0);

    // The waiters' lines go nowhere, because they log without a limit while the children run.
    const fs::path own = scratch() / "own.log";
    REQUIRE(Vkm::Log::open("/dev/null", "VKM-TESTS", Level::Info));
    std::fflush(stderr);
    const int console = dup(fileno(stderr));
    const int nowhere = open("/dev/null", O_WRONLY);
    dup2(nowhere, fileno(stderr));
    close(nowhere);

    // These threads wait for the log at nearly every moment, because their lines are at Error.
    std::atomic<bool> done{false};
    std::atomic<int>  waited{0};
    std::vector<std::thread> waiters;
    for (int waiter = 0; waiter < WAITERS; ++waiter) {
        waiters.emplace_back([&done, &waited] {
            Vkm::Log::write(Level::Error, nullptr, nullptr, "waited for");
            ++waited;
            while (!done) Vkm::Log::write(Level::Error, nullptr, nullptr, "waited for");
        });
    }
    WAIT_FOR(waited == WAITERS);

    int returned = 0;
    for (int round = 0; round < FORKS && returned == round; ++round) {
        const Vkm::Test::Ended ended = Vkm::Test::inChild([&own] {
            Vkm::Log::close();
            if (!Vkm::Log::open(own, "CHILD", Level::Info)) std::_Exit(1);
            // Its writer has begun once it waits for a line. Each call below then waits for the writer.
            WAIT_FOR(atRest());
            for (int line = 0; line < 100; ++line) {
                Vkm::Log::write(Level::Error, nullptr, nullptr, "entry %d", line);
            }
            // The thread that forked, and the child's own writer.
            if (threadIds().size() != 2) std::_Exit(2);
        });
        if (ended == Vkm::Test::Ended::Returned) ++returned;
    }
    done = true;
    for (std::thread& waiter : waiters) waiter.join();
    Vkm::Log::close();
    dup2(console, fileno(stderr));
    close(console);
    CHECK(returned == FORKS);
    CHECK(countOf(readText(own), " entry 99\n") == FORKS);
#endif
}

TEST("the writer thread blocks the signals sent to the program, and keeps its opener's setting for those that it raises itself") {
#if defined(_WIN32)
    Vkm::Test::skip("no signal mask");
#else
    const fs::path path = scratch() / "run.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&path] {
        // One signal that a write raises, which the writer must then block too, and one that is sent to the program.
        sigset_t starters;
        sigemptyset(&starters);
        sigaddset(&starters, SIGPIPE);
        sigaddset(&starters, SIGUSR2);
        pthread_sigmask(SIG_SETMASK, &starters, nullptr);
        const pid_t writer = openWithWriter(path);
        if (writer == 0) std::_Exit(1);

        sigset_t after;
        pthread_sigmask(SIG_SETMASK, nullptr, &after);
        const std::uint64_t writers = std::stoull(statusOf(writer, "SigBlk:"), nullptr, 16);
        for (int signal = 1; signal <= SIGRTMAX; ++signal) {
            // No thread can block the first two. Those between the classic signals and the real-time ones are the C library's own.
            if (signal == SIGKILL || signal == SIGSTOP || (signal > SIGSYS && signal < SIGRTMIN)) continue;
            const bool isRaised = std::find(std::begin(RAISED), std::end(RAISED), signal) != std::end(RAISED);
            const bool started  = sigismember(&starters, signal) == 1;
            const bool blocked  = ((writers >> (signal - 1)) & 1u) != 0;  // signal n is bit n - 1
            if (blocked != (isRaised ? started : true)) std::_Exit(2);
            if ((sigismember(&after, signal) == 1) != started) std::_Exit(3);
        }
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
#endif
}

TEST("close() on two threads at once returns to both only once the file is closed") {
    constexpr int ROUNDS = 50;

    const fs::path path = scratch() / "run.log";
    for (int round = 0; round < ROUNDS; ++round) {
        REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
        Vkm::Log::write(Level::Info, nullptr, nullptr, "round %d", round);
        std::atomic<bool> otherEnded{false};
        std::thread other([&otherEnded] {
            Vkm::Log::close();
            otherEnded = Vkm::Log::filePath().empty();
        });
        Vkm::Log::close();
        CHECK(Vkm::Log::filePath().empty());
        other.join();
        CHECK(otherEnded);
    }
    CHECK(countOf(readText(path), "[INFO] round ") == ROUNDS);
}

TEST("flushAtCrash() writes the lines that still waited when the program crashed") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork, and no console that takes nothing until it is read");
#else
    // Twice what the console's pipe holds, so the writer is held on it, and far less than the queue, so no call waits.
    constexpr int LINES = 2 * PIPE_BYTES / 100;

    const fs::path path = scratch() / "run.log";
    int console[2];
    int crashed[2];
    REQUIRE(makePipe(console));
    REQUIRE(pipe(crashed) == 0);
    const pid_t child = fork();
    if (child == 0) {
        close(console[0]);
        close(crashed[0]);
        dup2(console[1], fileno(stderr));
        g_crashed = crashed[1];
        struct sigaction crash{};
        crash.sa_handler = endAfterCrash;
        sigaction(SIGSEGV, &crash, nullptr);
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) _exit(2);
        logEntries(LINES);
        raise(SIGSEGV);
        _exit(3);
    }
    close(console[1]);
    close(crashed[1]);
    // Read only once the child has crashed, with its writer held on the console.
    char begun = 0;
    CHECK(read(crashed[0], &begun, 1) == 1);
    close(crashed[0]);
    const std::string shown = readToEnd(console[0]);
    close(console[0]);
    int status = 0;
    waitpid(child, &status, 0);
    CHECK(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
    CHECK(holdsInOrder(readText(path), LINES));
    CHECK(holdsInOrder(shown, LINES));
#endif
}

TEST("flushAtCrash() gives up after CRASH_WAIT when the writer is stuck") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork, and no console that takes nothing until it is read");
#else
    const fs::path path = scratch() / "run.log";
    int console[2];
    int verdict[2];
    REQUIRE(makePipe(console));
    REQUIRE(pipe(verdict) == 0);
    const pid_t child = fork();
    if (child == 0) {
        close(console[0]);
        close(verdict[0]);
        dup2(console[1], fileno(stderr));
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) _exit(2);
        logEntries(STUCK_LINES);
        const auto start   = std::chrono::steady_clock::now();
        const bool written = Vkm::Log::flushAtCrash();
        const auto took    = std::chrono::steady_clock::now() - start;
        // It must wait its whole time, because the writer may yet write.
        const char said    = written ? 'w' : (took >= Vkm::Log::CRASH_WAIT ? 'k' : 'l');
        if (::write(verdict[1], &said, 1) != 1) _exit(3);
        _exit(0);
    }
    close(console[1]);
    close(verdict[1]);
    // The verdict first, and then the console, so the child's writer is not left held as it ends.
    char said = 0;
    CHECK(read(verdict[0], &said, 1) == 1);
    readToEnd(console[0]);
    close(console[0]);
    close(verdict[0]);
    int status = 0;
    waitpid(child, &status, 0);
    CHECK(said == 'k');
    CHECK(WIFEXITED(status));
#endif
}

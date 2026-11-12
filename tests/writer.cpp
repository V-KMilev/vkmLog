// The writer thread: what a call waits for, and what is written when.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if !defined(_WIN32)
    #include <csignal>
    #include <fcntl.h>
    #include <poll.h>
    #include <sched.h>
    #include <sys/resource.h>
    #include <sys/stat.h>
    #include <sys/wait.h>
    #include <unistd.h>
#endif

#include "vkm_log/detail/format.h"
#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

// Defined where ThreadSanitizer is built in, as GCC and Clang each say it.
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
    // 100 bytes or more a line, its head included, as the counts below reckon.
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

constexpr int PIPE_BYTES   = 65536;                                                             ///< What each pipe here is made to hold: Linux's default with 4 KiB pages, set, as 64 KiB pages make it 1 MiB.
constexpr int STUCK_LINES  = static_cast<int>(Vkm::Log::QUEUE_BYTES / 2 / 100);                 ///< Lines of about 100 bytes that the queue holds with room to spare, and a pipe does not.
constexpr int WAITED_LINES = static_cast<int>(2 * (Vkm::Log::QUEUE_BYTES + PIPE_BYTES) / 100);  ///< More such lines than the queue, the lines the writer is writing and a pipe hold together.

static_assert(STUCK_LINES * 100 > PIPE_BYTES, "the lines that fill the pipe outgrow it");

constexpr int RAISED[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGSYS, SIGPIPE, SIGXFSZ, SIGTTOU};  ///< The signals a thread's own running raises, a fault's and a write's, which the writer leaves as its starter has them.

std::string lastEntry(int lines) { return " entry " + std::to_string(lines - 1) + "\n"; }

/// Make @p ends a pipe that holds PIPE_BYTES, whatever a pipe holds on this system; whether it did.
bool makePipe(int (&ends)[2]) {
    return pipe(ends) == 0 && fcntl(ends[1], F_SETPIPE_SZ, PIPE_BYTES) == PIPE_BYTES;
}

int makeStuck(const fs::path& path) {
    // A FIFO: the file takes only what a pipe holds until it is read.
    REQUIRE(mkfifo(path.c_str(), 0600) == 0);
    const int reader = open(path.c_str(), O_RDONLY | O_NONBLOCK);
    REQUIRE(reader >= 0);
    REQUIRE(fcntl(reader, F_SETPIPE_SZ, PIPE_BYTES) == PIPE_BYTES);
    return reader;
}

std::string readUntil(int reader, const std::string& last) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);

    std::string text;
    char chunk[65536];
    while (text.find(last) == std::string::npos && std::chrono::steady_clock::now() < deadline) {
        const ssize_t count = read(reader, chunk, sizeof(chunk));
        if (count > 0) {
            text.append(chunk, static_cast<size_t>(count));
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    return text;
}

bool comesTrue(const std::atomic<bool>& done) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!done && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return done;
}

std::string wall() { return std::string(3 * PIPE_BYTES, '.'); }

void logWall(const char* end) {
    // More than a pipe and its reader take at once: the writer is held on it until it is read.
    Vkm::Log::write(Level::Info, nullptr, nullptr, "%s%s", wall().c_str(), end);
    // Time for the writer to take the line alone, in a batch of its own, and be held on it.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

bool comesToRest(const std::atomic<int>& handed, int least) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    int seen = -1;
    while (std::chrono::steady_clock::now() < deadline) {
        // Stopped for a tenth of a second: the caller is held, however slowly it ran.
        if (handed == seen && seen > least) return true;
        seen = handed;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}

bool writtenSoon(const fs::path& path, const std::string& text) {
    const auto   deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    const size_t from     = static_cast<size_t>(Vkm::Log::runStart());
    const auto   holds    = [&] { return readText(path).find(text, from) != std::string::npos; };
    // No flush asked for: the writer writes on its own.
    while (!holds() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return holds();
}

void forkOnce() {
    const pid_t child = fork();
    if (child == 0) _exit(0);
    waitpid(child, nullptr, 0);
}

std::vector<pid_t> threadIds() {
    std::vector<pid_t> ids;
    for (const fs::directory_entry& entry : fs::directory_iterator("/proc/self/task")) {
        ids.push_back(static_cast<pid_t>(std::stol(entry.path().filename().string())));
    }
    return ids;
}

pid_t openWithWriter(const fs::path& path) {
    const std::vector<pid_t> before = threadIds();
    if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) return 0;
    // A line no call waited for, written: the writer runs, with the signal mask and the policy it was given; until then a caller may write in its place.
    Vkm::Log::write(Level::Info, nullptr, nullptr, "the writer runs");
    if (!writtenSoon(path, "the writer runs")) return 0;

    // The newest thread open() made: ThreadSanitizer starts one of its own with a program's first.
    pid_t writer = 0;
    for (const pid_t id : threadIds()) {
        if (std::find(before.begin(), before.end(), id) == before.end()) writer = std::max(writer, id);
    }
    return writer;
}

std::uint64_t blockedIn(pid_t id) {
    constexpr std::string_view FIELD = "SigBlk:";

    std::ifstream status("/proc/self/task/" + std::to_string(id) + "/status");
    std::string line;
    while (std::getline(status, line)) {
        // Signal n is bit n - 1.
        if (line.rfind(FIELD, 0) == 0) return std::stoull(line.substr(FIELD.size()), nullptr, 16);
    }
    return 0;
}

int endOnSignal(const fs::path& path, int signal, bool blocked) {
    const pid_t child = fork();
    if (child == 0) {
        // SIGXFSZ's end writes a core file but for this.
        const rlimit none{0, 0};
        setrlimit(RLIMIT_CORE, &none);

        sigset_t raised;
        sigemptyset(&raised);
        sigaddset(&raised, signal);
        std::signal(signal, SIG_DFL);
        pthread_sigmask(blocked ? SIG_BLOCK : SIG_UNBLOCK, &raised, nullptr);
        if (openWithWriter(path) == 0) _exit(1);

        if (signal == SIGPIPE) {
            int ends[2];
            if (pipe(ends) != 0) _exit(1);
            close(ends[0]);
            dup2(ends[1], fileno(stderr));
        } else {
            setrlimit(RLIMIT_FSIZE, &none);
        }
        Vkm::Log::write(Level::Info, nullptr, nullptr, "a line its write cannot take");
        Vkm::Log::flush();
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    return status;
}

void logPastThePipe(std::atomic<bool>& returned) {
    // More than the pipe holds in the first part, so the writer waits on the file; less than the queue holds in all, so no call waits on the writer.
    logEntries(STUCK_LINES);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    logEntries(STUCK_LINES / 4, STUCK_LINES);
    returned = true;
}

fs::path g_late;  ///< The file a test's exit handler opens, which takes no argument.

int g_crashed = -1;  ///< Where a test's crash handler says it has begun: a pipe's writing end.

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

TEST("a line below Error returns while the file takes nothing, and is in the file once it does") {
#if defined(_WIN32)
    Vkm::Test::skip("no FIFO, a file that takes nothing until it is read");
#else
    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));

    std::atomic<bool> returned{false};
    std::thread caller([&returned] { logPastThePipe(returned); });
    CHECK(comesTrue(returned));
    const std::string text = readUntil(reader, lastEntry(STUCK_LINES + STUCK_LINES / 4));
    caller.join();
    CHECK(holdsInOrder(text, STUCK_LINES + STUCK_LINES / 4));
    close(reader);
#endif
}

TEST("a line at Error returns once it is written, with every line handed over before it") {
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
    // Handed over while the writer is held on the first line; once that is read, the writer is held on the error's, and its call is too.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    std::string text = readUntil(reader, " first\n");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(!returned);
    text += readUntil(reader, " the error\n");
    CHECK(comesTrue(returned));
    caller.join();
    const size_t error = text.find("[ERROR] ");
    REQUIRE(text.find(" the error\n", error) != std::string::npos);
    CHECK(text.find(" first\n") < error);
    close(reader);
#endif
}

TEST("flush returns once every line handed over before it is written") {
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
    // Asked for while the writer is held on the first line; once that is read, the writer is held on the second, and the flush is too.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    std::string text = readUntil(reader, " first\n");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(!returned);
    text += readUntil(reader, " second\n");
    CHECK(comesTrue(returned));
    caller.join();
    const size_t second = text.find(" second\n");
    REQUIRE(second != std::string::npos);
    CHECK(text.find(" first\n") < second);
    close(reader);
#endif
}

TEST("a call that waits for its line waits for what the log says of writing it too") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork, and no FIFO, a file that takes nothing until it is read");
#else
    // Room in the file for two lines, and not for the log's word on the console that refused the second.
    constexpr int ROOM = 150;

    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    const int filler    = open(path.c_str(), O_WRONLY | O_NONBLOCK);
    REQUIRE(filler >= 0);
    const std::string fill(PIPE_BYTES - ROOM, '.');
    REQUIRE(::write(filler, fill.data(), fill.size()) == static_cast<ssize_t>(fill.size()));
    close(filler);

    int returned[2];
    REQUIRE(pipe(returned) == 0);
    const pid_t child = fork();
    if (child == 0) {
        close(returned[0]);
        int console[2];
        if (!makePipe(console)) _exit(2);
        dup2(console[1], fileno(stderr));
        std::signal(SIGPIPE, SIG_IGN);
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) _exit(2);

        // A line on the console no call waited for: the writer runs. Then the console's reader goes, and it refuses every line.
        Vkm::Log::write(Level::Info, nullptr, nullptr, "the writer runs");
        readUntil(console[0], "the writer runs\n");
        close(console[0]);
        Vkm::Log::write(Level::Error, nullptr, nullptr, "the line");
        const char mark = 'r';
        if (::write(returned[1], &mark, 1) != 1) _exit(3);
        _exit(0);
    }
    close(returned[1]);
    // The line is in the file; the log's word on the console that refused it waits for room there, and so does the call.
    pollfd done{returned[0], POLLIN, 0};
    CHECK(poll(&done, 1, 200) == 0);
    const std::string text = readUntil(reader, "Cannot write to the console; lines go to the file alone.\n");
    char mark = 0;
    CHECK(read(returned[0], &mark, 1) == 1);
    close(returned[0]);
    close(reader);
    int status = 0;
    waitpid(child, &status, 0);
    CHECK(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
    CHECK(text.find("[ERROR] the line\n") < text.find("[VKM-LOG] [ERROR] Cannot write to the console"));
#endif
}

TEST("a call that finds the queue full waits for room, no line is lost, and the log says so once") {
#if defined(_WIN32)
    Vkm::Test::skip("no FIFO, a file that takes nothing until it is read");
#else
    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));

    std::atomic<int>  handed{0};
    std::atomic<bool> returned{false};
    std::thread caller([&handed, &returned] {
        for (int line = 0; line < WAITED_LINES; ++line) {
            logEntries(1, line);
            ++handed;
        }
        returned = true;
    });
    CHECK(comesToRest(handed, STUCK_LINES));
    CHECK(!returned);
    const std::string text = readUntil(reader, lastEntry(WAITED_LINES));
    CHECK(comesTrue(returned));
    caller.join();
    CHECK(holdsInOrder(text, WAITED_LINES));
    CHECK(countOf(text, "[VKM-LOG] [WARNING] A log call waited for the writer") == 1);
    close(reader);
#endif
}

TEST("close writes every line handed over before it ends the file") {
    const fs::path path = scratch() / "run.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    logEntries(2000);
    Vkm::Log::close();
    CHECK(holdsInOrder(readText(path), 2000));
}

TEST("a forked child writes each line by its call, to its parent's file, though it forks in its turn") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork");
#else
    constexpr int LINES = 100;

    const fs::path path = scratch() / "run.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    Vkm::Log::write(Level::Info, nullptr, nullptr, "from the parent, before");

    // The child is ended at once, as inChild ends it: nothing writes a line of its for it. A writer would be one thread more.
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

TEST("after a fork the parent's lines are still the writer's: they return while the file takes nothing") {
#if defined(_WIN32)
    Vkm::Test::skip("no FIFO, a file that takes nothing until it is read");
#else
    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    forkOnce();

    std::atomic<bool> returned{false};
    std::thread caller([&returned] { logPastThePipe(returned); });
    CHECK(comesTrue(returned));
    const std::string text = readUntil(reader, lastEntry(STUCK_LINES + STUCK_LINES / 4));
    caller.join();
    CHECK(holdsInOrder(text, STUCK_LINES + STUCK_LINES / 4));
    close(reader);
#endif
}

TEST("a fork while another thread closes the file waits for the close, and the child opens its own file") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork");
#elif defined(VKM_LOG_TEST_THREAD_SANITIZER)
    Vkm::Test::skip("ThreadSanitizer follows no thread started after a fork from a process with threads");
#else
    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));

    // More than the pipe holds, so the writer waits on the file, and the close on the writer, until the lines are read.
    logEntries(STUCK_LINES);
    std::thread closer([] { Vkm::Log::close(); });
    std::thread drainer([reader] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        readUntil(reader, lastEntry(STUCK_LINES));
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    const fs::path own = scratch() / "own.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&own] {
        // A child that hangs is ended. Its close ends the file it was born with, if the fork came before the other thread's close.
        alarm(5);
        Vkm::Log::close();
        if (!Vkm::Log::open(own, "CHILD", Level::Info)) std::_Exit(1);
        Vkm::Log::write(Level::Error, nullptr, nullptr, "from the child");
    });
    drainer.join();
    closer.join();
    CHECK(ended == Vkm::Test::Ended::Returned);
    CHECK(readText(own).find("[ERROR] from the child\n") != std::string::npos);
    close(reader);
#endif
}

TEST("a fork while other threads log gives the child a log it can use") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork");
#else
    constexpr int LOGGERS = 4;
    constexpr int FORKS   = 20;

    // The loggers' lines, as many as they log while the children run, go nowhere: only how the children end is read.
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
        // A child that hangs, as on a mutex a thread of its parent held, is ended.
        const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
            alarm(5);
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

TEST("a writer thread that will not start is said, and each line is written by its call") {
#if defined(_WIN32)
    Vkm::Test::skip("no limit on a user's threads to set");
#else
    if (geteuid() == 0) Vkm::Test::skip("the limit on a user's threads does not hold root");

    const fs::path path = scratch() / "run.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&path] {
        const rlimit none{0, 0};
        setrlimit(RLIMIT_NPROC, &none);
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) std::exit(1);
        Vkm::Log::write(Level::Info, nullptr, nullptr, "by its call");
    });
    CHECK(ended == Vkm::Test::Ended::Returned);

    const std::string text = readText(path);
    CHECK(text.find("[VKM-LOG] [WARNING] Cannot start the log's writer thread (") != std::string::npos);
    CHECK(text.find("[VKM-TESTS] [INFO] by its call\n") != std::string::npos);
#endif
}

TEST("a forked child that opens its own file has its own writer, whatever its parent's threads waited for") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork");
#elif defined(VKM_LOG_TEST_THREAD_SANITIZER)
    Vkm::Test::skip("ThreadSanitizer follows no thread started after a fork from a process with threads");
#else
    constexpr int WAITERS = 3;
    constexpr int FORKS   = 10;

    // One processor for this process: a thread the fork's preparation wakes has seldom run by the time the fork copies it as it waits.
    cpu_set_t one;
    CPU_ZERO(&one);
    CPU_SET(sched_getcpu(), &one);
    REQUIRE(sched_setaffinity(0, sizeof(one), &one) == 0);

    // The waiters' lines, as many as they log while the children run, go nowhere: only the children's file is read.
    const fs::path own = scratch() / "own.log";
    REQUIRE(Vkm::Log::open("/dev/null", "VKM-TESTS", Level::Info));
    std::fflush(stderr);
    const int console = dup(fileno(stderr));
    const int nowhere = open("/dev/null", O_WRONLY);
    dup2(nowhere, fileno(stderr));
    close(nowhere);

    // Threads that wait on the log at nearly every moment: each of their lines is at Error.
    std::atomic<bool> done{false};
    std::vector<std::thread> waiters;
    for (int waiter = 0; waiter < WAITERS; ++waiter) {
        waiters.emplace_back([&done] {
            while (!done) Vkm::Log::write(Level::Error, nullptr, nullptr, "waited for");
        });
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    int returned = 0;
    for (int round = 0; round < FORKS && returned == round; ++round) {
        const Vkm::Test::Ended ended = Vkm::Test::inChild([&own] {
            // A child that hangs is ended.
            alarm(5);
            Vkm::Log::close();
            if (!Vkm::Log::open(own, "CHILD", Level::Info)) std::_Exit(1);
            // Long enough for its writer's thread to run, so each call below waits for it and it wakes each.
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            for (int line = 0; line < 100; ++line) {
                Vkm::Log::write(Level::Error, nullptr, nullptr, "entry %d", line);
            }
            // A forked child has the one thread that forked, and now its writer.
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

TEST("a write that raises SIGPIPE or SIGXFSZ ends the program, unless the thread that opened the log blocks the signal") {
#if defined(_WIN32)
    Vkm::Test::skip("no SIGPIPE or SIGXFSZ");
#else
    for (const int signal : {SIGPIPE, SIGXFSZ}) {
        const std::string name = std::to_string(signal);
        const int alone = endOnSignal(scratch() / (name + "-alone.log"), signal, false);
        CHECK(WIFSIGNALED(alone));
        CHECK(WTERMSIG(alone) == signal);

        const int blocked = endOnSignal(scratch() / (name + "-blocked.log"), signal, true);
        CHECK(WIFEXITED(blocked));
        CHECK(WEXITSTATUS(blocked) == 0);
    }
    const std::string noReader = readText(scratch() / (std::to_string(SIGPIPE) + "-blocked.log"));
    CHECK(noReader.find("[VKM-LOG] [ERROR] Cannot write to the console") != std::string::npos);
#endif
}

TEST("the writer blocks signals sent to the program, and leaves those it raises as the thread that opened the log has them") {
#if defined(_WIN32)
    Vkm::Test::skip("no signal mask");
#else
    const fs::path path = scratch() / "run.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&path] {
        // The thread that opens the log blocks one signal a write raises, which the writer then blocks too, and one sent to the program.
        sigset_t starters;
        sigemptyset(&starters);
        sigaddset(&starters, SIGPIPE);
        sigaddset(&starters, SIGUSR2);
        pthread_sigmask(SIG_SETMASK, &starters, nullptr);
        const pid_t writer = openWithWriter(path);
        if (writer == 0) std::_Exit(1);

        sigset_t after;
        pthread_sigmask(SIG_SETMASK, nullptr, &after);
        const std::uint64_t writers = blockedIn(writer);
        for (int signal = 1; signal <= SIGRTMAX; ++signal) {
            // Those no thread blocks, and the C library's own between the classic signals and the real-time ones.
            if (signal == SIGKILL || signal == SIGSTOP || (signal > SIGSYS && signal < SIGRTMIN)) continue;
            const bool isRaised = std::find(std::begin(RAISED), std::end(RAISED), signal) != std::end(RAISED);
            const bool started  = sigismember(&starters, signal) == 1;
            const bool blocked  = ((writers >> (signal - 1)) & 1u) != 0;
            if (blocked != (isRaised ? started : true)) std::_Exit(2);
            if ((sigismember(&after, signal) == 1) != started) std::_Exit(3);
        }
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
#endif
}

TEST("on Linux the writer is a batch thread, but where the thread that started it is held idle") {
#if defined(_WIN32)
    Vkm::Test::skip("no batch policy");
#else
    const pid_t writer = openWithWriter(scratch() / "run.log");
    REQUIRE(writer != 0);
    // A suite run at the idle policy may give the writer no way out of it.
    const int  policy   = sched_getscheduler(writer);
    const int  starters = sched_getscheduler(0) & ~SCHED_RESET_ON_FORK;
    const bool heldIdle = policy == SCHED_IDLE && starters == SCHED_IDLE;
    CHECK(policy == (heldIdle ? SCHED_IDLE : SCHED_BATCH));
#endif
}

TEST("a file opened once the program is ending gets no writer: a line to it is written by its call") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork");
#else
    g_late = scratch() / "late.log";
    const fs::path path = scratch() / "run.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&path] {
        // Registered before the log is first used, so it runs after the log's own, which leaves the writer idle for good; the program is ended at once after its line, sooner than a writer would have written it.
        std::atexit([] {
            Vkm::Log::close();
            if (!Vkm::Log::open(g_late, "VKM-TESTS", Level::Info)) _exit(1);
            Vkm::Log::write(Level::Info, nullptr, nullptr, "logged late");
            _exit(0);
        });
        Vkm::Log::open(path, "VKM-TESTS", Level::Info);
        std::exit(0);
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
    CHECK(readText(g_late).find("[INFO] logged late\n") != std::string::npos);
#endif
}

TEST("close from two threads at once: each returns with the file ended, and every line in it") {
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

TEST("in a steady run a line takes nothing from the heap, but a message past its call's own space") {
#if defined(_WIN32)
    Vkm::Test::skip("the count of allocations does not see into a DLL");
#else
    REQUIRE(Vkm::Log::open(scratch() / "run.log", "VKM-TESTS", Level::Info));
    // The longest message its call's own space holds, with its end, and one a character longer.
    const std::string fitting(Vkm::Log::MESSAGE_SPACE - 1, 'x');
    const std::string longer(Vkm::Log::MESSAGE_SPACE, 'x');
    // A steady run: the first line makes what the log's first write keeps, as the time zone the C library loads at its first stamp.
    Vkm::Log::write(Level::Info, nullptr, "CORE", "%s", longer.c_str());
    Vkm::Log::flush();

    const std::uint64_t before = Vkm::Test::allocations();
    for (int line = 0; line < 100; ++line) {
        Vkm::Log::write(Level::Info, nullptr, "CORE", "entry %d of %s", line, "a hundred");
    }
    for (int line = 0; line < 10; ++line) Vkm::Log::write(Level::Info, nullptr, "CORE", "%s", fitting.c_str());
    Vkm::Log::flush();
    const std::uint64_t between = Vkm::Test::allocations();
    for (int line = 0; line < 10; ++line) Vkm::Log::write(Level::Info, nullptr, "CORE", "%s", longer.c_str());
    Vkm::Log::flush();
    const std::uint64_t after = Vkm::Test::allocations();

    CHECK(between - before == 0u);
    CHECK(after - between == 10u);
#endif
}

TEST("the writer is started once: a close and another open start no other thread") {
#if defined(_WIN32)
    Vkm::Test::skip("no list of a process's threads to read");
#else
    REQUIRE(openWithWriter(scratch() / "run.log") != 0);
    const size_t threads = threadIds().size();
    Vkm::Log::close();
    REQUIRE(Vkm::Log::open(scratch() / "next.log", "VKM-TESTS", Level::Info));
    Vkm::Log::write(Level::Error, nullptr, nullptr, "to the next file");
    CHECK(threadIds().size() == threads);
    CHECK(readText(scratch() / "next.log").find("[ERROR] to the next file\n") != std::string::npos);
#endif
}

TEST("a line logged while another thread closes the file waits for the close, and reaches the console, not the closed file") {
#if defined(_WIN32)
    Vkm::Test::skip("no FIFO, a file that takes nothing until it is read");
#else
    const fs::path path = scratch() / "stuck.log";
    const int reader    = makeStuck(path);
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));

    // More than the pipe holds, so the writer waits on the file, and the close on the writer, until the lines are read.
    logEntries(STUCK_LINES);
    std::thread closer([] { Vkm::Log::close(); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    std::atomic<bool> returned{false};
    std::thread caller([&returned] {
        Vkm::Log::write(Level::Info, nullptr, nullptr, "during the close");
        returned = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(!returned);

    std::string text = readUntil(reader, lastEntry(STUCK_LINES));
    closer.join();
    caller.join();
    CHECK(returned);
    // The file is closed: what is left in the FIFO, to its end.
    text += readToEnd(reader);
    CHECK(holdsInOrder(text, STUCK_LINES));
    CHECK(text.find("during the close") == std::string::npos);
    close(reader);
#endif
}

TEST("open waits for the writer to write what it has, so lines logged before it never reach the file it opens") {
#if defined(_WIN32)
    Vkm::Test::skip("no fork, and no console that takes nothing until it is read");
#else
    // Twice what the console's pipe holds, so the writer is held on it.
    constexpr int LINES = 2 * PIPE_BYTES / 100;

    const fs::path next = scratch() / "next.log";
    int console[2];
    REQUIRE(makePipe(console));
    const pid_t child = fork();
    if (child == 0) {
        close(console[0]);
        dup2(console[1], fileno(stderr));
        if (!Vkm::Log::open(scratch() / "run.log", "VKM-TESTS", Level::Info)) _exit(2);
        Vkm::Log::close();
        // For the console alone, which takes them only once it is read.
        logEntries(LINES);
        if (!Vkm::Log::open(next, "VKM-TESTS", Level::Info)) _exit(2);
        Vkm::Log::write(Level::Error, nullptr, nullptr, "after open");
        _exit(0);
    }
    close(console[1]);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const std::string shown = readToEnd(console[0]);
    close(console[0]);
    int status = 0;
    waitpid(child, &status, 0);
    CHECK(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
    CHECK(holdsInOrder(shown, LINES));
    const std::string text = readText(next);
    CHECK(text.find(" entry ") == std::string::npos);
    CHECK(text.find("[ERROR] after open\n") != std::string::npos);
#endif
}

TEST("flushAtCrash, called by a crash handler, keeps the lines handed over before the crash though the writer was behind") {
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
    // The console is read only once the child has crashed, its writer held on it.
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

TEST("flushAtCrash gives up at its second where the writer cannot write, and says so") {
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
        // Its whole second, as the writer may yet write, and no more than as long again for the scheduler.
        const bool bound   = took >= std::chrono::seconds(1) && took < std::chrono::seconds(2);
        const char said    = written ? 'w' : (bound ? 'k' : 'l');
        if (::write(verdict[1], &said, 1) != 1) _exit(3);
        _exit(0);
    }
    close(console[1]);
    close(verdict[1]);
    // Read only once the child has said, then the console, so its writer is not left held as it ends.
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

// open and the file it writes: where the lines go when it opens, and when it will not.

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <functional>
#include <string>

#if defined(_WIN32)
    #include <io.h>
#else
    #include <fcntl.h>
    #include <sys/resource.h>
    #include <sys/socket.h>
    #include <unistd.h>
#endif

#include "vkm_log/assert.h"
#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

namespace {

namespace fs = std::filesystem;

using Vkm::Log::Level;
using Vkm::Test::readText;
using Vkm::Test::scratch;

std::string consoleOf(const std::function<void()>& body) {
    const fs::path captured = scratch() / "console.txt";
    Vkm::Log::flush();
    std::fflush(stderr);
#if defined(_WIN32)
    const int saved = _dup(_fileno(stderr));
    FILE* file = std::fopen(captured.string().c_str(), "wb");
    _dup2(_fileno(file), _fileno(stderr));
    body();
    Vkm::Log::flush();
    std::fflush(stderr);
    _dup2(saved, _fileno(stderr));
    _close(saved);
#else
    const int saved = dup(fileno(stderr));
    FILE* file = std::fopen(captured.string().c_str(), "wb");
    dup2(fileno(file), fileno(stderr));
    body();
    Vkm::Log::flush();
    std::fflush(stderr);
    dup2(saved, fileno(stderr));
    close(saved);
#endif
    std::fclose(file);
    return readText(captured);
}

std::string fileText(const fs::path& path) {
    Vkm::Log::flush();
    return readText(path);
}

} // namespace

TEST("before open, a line reaches the console alone, at Info and up, with an empty suffix") {
    const std::string console = consoleOf([] {
        Vkm::Log::write(Level::Debug, nullptr, nullptr, "too quiet");
        Vkm::Log::write(Level::Info, nullptr, "CORE", "heard");
    });
    CHECK(console.find("quiet") == std::string::npos);
    CHECK(console.find("] [] [CORE] [INFO] heard\n") != std::string::npos);
    CHECK(Vkm::Log::filePath().empty());
}

TEST("open makes the log's missing folders, answers true, and the new file's run starts at its first byte") {
    const fs::path path = scratch() / "a" / "b" / "run.log";
    CHECK(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    CHECK(Vkm::Log::filePath() == path);
    CHECK(Vkm::Log::runStart() == 0u);

    Vkm::Log::write(Level::Info, nullptr, nullptr, "first");
    CHECK(fileText(path).find("first") != std::string::npos);
}

TEST("a failed open answers false, says why on the console, and logs there alone with its suffix and level") {
    // A folder under a regular file cannot be made.
    Vkm::Test::writeText(scratch() / "file", "x");
    const fs::path path = scratch() / "file" / "sub" / "run.log";

    bool opened = true;
    const std::string console = consoleOf([&] {
        opened = Vkm::Log::open(path, "VKM-TESTS", Level::Debug);
        Vkm::Log::write(Level::Debug, nullptr, nullptr, "still heard");
    });
    CHECK(!opened);
    CHECK(Vkm::Log::filePath().empty());
    CHECK(console.find("[VKM-LOG] [WARNING] Cannot open " + path.string() + " (") != std::string::npos);
    CHECK(console.find("[VKM-TESTS] [DEBUG] still heard") != std::string::npos);
    CHECK(!fs::exists(path));
}

TEST("open in a folder it may not make says why: the folder's reason, not the file's") {
    const fs::path locked = scratch() / "locked";
    fs::create_directory(locked);
    fs::permissions(locked, fs::perms::owner_read | fs::perms::owner_exec);
    std::error_code probeError;
    const bool writable = fs::create_directory(locked / "probe", probeError);
    if (writable) {
        fs::permissions(locked, fs::perms::owner_all);
        Vkm::Test::skip("this user makes folders in a read-only one");
    }

    const fs::path path = locked / "sub" / "run.log";
    const std::string console = consoleOf([&] { CHECK(!Vkm::Log::open(path, "VKM-TESTS", Level::Info)); });
    fs::permissions(locked, fs::perms::owner_all);
    const std::string said = "Cannot open " + path.string() + " (" + probeError.message() + ").";
    CHECK(console.find(said) != std::string::npos);
}

TEST("the log's own trouble from before a file opens reaches the first file that does, once") {
    Vkm::Test::writeText(scratch() / "file", "x");
    const fs::path refused = scratch() / "file" / "run.log";
    const fs::path path    = scratch() / "run.log";
    consoleOf([&] { CHECK(!Vkm::Log::open(refused, "VKM-TESTS", Level::Info)); });
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    Vkm::Log::write(Level::Info, nullptr, nullptr, "after");

    const std::string text = fileText(path);
    const std::string said = "[VKM-LOG] [WARNING] Cannot open " + refused.string();
    const size_t at = text.find(said);
    CHECK(at != std::string::npos);
    CHECK(text.find(said, at + 1) == std::string::npos);
    CHECK(text.find("[INFO] after") > at);

    const fs::path next = scratch() / "next.log";
    Vkm::Log::close();
    REQUIRE(Vkm::Log::open(next, "VKM-TESTS", Level::Info));
    CHECK(fileText(next).find("Cannot open") == std::string::npos);
}

TEST("the log's own lines held for a file that refuses them reach the next file opened") {
#if !defined(__linux__)
    Vkm::Test::skip("no file size limit, a file that refuses what grows it");
#else
    Vkm::Test::writeText(scratch() / "file", "x");
    const fs::path refused = scratch() / "file" / "run.log";
    const fs::path capped  = scratch() / "capped.log";
    const fs::path path    = scratch() / "run.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&] {
        if (Vkm::Log::open(refused, "VKM-TESTS", Level::Info)) std::_Exit(1);
        // The capped file takes nothing, as on a full disk; the signal such a write raises is ignored.
        rlimit limit{};
        getrlimit(RLIMIT_FSIZE, &limit);
        const rlimit none{0, limit.rlim_max};
        setrlimit(RLIMIT_FSIZE, &none);
        std::signal(SIGXFSZ, SIG_IGN);
        if (!Vkm::Log::open(capped, "VKM-TESTS", Level::Info)) std::_Exit(1);
        setrlimit(RLIMIT_FSIZE, &limit);
        Vkm::Log::close();
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) std::_Exit(1);
        Vkm::Log::flush();
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
    const std::string text        = readText(path);
    const std::string cannotOpen  = "[VKM-LOG] [WARNING] Cannot open " + refused.string();
    const std::string cannotWrite = "[VKM-LOG] [ERROR] Cannot write to " + fs::absolute(capped).string();
    CHECK(text.find(cannotOpen) != std::string::npos);
    CHECK(text.find(cannotWrite) != std::string::npos);
#endif
}

TEST("after open fails, open with a writable path answers true and its file takes the next line") {
    Vkm::Test::writeText(scratch() / "file", "x");
    CHECK(!Vkm::Log::open(scratch() / "file" / "run.log", "VKM-TESTS", Level::Info));

    const fs::path path = scratch() / "run.log";
    CHECK(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    CHECK(Vkm::Log::filePath() == path);
    Vkm::Log::write(Level::Info, nullptr, nullptr, "the next line");
    CHECK(fileText(path).find("[INFO] the next line") != std::string::npos);
}

TEST("after open succeeds, a second open answers false and the first file keeps taking lines") {
    const fs::path first  = scratch() / "first.log";
    const fs::path second = scratch() / "second.log";
    REQUIRE(Vkm::Log::open(first, "VKM-TESTS", Level::Info));
    CHECK(!Vkm::Log::open(second, "OTHER", Level::Debug));

    CHECK(Vkm::Log::filePath() == first);
    Vkm::Log::write(Level::Info, nullptr, nullptr, "kept");
    Vkm::Log::write(Level::Debug, nullptr, nullptr, "below the first open's level");
    CHECK(fileText(first).find("[VKM-LOG] [WARNING] open is refused") != std::string::npos);
    CHECK(fileText(first).find("[VKM-TESTS] [INFO] kept") != std::string::npos);
    CHECK(fileText(first).find("below") == std::string::npos);
    CHECK(!fs::exists(second));
}

TEST("a path the system's code page cannot spell is said in UTF-8, and open still answers") {
    const fs::path first = scratch() / Vkm::Test::utf8Path("wide_\xE4\xB8\xAD") / "run.log";
    REQUIRE(Vkm::Log::open(first, "VKM-TESTS", Level::Info));
    CHECK(!Vkm::Log::open(scratch() / "second.log", "VKM-TESTS", Level::Info));

    const std::string text = Vkm::Test::utf8Text(fs::absolute(first));
    const std::string said = "open is refused: the log already opened " + text + ".";
    CHECK(fileText(first).find(said) != std::string::npos);
}

TEST("the log's own lines are written whatever level open was given") {
    const fs::path path = scratch() / "run.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Fatal));
    CHECK(!Vkm::Log::open(scratch() / "other.log", "VKM-TESTS", Level::Fatal));
    const std::string refused = "[VKM-LOG] [WARNING] open is refused: the log already opened "
        + path.string() + ".";
    CHECK(fileText(path).find(refused) != std::string::npos);
}

TEST("filePath is absolute, so it names the file after the program changes its working folder") {
    const fs::path before = fs::current_path();
    fs::create_directory(scratch() / "elsewhere");
    fs::current_path(scratch());
    const bool opened = Vkm::Log::open("logs/run.log", "VKM-TESTS", Level::Info);
    fs::current_path(scratch() / "elsewhere");
    Vkm::Log::write(Level::Info, nullptr, nullptr, "found");
    const fs::path path = Vkm::Log::filePath();
    fs::current_path(before);

    REQUIRE(opened);
    CHECK(path.is_absolute());
    CHECK(fileText(path).find("[INFO] found") != std::string::npos);
}

TEST("close ends the file: later lines reach the console alone, the file can go, and another file may be opened") {
    const fs::path first  = scratch() / "first.log";
    const fs::path second = scratch() / "second.log";
    Vkm::Test::writeText(first, "[2026-01-01 00:00:00.000] [OLD] [INFO] an earlier run\n");
    REQUIRE(Vkm::Log::open(first, "VKM-TESTS", Level::Warning));
    REQUIRE(Vkm::Log::runStart() > 0u);
    Vkm::Log::write(Level::Warning, nullptr, nullptr, "before");
    Vkm::Log::close();
    CHECK(Vkm::Log::filePath().empty());
    CHECK(Vkm::Log::runStart() == 0u);

    const std::string console = consoleOf([] {
        Vkm::Log::write(Level::Warning, nullptr, nullptr, "after");
        Vkm::Log::write(Level::Info, nullptr, nullptr, "below open's level");
    });
    CHECK(console.find("[VKM-TESTS] [WARNING] after") != std::string::npos);
    CHECK(console.find("below") == std::string::npos);
    CHECK(fileText(first).find("before") != std::string::npos);
    CHECK(fileText(first).find("after") == std::string::npos);
    CHECK(fs::remove(first));

    REQUIRE(Vkm::Log::open(second, "VKM-TESTS", Level::Info));
    Vkm::Log::write(Level::Info, nullptr, nullptr, "next");
    CHECK(fileText(second).find("[VKM-TESTS] [INFO] next") != std::string::npos);
}

TEST("runStart is the size at open of a file whose last line ended, so a reader starting there reads the lines since then alone") {
    const fs::path path = scratch() / "run.log";
    const std::string earlier = "[2026-01-01 00:00:00.000] [OLD] [INFO] an earlier run\n";
    Vkm::Test::writeText(path, earlier);

    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    CHECK(Vkm::Log::runStart() == earlier.size());
    Vkm::Log::write(Level::Info, nullptr, nullptr, "this run");

    const std::string text = fileText(path);
    REQUIRE(text.size() > earlier.size());
    CHECK(text.substr(0, earlier.size()) == earlier);
    const std::string thisRun = text.substr(Vkm::Log::runStart());
    CHECK(thisRun.find("earlier") == std::string::npos);
    CHECK(thisRun.find("[VKM-TESTS] [INFO] this run") == 26u);
}

TEST("open ends a last line a program ended at once cut short, so this run's lines, the log's own held ones first, start at runStart on lines of their own") {
    Vkm::Test::writeText(scratch() / "file", "x");
    const fs::path refused = scratch() / "file" / "run.log";
    const fs::path path    = scratch() / "run.log";
    const std::string cut  = "[2026-01-01 00:00:00.000] [OLD] [INFO] an earlier run, cut sh";
    Vkm::Test::writeText(path, cut);
    consoleOf([&] { CHECK(!Vkm::Log::open(refused, "VKM-TESTS", Level::Info)); });

    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    CHECK(Vkm::Log::runStart() == cut.size() + 1);
    Vkm::Log::write(Level::Info, nullptr, nullptr, "this run");

    const std::string text = fileText(path);
    CHECK(text.substr(0, cut.size() + 1) == cut + "\n");
    const std::string thisRun = text.substr(cut.size() + 1);
    CHECK(thisRun.find("[VKM-LOG] [WARNING] Cannot open " + refused.string()) == 26u);
    CHECK(thisRun.find("[VKM-TESTS] [INFO] this run") == thisRun.find('\n') + 1 + 26);
}

TEST("a cut last line's end that the file refuses moves runStart nowhere, so it names no byte the file lacks") {
#if !defined(__linux__)
    Vkm::Test::skip("no file size limit, a file that refuses what grows it");
#else
    const fs::path    path = scratch() / "run.log";
    const std::string cut  = "[2026-01-01 00:00:00.000] [OLD] [INFO] an earlier run, cut sh";
    Vkm::Test::writeText(path, cut);
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&path, &cut] {
        // The file takes nothing past its size, as on a full disk; the signal such a write raises is ignored.
        const rlimit limit{cut.size(), cut.size()};
        setrlimit(RLIMIT_FSIZE, &limit);
        std::signal(SIGXFSZ, SIG_IGN);
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) std::_Exit(1);
        if (Vkm::Log::runStart() != cut.size()) std::_Exit(1);
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
    CHECK(readText(path) == cut);
#endif
}

TEST("a file that will not take a line is said on the console once, and every line still goes there") {
#if !defined(__linux__)
    Vkm::Test::skip("no /dev/full, a file every write to fails");
#else
    REQUIRE(Vkm::Log::open("/dev/full", "VKM-TESTS", Level::Info));
    const std::string console = consoleOf([] {
        Vkm::Log::write(Level::Info, nullptr, nullptr, "first");
        Vkm::Log::write(Level::Info, nullptr, nullptr, "second");
    });
    CHECK(console.find("[INFO] first") != std::string::npos);
    CHECK(console.find("[INFO] second") != std::string::npos);
    const std::string cannot = "[VKM-LOG] [ERROR] Cannot write to /dev/full ("
        + std::string(std::strerror(ENOSPC)) + ")";
    const size_t said = console.find(cannot);
    CHECK(said != std::string::npos);
    CHECK(console.find(cannot, said + 1) == std::string::npos);
    // The log keeps the file it opened, so a second open is still refused.
    CHECK(!Vkm::Log::open(scratch() / "other.log", "VKM-TESTS", Level::Info));
#endif
}

TEST("a log call leaves errno as its caller had it, even when its own write fails") {
#if !defined(__linux__)
    Vkm::Test::skip("no /dev/full, a file every write to fails");
#else
    // With no file open the call writes its line itself, to a console that takes none.
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        if (!std::freopen("/dev/full", "w", stderr)) std::_Exit(1);
        errno = EINTR;
        Vkm::Log::write(Level::Info, nullptr, nullptr, "a line the console refuses");
        if (errno != EINTR) std::_Exit(1);
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
#endif
}

TEST("a failing console is said in the file, once for each file opened, and the file takes every line") {
#if !defined(__linux__)
    Vkm::Test::skip("no /dev/full, a file every write to fails");
#else
    const fs::path path = scratch() / "run.log";
    const fs::path next = scratch() / "next.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&] {
        if (!std::freopen("/dev/full", "w", stderr)) return;
        Vkm::Log::write(Level::Info, nullptr, nullptr, "before any file");
        Vkm::Log::close();
        Vkm::Log::write(Level::Info, nullptr, nullptr, "still before any file");
        Vkm::Log::open(path, "VKM-TESTS", Level::Info);
        Vkm::Log::write(Level::Info, nullptr, nullptr, "first");
        Vkm::Log::write(Level::Info, nullptr, nullptr, "second");
        Vkm::Log::close();
        Vkm::Log::open(next, "VKM-TESTS", Level::Info);
        Vkm::Log::write(Level::Info, nullptr, nullptr, "third");
        Vkm::Log::flush();
    });
    CHECK(ended == Vkm::Test::Ended::Returned);

    const std::string text   = readText(path);
    const std::string cannot = "[VKM-LOG] [ERROR] Cannot write to the console";
    const size_t said = text.find(cannot);
    CHECK(said != std::string::npos);
    CHECK(text.find(cannot, said + 1) == std::string::npos);
    CHECK(text.find("[INFO] first") != std::string::npos);
    CHECK(text.find("[INFO] second") != std::string::npos);
    CHECK(readText(next).find(cannot) != std::string::npos);
    CHECK(readText(next).find("[INFO] third") != std::string::npos);
#endif
}

TEST("a print of the program's own that stderr refused leaves the log's console good") {
#if !defined(__linux__)
    Vkm::Test::skip("no /dev/full, a file every write to fails");
#else
    const fs::path path    = scratch() / "run.log";
    const fs::path console = scratch() / "console.txt";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&] {
        // stderr's error stays set once a write to it fails, the program's own too; then its console takes lines again.
        const int full = open("/dev/full", O_WRONLY);
        const int good = open(console.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (full < 0 || good < 0 || dup2(full, fileno(stderr)) < 0) std::_Exit(1);
        std::fputs("the program's own\n", stderr);
        std::fflush(stderr);
        if (!std::ferror(stderr) || dup2(good, fileno(stderr)) < 0) std::_Exit(1);
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) std::_Exit(1);
        Vkm::Log::write(Level::Info, nullptr, nullptr, "a line the console takes");
        Vkm::Log::flush();
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
    CHECK(readText(console).find("[INFO] a line the console takes") != std::string::npos);
    CHECK(readText(path).find("Cannot write to the console") == std::string::npos);
#endif
}

TEST("with no file open the log's own line is written by its call, so a stop right after keeps it") {
    Vkm::Test::writeText(scratch() / "file", "x");
    const fs::path captured = scratch() / "console.txt";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&] {
        // A file: the line must be written out before the stop.
        if (!std::freopen(captured.string().c_str(), "w", stderr)) return;
        Vkm::Log::open(scratch() / "file" / "run.log", "VKM-TESTS", Level::Info);
        Vkm::Log::stopProgram();
    });
    CHECK(ended == Vkm::Test::Ended::Stopped);
    CHECK(readText(captured).find("Cannot open") != std::string::npos);
}

TEST("a line written at exit, after the log's statics would be destroyed, still reaches the file") {
    const fs::path path = scratch() / "run.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&] {
        // Registered before the log is first used, so it runs after the log's statics would be destroyed, as a static made earlier would.
        std::atexit([] { Vkm::Log::write(Level::Info, nullptr, nullptr, "said at the end"); });
        Vkm::Log::open(path, "VKM-TESTS", Level::Info);
        std::exit(0);
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
    CHECK(readText(path).find("[VKM-TESTS] [INFO] said at the end") != std::string::npos);
}

TEST("the console is stderr: stdout, the program's own for what it answers, takes no log line") {
    const fs::path out  = scratch() / "stdout.txt";
    const fs::path err  = scratch() / "stderr.txt";
    const fs::path path = scratch() / "run.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&] {
        if (!std::freopen(out.string().c_str(), "w", stdout)) std::_Exit(1);
        if (!std::freopen(err.string().c_str(), "w", stderr)) std::_Exit(1);
        Vkm::Log::write(Level::Info, nullptr, nullptr, "by its call");
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) std::_Exit(1);
        Vkm::Log::write(Level::Info, nullptr, nullptr, "by the writer");
        Vkm::Log::flush();
        std::printf("the answer\n");
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
    CHECK(readText(out) == "the answer\n");
    CHECK(readText(err).find("[INFO] by its call\n") != std::string::npos);
    CHECK(readText(err).find("[INFO] by the writer\n") != std::string::npos);
}

TEST("a line that fits stdio's buffer is one write to the console, so others' writes fall between lines") {
#if defined(_WIN32)
    Vkm::Test::skip("no socket that gives back each write as it was made");
#else
    // The console: a socket that gives back each write as it was made.
    int ends[2];
    REQUIRE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, ends) == 0);
    const fs::path path = scratch() / "run.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&path, &ends] {
        // Buffered whole, as a program may buffer its console, in a buffer given here: stderr's own, unbuffered, is one of a byte.
        static char s_buffer[BUFSIZ];
        dup2(ends[1], fileno(stderr));
        std::setvbuf(stderr, s_buffer, _IOFBF, sizeof(s_buffer));
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) std::_Exit(1);
        // Three lines in one call, so whoever writes them has them together.
        Vkm::Log::write(Level::Info, nullptr, nullptr, "first\nsecond\nthird");
        Vkm::Log::flush();
    });
    close(ends[1]);
    CHECK(ended == Vkm::Test::Ended::Returned);

    for (const std::string message : {"first", "second", "third"}) {
        char one[512];
        const ssize_t size = recv(ends[0], one, sizeof(one), 0);
        REQUIRE(size > 0);
        const std::string written(one, static_cast<size_t>(size));
        CHECK(written.find('\n') == written.size() - 1);
        CHECK(written.find("[INFO] " + message + "\n") != std::string::npos);
    }
    close(ends[0]);
#endif
}

TEST("a format the C library cannot apply is named in its message's place, on the console and in the file") {
    // In the C locale, a wide character outside ASCII has no multibyte form.
    const wint_t wide = 0x1234;
    if (std::snprintf(nullptr, 0, "%lc", wide) >= 0) {
        Vkm::Test::skip("this C library formats U+1234 in the C locale");
    }

    const fs::path path = scratch() / "run.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    const std::string console = consoleOf([&] {
        Vkm::Log::write(Level::Info, nullptr, nullptr, "wide %lc here", wide);
    });
    const std::string named = "[VKM-TESTS] [INFO] (cannot format \"wide %lc here\")\n";
    CHECK(console.find(named) != std::string::npos);
    CHECK(fileText(path).find(named) != std::string::npos);
}

TEST("a line below the level open was given is written nowhere, and one at it everywhere") {
    const fs::path path = scratch() / "run.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Warning));

    const std::string console = consoleOf([] {
        Vkm::Log::write(Level::Info, nullptr, nullptr, "too quiet");
        Vkm::Log::write(Level::Debug, nullptr, nullptr, "far too quiet");
        Vkm::Log::write(Level::Warning, nullptr, nullptr, "loud enough");
    });
    CHECK(console.find("quiet") == std::string::npos);
    CHECK(fileText(path).find("quiet") == std::string::npos);
    CHECK(console.find("[WARNING] loud enough") != std::string::npos);
    CHECK(fileText(path).find("[WARNING] loud enough") != std::string::npos);
}

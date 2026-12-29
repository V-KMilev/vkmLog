// Tests open and the file that it writes.

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#if !defined(_WIN32)
    #include <fcntl.h>
    #include <sys/socket.h>
    #include <unistd.h>
#endif

#include "vkm_log/assert.h"
#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

#include "log_text.h"

namespace {

namespace fs = std::filesystem;

using Vkm::Log::Level;
using Vkm::Test::readText;
using Vkm::Test::scratch;

} // namespace

TEST("before open(), a line goes to the console alone, from Info up") {
    const std::string console = consoleOf([] {
        Vkm::Log::write(Level::Debug, nullptr, nullptr, "too quiet");
        Vkm::Log::write(Level::Info, nullptr, "CORE", "heard");
    });
    CHECK(console.find("quiet") == std::string::npos);
    CHECK(console.find("] [] [CORE] [INFO] heard\n") != std::string::npos);
    CHECK(Vkm::Log::filePath().empty());
}

TEST("a failed open() says why on the console, and lines go there alone") {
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

TEST("what the log says before a file opens is also written to the first file that does") {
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

TEST("a second open() is refused and changes nothing") {
    const fs::path first  = scratch() / "first.log";
    const fs::path second = scratch() / "second.log";
    REQUIRE(Vkm::Log::open(first, "VKM-TESTS", Level::Fatal));
    CHECK(!Vkm::Log::open(second, "OTHER", Level::Debug));

    CHECK(Vkm::Log::filePath() == first);
    Vkm::Log::write(Level::Fatal, nullptr, nullptr, "kept");
    Vkm::Log::write(Level::Error, nullptr, nullptr, "below the first open's level");
    // The log's own lines are written whatever the level is.
    CHECK(fileText(first).find("[VKM-LOG] [WARNING] open is refused") != std::string::npos);
    CHECK(fileText(first).find("[VKM-TESTS] [FATAL] kept") != std::string::npos);
    CHECK(fileText(first).find("below") == std::string::npos);
    CHECK(!fs::exists(second));
}

TEST("a path that the system's code page cannot spell is logged in UTF-8") {
    const fs::path first = scratch() / Vkm::Test::utf8Path("wide_\xE4\xB8\xAD") / "run.log";
    REQUIRE(Vkm::Log::open(first, "VKM-TESTS", Level::Info));
    CHECK(!Vkm::Log::open(scratch() / "second.log", "VKM-TESTS", Level::Info));

    const std::string text = Vkm::Test::utf8Text(fs::absolute(first));
    const std::string said = "open is refused: the log already opened " + text + ".";
    CHECK(fileText(first).find(said) != std::string::npos);
}

TEST("after close(), lines go to the console alone until another file is opened") {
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

TEST("this run's lines follow what the file held, and runStart() is where they begin") {
    const std::string line = "[2026-01-01 00:00:00.000] [OLD] [INFO] an earlier run\n";
    const std::string cut  = line.substr(0, line.size() - 5);
    const size_t stamp     = line.find("[OLD]");

    struct Row {
        const char* file;
        std::string held;
        std::string kept;
    };
    const Row rows[] = {
        {"new",   "",   ""},
        {"whole", line, line},
        {"cut",   cut,  cut + "\n"},
    };
    const fs::path before = fs::current_path();
    fs::current_path(scratch());
    Vkm::Test::writeText("file", "x");
    for (const Row& row : rows) {
        std::printf("  a %s file\n", row.file);
        const fs::path relative = fs::path(row.file) / "logs" / "run.log";
        if (!row.held.empty()) Vkm::Test::writeText(relative, row.held);
        // The log's own line about this file waits for the one that opens.
        CHECK(!Vkm::Log::open("file/run.log", "VKM-TESTS", Level::Info));
        REQUIRE(Vkm::Log::open(relative, "VKM-TESTS", Level::Info));
        Vkm::Log::write(Level::Info, nullptr, nullptr, "this run");

        CHECK(Vkm::Log::runStart() == row.kept.size());
        const fs::path path = Vkm::Log::filePath();
        CHECK(path.is_absolute());
        const std::string text = fileText(path);
        CHECK(text.substr(0, row.kept.size()) == row.kept);
        const std::string thisRun = text.substr(row.kept.size());
        CHECK(thisRun.find("[VKM-LOG] [WARNING] Cannot open file/run.log") == stamp);
        CHECK(thisRun.find("[VKM-TESTS] [INFO] this run") == thisRun.find('\n') + 1 + stamp);
        Vkm::Log::close();
    }
    fs::current_path(before);
}

TEST("when the file or the console takes no line, the other gets them all and is told once") {
#if !defined(__linux__)
    Vkm::Test::skip("no /dev/full, a file every write to fails");
#else
    const auto logTwo = [] {
        Vkm::Log::write(Level::Info, nullptr, nullptr, "first");
        Vkm::Log::write(Level::Info, nullptr, nullptr, "second");
    };
    const fs::path path = scratch() / "run.log";
    const fs::path next = scratch() / "next.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&] {
        if (!std::freopen("/dev/full", "w", stderr)) return;
        Vkm::Log::write(Level::Info, nullptr, nullptr, "before any file");
        Vkm::Log::close();
        Vkm::Log::write(Level::Info, nullptr, nullptr, "still before any file");
        Vkm::Log::open(path, "VKM-TESTS", Level::Info);
        logTwo();
        Vkm::Log::close();
        Vkm::Log::open(next, "VKM-TESTS", Level::Info);
        logTwo();
        Vkm::Log::flush();
    });
    CHECK(ended == Vkm::Test::Ended::Returned);

    REQUIRE(Vkm::Log::open("/dev/full", "VKM-TESTS", Level::Info));
    const std::string console = consoleOf(logTwo);
    CHECK(!Vkm::Log::open(scratch() / "other.log", "VKM-TESTS", Level::Info));

    struct Row {
        const char* kept;
        std::string text;
        std::string cannot;
    };
    const Row rows[] = {
        {"the file",      readText(path), "[VKM-LOG] [ERROR] Cannot write to the console"},
        {"the next file", readText(next), "[VKM-LOG] [ERROR] Cannot write to the console"},
        {"the console",   console,        "[VKM-LOG] [ERROR] Cannot write to /dev/full (" + std::string(std::strerror(ENOSPC)) + ")"},
    };
    for (const Row& row : rows) {
        std::printf("  %s\n", row.kept);
        const size_t said = row.text.find(row.cannot);
        CHECK(said != std::string::npos);
        CHECK(row.text.find(row.cannot, said + 1) == std::string::npos);
        CHECK(row.text.find("[INFO] first") != std::string::npos);
        CHECK(row.text.find("[INFO] second") != std::string::npos);
    }
#endif
}

TEST("a log call leaves errno as it was, even when its write fails") {
#if !defined(__linux__)
    Vkm::Test::skip("no /dev/full, a file every write to fails");
#else
    // No file is open, so the call writes its line itself.
    const Vkm::Test::Ended ended = Vkm::Test::inChild([] {
        if (!std::freopen("/dev/full", "w", stderr)) std::_Exit(1);
        errno = EINTR;
        Vkm::Log::write(Level::Info, nullptr, nullptr, "a line the console refuses");
        if (errno != EINTR) std::_Exit(1);
    });
    CHECK(ended == Vkm::Test::Ended::Returned);
#endif
}

TEST("log lines go to stderr and never to stdout") {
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

TEST("a line that fits into stdio's buffer goes to the console in one write") {
#if defined(_WIN32)
    Vkm::Test::skip("no socket that gives back each write as it was made");
#else
    // A socket that gives back each write as it was made.
    int ends[2];
    REQUIRE(socketpair(AF_UNIX, SOCK_SEQPACKET, 0, ends) == 0);
    const fs::path path = scratch() / "run.log";
    const Vkm::Test::Ended ended = Vkm::Test::inChild([&path, &ends] {
        // The buffer that stderr has by itself holds a single byte.
        static char s_buffer[BUFSIZ];
        dup2(ends[1], fileno(stderr));
        std::setvbuf(stderr, s_buffer, _IOFBF, sizeof(s_buffer));
        if (!Vkm::Log::open(path, "VKM-TESTS", Level::Info)) std::_Exit(1);
        // In one call, so the lines are handed to the writer together.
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

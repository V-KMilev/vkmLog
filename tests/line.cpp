// Tests a line as the logger writes it, and parseLine, which reads it back.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <ctime>
#include <cwchar>
#include <filesystem>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

#include "log_text.h"

namespace {

using Vkm::Log::Level;
using Vkm::Log::parseLine;

std::vector<std::string> linesOf(const std::filesystem::path& path) {
    Vkm::Log::flush();
    std::vector<std::string> lines;
    const std::string text = Vkm::Test::readText(path);
    size_t at = 0;
    for (size_t end = text.find('\n'); end != std::string::npos; end = text.find('\n', at)) {
        lines.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    return lines;
}

std::ptrdiff_t waitedLines(const std::vector<std::string>& lines) {
    return std::count_if(lines.begin(), lines.end(), [](const std::string& text) {
        const auto line = parseLine(text);
        if (!line || line->suffix != "VKM-LOG") return false;
        return line->message.rfind("A log call waited for the writer", 0) == 0;
    });
}

std::filesystem::path openLog() {
    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Debug));
    return path;
}

Vkm::Log::Line parsed(std::string_view text) {
    const auto line = parseLine(text);
    REQUIRE(line.has_value());
    return *line;
}

bool isStamp(std::string_view time) {
    const std::string_view shape = "0000-00-00 00:00:00.000";
    if (time.size() != shape.size()) return false;
    for (size_t i = 0; i < time.size(); ++i) {
        const bool digit = time[i] >= '0' && time[i] <= '9';
        if (shape[i] == '0' ? !digit : time[i] != shape[i]) return false;
    }
    return true;
}

std::string stampNow() {
    // These texts sort as the times do, unless a clock is turned back between them.
    const auto now = std::chrono::system_clock::now();
    const std::time_t clock = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &clock);
#else
    localtime_r(&clock, &local);
#endif
    const auto sinceEpoch = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
    const int millisecond = static_cast<int>(sinceEpoch.count() % 1000);

    char text[32];
    const size_t length = std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local);
    std::snprintf(text + length, sizeof(text) - length, ".%03d", millisecond);
    return text;
}

} // namespace

TEST("each level has its own name, and a value outside them is UNKNOWN") {
    CHECK(Vkm::Log::levelName(Level::Debug) == "DEBUG");
    CHECK(Vkm::Log::levelName(Level::Info) == "INFO");
    CHECK(Vkm::Log::levelName(Level::Warning) == "WARNING");
    CHECK(Vkm::Log::levelName(Level::Error) == "ERROR");
    CHECK(Vkm::Log::levelName(Level::Fatal) == "FATAL");
    CHECK(Vkm::Log::levelName(Level::Count) == "UNKNOWN");
}

TEST("a line logged at each level parses back to that level") {
    const std::filesystem::path path = openLog();
    for (int i = 0; i < static_cast<int>(Level::Count); ++i) {
        Vkm::Log::write(static_cast<Level>(i), nullptr, nullptr, "level %d", i);
    }

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == static_cast<size_t>(Level::Count));
    for (int i = 0; i < static_cast<int>(Level::Count); ++i) {
        const auto line = parseLine(lines[i]);
        REQUIRE(line.has_value());
        CHECK(line->level == static_cast<Level>(i));
        CHECK(line->message == "level " + std::to_string(i));
    }
}

TEST("parseLine() gives back every part of a line as it was logged") {
    const std::filesystem::path path = openLog();
    const std::string before = stampNow();
    Vkm::Log::write(Level::Warning, nullptr, "AUDIO", "%d voices of %s, %zu held", 3, "eight", size_t{2});
    const std::string after = stampNow();

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == 1u);
    const auto line = parseLine(lines[0]);
    REQUIRE(line.has_value());
    CHECK(line->suffix == "VKM-TESTS");
    CHECK(line->category == "AUDIO");
    CHECK(line->level == Level::Warning);
    CHECK(line->message == "3 voices of eight, 2 held");

    CHECK(isStamp(line->time));
    CHECK(before <= line->time);
    CHECK(line->time <= after);
}

TEST("each line has the time of its own call") {
    const std::filesystem::path path = openLog();
    Vkm::Log::write(Level::Info, nullptr, nullptr, "first");
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    const std::string before = stampNow();
    Vkm::Log::write(Level::Info, nullptr, nullptr, "second");
    const std::string after = stampNow();

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == 2u);
    CHECK(parsed(lines[0]).time < before);
    CHECK(before <= parsed(lines[1]).time);
    CHECK(parsed(lines[1]).time <= after);
}

TEST("a line logged without a category reads back without one") {
    const std::filesystem::path path = openLog();
    Vkm::Log::write(Level::Info, nullptr, nullptr, "by null");
    Vkm::Log::write(Level::Info, nullptr, "", "by empty");

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == 2u);
    for (const std::string& text : lines) {
        const auto line = parseLine(text);
        REQUIRE(line.has_value());
        CHECK(line->category.empty());
        CHECK(line->level == Level::Info);
        CHECK(line->suffix == "VKM-TESTS");
    }
    CHECK(parsed(lines[0]).message == "by null");
    CHECK(parsed(lines[1]).message == "by empty");
}

TEST("a line has the suffix that its call names, or else the one given to open()") {
    const std::filesystem::path path = openLog();
    Vkm::Log::write(Level::Info, "VKM-OTHER", "NET", "named");
    Vkm::Log::write(Level::Info, nullptr, "NET", "null");
    Vkm::Log::write(Level::Info, "", "NET", "empty");

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == 3u);
    CHECK(parsed(lines[0]).suffix == "VKM-OTHER");
    CHECK(parsed(lines[1]).suffix == "VKM-TESTS");
    CHECK(parsed(lines[2]).suffix == "VKM-TESTS");
    CHECK(parsed(lines[0]).category == "NET");
}

TEST("a category spelled like a level is written in parentheses, and the log says so once") {
    const std::filesystem::path path = openLog();
    Vkm::Log::write(Level::Warning, nullptr, "Debug", "first");
    Vkm::Log::write(Level::Warning, nullptr, "Debug", "second");

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == 3u);
    const Vkm::Log::Line said = parsed(lines[0]);
    CHECK(said.suffix == "VKM-LOG");
    CHECK(said.level == Level::Error);
    CHECK(said.message.find("Category \"Debug\" is spelled like a level") != std::string_view::npos);
    for (const size_t at : {1u, 2u}) {
        CHECK(parsed(lines[at]).category == "(Debug)");
        CHECK(parsed(lines[at]).level == Level::Warning);
    }
    CHECK(parsed(lines[2]).message == "second");
}

TEST("brackets in a message do not change how its line is read") {
    const std::filesystem::path path = openLog();
    Vkm::Log::write(Level::Info, nullptr, nullptr, "a [held] line %d", 7);
    Vkm::Log::write(Level::Debug, nullptr, nullptr, "[x] in the text");
    Vkm::Log::write(Level::Info, nullptr, nullptr, "[ERROR] was the word");
    Vkm::Log::write(Level::Info, nullptr, "CORE", "[FATAL] [WARNING] quoted");

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == 4u);
    CHECK(parsed(lines[0]).message == "a [held] line 7");
    CHECK(parsed(lines[1]).message == "[x] in the text");
    CHECK(parsed(lines[1]).level == Level::Debug);
    CHECK(parsed(lines[2]).level == Level::Info);
    CHECK(parsed(lines[2]).message == "[ERROR] was the word");
    CHECK(parsed(lines[2]).category.empty());
    CHECK(parsed(lines[3]).level == Level::Info);
    CHECK(parsed(lines[3]).category == "CORE");
    CHECK(parsed(lines[3]).message == "[FATAL] [WARNING] quoted");

    const auto quoted = parseLine("[t] [S] [INFO] [ERROR] was the word");
    REQUIRE(quoted.has_value());
    CHECK(quoted->level == Level::Info);
    CHECK(quoted->message == "[ERROR] was the word");
}

TEST("an empty message reads back empty") {
    const std::filesystem::path path = openLog();
    Vkm::Log::write(Level::Info, nullptr, "CORE", "%s", "");

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == 1u);
    const auto line = parseLine(lines[0]);
    REQUIRE(line.has_value());
    CHECK(line->message.empty());
    CHECK(line->category == "CORE");
}

TEST("a message of several lines becomes several log lines with the same time, category and level") {
    const std::filesystem::path path = openLog();
    Vkm::Log::write(Level::Error, nullptr, "SHADER", "%s", "compile failed:\n0:12: error\r\n\n0:13: error\n");

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == 4u);
    const std::string_view messages[] = {"compile failed:", "0:12: error", "", "0:13: error"};
    for (size_t i = 0; i < lines.size(); ++i) {
        const Vkm::Log::Line line = parsed(lines[i]);
        CHECK(line.time == parsed(lines[0]).time);
        CHECK(line.category == "SHADER");
        CHECK(line.level == Level::Error);
        CHECK(line.message == messages[i]);
    }
    CHECK(Vkm::Test::readText(path).find('\r') == std::string::npos);
}

TEST("a message of any length is written whole") {
    const std::filesystem::path path = openLog();
    // Longer than the queue that it is handed to.
    const std::string message(2 * Vkm::Log::QUEUE_BYTES, 'x');
    Vkm::Log::write(Level::Info, nullptr, nullptr, "%s.", message.c_str());

    const std::vector<std::string> lines = linesOf(path);
    REQUIRE(lines.size() == 1u);
    CHECK(parsed(lines[0]).message == message + ".");
}

TEST("a format that the C library cannot apply is logged in place of its message") {
    // In the C locale, a wide character outside ASCII has no multibyte form.
    const wint_t wide = 0x1234;
    if (std::snprintf(nullptr, 0, "%lc", wide) >= 0) {
        Vkm::Test::skip("this C library formats U+1234 in the C locale");
    }

    const std::filesystem::path path = Vkm::Test::scratch() / "run.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Level::Info));
    const std::string console = consoleOf([&] {
        Vkm::Log::write(Level::Info, nullptr, nullptr, "wide %lc here", wide);
    });
    const std::string named = "[VKM-TESTS] [INFO] (cannot format \"wide %lc here\")\n";
    CHECK(console.find(named) != std::string::npos);
    CHECK(fileText(path).find(named) != std::string::npos);
}

TEST("lines from several threads at once are each written whole, and none is lost") {
    constexpr int THREADS = 8;
    constexpr int LINES   = 500;

    const std::filesystem::path path = openLog();
    std::vector<std::thread> threads;
    for (int thread = 0; thread < THREADS; ++thread) {
        threads.emplace_back([thread] {
            for (int line = 0; line < LINES; ++line) {
                Vkm::Log::write(Level::Info, nullptr, "THREADS", "thread %d line %d", thread, line);
            }
        });
    }
    for (std::thread& thread : threads) thread.join();

    const std::vector<std::string> lines = linesOf(path);
    const auto whole = std::count_if(lines.begin(), lines.end(), [](const std::string& text) {
        const auto line = parseLine(text);
        return line && line->category == "THREADS" && line->message.rfind("thread ", 0) == 0;
    });
    CHECK(whole == THREADS * LINES);
    CHECK(static_cast<size_t>(whole + waitedLines(lines)) == lines.size());
}

TEST("opening and closing the file while other threads log leaves every line whole") {
    constexpr int THREADS = 4;

    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    std::atomic<bool> done{false};
    std::atomic<int>  written{0};
    std::vector<std::thread> threads;
    for (int thread = 0; thread < THREADS; ++thread) {
        threads.emplace_back([thread, &done, &written] {
            for (int line = 0; !done; ++line) {
                Vkm::Log::write(Level::Info, nullptr, "THREADS", "thread %d line %d", thread, line);
                Vkm::Log::filePath();
                Vkm::Log::runStart();
                ++written;
            }
        });
    }
    // Each call comes only after more lines were logged since the one before.
    const auto awaitMore = [&written](int lines) {
        const int target = written + lines;
        while (written < target) std::this_thread::yield();
    };
    awaitMore(100);
    const bool opened = Vkm::Log::open(path, "VKM-TESTS", Level::Info);
    awaitMore(100);
    Vkm::Log::close();
    awaitMore(100);
    const bool reopened   = Vkm::Log::open(path, "VKM-TESTS", Level::Info);
    const auto reopenedAt = Vkm::Log::runStart();
    awaitMore(100);
    done = true;
    for (std::thread& thread : threads) thread.join();
    REQUIRE(opened);
    REQUIRE(reopened);
    CHECK(reopenedAt > 0u);

    const std::vector<std::string> lines = linesOf(path);
    const auto whole = std::count_if(lines.begin(), lines.end(), [](const std::string& text) {
        const auto line = parseLine(text);
        return line && line->suffix == "VKM-TESTS" && line->category == "THREADS";
    });
    CHECK(static_cast<size_t>(whole + waitedLines(lines)) == lines.size());
    CHECK(Vkm::Log::filePath() == path);
}

TEST("parseLine() drops a carriage return at the end of a line") {
    const auto line = parseLine("[2026-01-02 03:04:05.006] [S] [CAT] [ERROR] the message\r");
    REQUIRE(line.has_value());
    CHECK(line->message == "the message");

    const auto empty = parseLine("[2026-01-02 03:04:05.006] [S] [CAT] [ERROR] \r");
    REQUIRE(empty.has_value());
    CHECK(empty->message.empty());
}

TEST("parseLine() refuses text that has no level in its place") {
    CHECK(!parseLine("plain words").has_value());
    CHECK(!parseLine("[t] [S] message").has_value());
    CHECK(!parseLine("[t] [S] [C] message").has_value());
    CHECK(!parseLine("[t] [S] [C] [X] message").has_value());
    CHECK(!parseLine("[t] [S").has_value());
    CHECK(!parseLine("").has_value());
}

TEST("the fields of a parsed line point into the text that was parsed") {
    const std::string text = "[2026-01-02 03:04:05.006] [S] [CAT] [ERROR] the message";
    const auto line = parseLine(text);
    REQUIRE(line.has_value());
    const char* begin = text.data();
    const char* end   = text.data() + text.size();
    for (const std::string_view field : {line->time, line->suffix, line->category, line->message}) {
        CHECK(field.data() >= begin);
        CHECK(field.data() + field.size() <= end);
    }
    CHECK(line->message == "the message");
    CHECK(line->time == "2026-01-02 03:04:05.006");
}

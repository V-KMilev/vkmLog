// How a failed check stops the program: stopProgram, and VKM_ASSERT and VKM_GUARD where NDEBUG is not defined.

// VKM_ASSERT and VKM_GUARD as a build without NDEBUG sees them, whatever this suite's build type defines.
#undef NDEBUG

// Whose lines these are, as a library's target and file say it.
#define VKM_LOG_SUFFIX   "VKM-CALLER"
#define VKM_LOG_CATEGORY "CHECKS"

#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <string>
#include <string_view>

#include "vkm_log/assert.h"
#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

using Vkm::Test::Ended;
using Vkm::Test::inChild;

TEST("stopProgram ends the process abnormally") {
    CHECK(inChild([] { Vkm::Log::stopProgram(); }) == Ended::Stopped);
    CHECK(inChild([] {}) == Ended::Returned);
}

TEST("a failing VKM_ASSERT logs one FATAL line with its file, line, expression and message, then stops") {
    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    const int line = __LINE__ + 3;
    const Ended ended = inChild([&] {
        Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Info);
        VKM_ASSERT(1 + 1 == 3, "fmt %d", 1);
        Vkm::Log::write(Vkm::Log::Level::Info, nullptr, nullptr, "went on");
    });
    CHECK(ended == Ended::Stopped);

    const std::string text = Vkm::Test::readText(path);
    REQUIRE(!text.empty());
    CHECK(text.find('\n') == text.size() - 1);
    const auto logged = Vkm::Log::parseLine(std::string_view(text).substr(0, text.size() - 1));
    REQUIRE(logged.has_value());
    CHECK(logged->level == Vkm::Log::Level::Fatal);
    const std::string message(logged->message);
    CHECK(message.find(std::string(__FILE__) + ":" + std::to_string(line)) != std::string::npos);
    CHECK(message.find("1 + 1 == 3") != std::string::npos);
    CHECK(message.find("fmt 1") != std::string::npos);
}

TEST("a failing VKM_ASSERT is logged whatever level open was given") {
    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    const Ended ended = inChild([&] {
        Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Fatal);
        VKM_ASSERT(false, "heard at the highest level");
    });
    CHECK(ended == Ended::Stopped);
    CHECK(Vkm::Test::readText(path).find("heard at the highest level") != std::string::npos);
}

TEST("a failing VKM_ASSERT's line carries the suffix and category of the code that asserted") {
    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    const Ended ended = inChild([&] {
        Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Info);
        VKM_ASSERT(false, "whose");
    });
    CHECK(ended == Ended::Stopped);

    const std::string text = Vkm::Test::readText(path);
    REQUIRE(!text.empty());
    const auto logged = Vkm::Log::parseLine(std::string_view(text).substr(0, text.size() - 1));
    REQUIRE(logged.has_value());
    CHECK(logged->suffix == "VKM-CALLER");
    CHECK(logged->category == "CHECKS");
}

TEST("a failing VKM_ASSERT's message arrives whole, however long") {
    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    // Longer than the queue a line is handed to.
    const std::string info(2 * Vkm::Log::QUEUE_BYTES, 'x');
    const Ended ended = inChild([&] {
        Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Info);
        VKM_ASSERT(false, "%s.", info.c_str());
    });
    CHECK(ended == Ended::Stopped);
    CHECK(Vkm::Test::readText(path).find(info + ".") != std::string::npos);
}

TEST("a failing VKM_ASSERT whose message cannot be formatted names its format") {
    // In the C locale, a wide character outside ASCII has no multibyte form.
    const wint_t wide = 0x1234;
    if (std::snprintf(nullptr, 0, "%lc", wide) >= 0) {
        Vkm::Test::skip("this C library formats U+1234 in the C locale");
    }

    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    const Ended ended = inChild([&] {
        Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Info);
        VKM_ASSERT(false, "wide %lc", wide);
    });
    CHECK(ended == Ended::Stopped);
    CHECK(Vkm::Test::readText(path).find("cannot format \"wide %lc\"") != std::string::npos);
}

TEST("a failing VKM_ASSERT before open still stops, its line on the console") {
    const std::filesystem::path captured = Vkm::Test::scratch() / "console.txt";
    const Ended ended = inChild([&] {
        if (!std::freopen(captured.string().c_str(), "w", stderr)) return;
        VKM_ASSERT(1 + 1 == 3, "before open");
    });
    CHECK(ended == Ended::Stopped);
    const std::string text = Vkm::Test::readText(captured);
    CHECK(text.find("VKM ASSERT Failed!") != std::string::npos);
    CHECK(text.find("1 + 1 == 3") != std::string::npos);
    CHECK(text.find("before open") != std::string::npos);
}

TEST("a passing VKM_ASSERT evaluates its condition once and goes on") {
    int evaluated = 0;
    VKM_ASSERT(++evaluated == 1, "never said");
    VKM_ASSERT(evaluated == 1, "once");
    CHECK(evaluated == 1);
}

TEST("where asserts run, a failing VKM_GUARD is VKM_ASSERT: one FATAL line with its suffix, category, file, line, expression and message, then a stop") {
    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    const int line = __LINE__ + 3;
    const Ended ended = inChild([&] {
        Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Info);
        if (!VKM_GUARD(1 + 1 == 3, "fmt %d", 1)) Vkm::Log::write(Vkm::Log::Level::Info, nullptr, nullptr, "went on");
    });
    CHECK(ended == Ended::Stopped);

    const std::string text = Vkm::Test::readText(path);
    REQUIRE(!text.empty());
    CHECK(text.find('\n') == text.size() - 1);
    const auto logged = Vkm::Log::parseLine(std::string_view(text).substr(0, text.size() - 1));
    REQUIRE(logged.has_value());
    CHECK(logged->level == Vkm::Log::Level::Fatal);
    CHECK(logged->suffix == "VKM-CALLER");
    CHECK(logged->category == "CHECKS");
    const std::string message(logged->message);
    CHECK(message.find(std::string(__FILE__) + ":" + std::to_string(line)) != std::string::npos);
    CHECK(message.find("1 + 1 == 3") != std::string::npos);
    CHECK(message.find("fmt 1") != std::string::npos);
}

TEST("a holding VKM_GUARD yields true, its condition evaluated once") {
    int evaluated = 0;
    CHECK(VKM_GUARD(++evaluated == 1, "never said"));
    CHECK(evaluated == 1);
}

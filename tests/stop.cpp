// Tests how a failed check stops the program where NDEBUG is not defined.

// Whatever this suite's own build type defines.
#undef NDEBUG

// In a library, the target defines the suffix and each file its category.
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

TEST("a false VKM_ASSERT logs one FATAL line that says where and why, then stops the program") {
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

TEST("a false VKM_ASSERT is logged whatever the level is") {
    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    const Ended ended = inChild([&] {
        Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Fatal);
        VKM_ASSERT(false, "heard at the highest level");
    });
    CHECK(ended == Ended::Stopped);
    CHECK(Vkm::Test::readText(path).find("heard at the highest level") != std::string::npos);
}

TEST("a false VKM_ASSERT logs with the suffix and category of the code that asserted") {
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

TEST("a false VKM_ASSERT writes a message of any length whole") {
    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    // Longer than the queue that it is handed to.
    const std::string info(2 * Vkm::Log::QUEUE_BYTES, 'x');
    const Ended ended = inChild([&] {
        Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Info);
        VKM_ASSERT(false, "%s.", info.c_str());
    });
    CHECK(ended == Ended::Stopped);
    CHECK(Vkm::Test::readText(path).find(info + ".") != std::string::npos);
}

TEST("a false VKM_ASSERT whose message cannot be formatted shows its format") {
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

TEST("a false VKM_ASSERT before open() stops the program and logs to the console") {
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

TEST("a false VKM_GUARD stops the program like VKM_ASSERT where asserts run") {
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

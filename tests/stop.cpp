// Tests how a failed check stops the program where NDEBUG is not defined.

// Whatever this suite's own build type defines.
#undef NDEBUG

// In a library, the target defines the suffix and each file its category.
#define VKM_LOG_SUFFIX   "VKM-CALLER"
#define VKM_LOG_CATEGORY "CHECKS"

#include <cstdio>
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

TEST("a failed check logs one FATAL line that says where and why, then stops the program") {
    struct Row {
        const char* check;
        int         line;
        void      (*fail)();
    };
    const Row rows[] = {
        {"assert", __LINE__, [] { VKM_ASSERT(1 + 1 == 3, "fmt %d", 1); }},
        {"guard",  __LINE__, [] { static_cast<void>(VKM_GUARD(1 + 1 == 3, "fmt %d", 1)); }},
    };
    for (const Row& row : rows) {
        std::printf("  %s\n", row.check);
        const std::filesystem::path path = Vkm::Test::scratch() / row.check;
        // The line is logged even at the highest level.
        const Ended ended = inChild([&] {
            Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Fatal);
            row.fail();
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
        CHECK(message.find(std::string(__FILE__) + ":" + std::to_string(row.line)) != std::string::npos);
        CHECK(message.find("1 + 1 == 3") != std::string::npos);
        CHECK(message.find("fmt 1") != std::string::npos);
    }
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

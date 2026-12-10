// VKM_ASSERT and VKM_GUARD as a build that defines NDEBUG and leaves VKM_LOG_ASSERTS off sees them, whatever this suite's build defines.
#ifndef NDEBUG
    #define NDEBUG
#endif
#undef VKM_LOG_ASSERTS

// Whose lines these are, as a library's target and file say it.
#define VKM_LOG_SUFFIX   "VKM-CALLER"
#define VKM_LOG_CATEGORY "CHECKS"

#include <filesystem>
#include <string>
#include <string_view>

#include "vkm_log/assert.h"
#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#include "vkm_test/check.h"
#include "vkm_test/scratch.h"

TEST("under NDEBUG, with VKM_LOG_ASSERTS off, a VKM_ASSERT never runs: its condition is not evaluated, it never stops, and ASSERTS says so") {
    int evaluated = 0;
    VKM_ASSERT(++evaluated < 0, "never %d", evaluated);
    VKM_ASSERT(false, "never stops");
    CHECK(evaluated == 0);
    CHECK(!Vkm::Log::ASSERTS);
}

TEST("under NDEBUG, with VKM_LOG_ASSERTS off, a failing VKM_GUARD logs one ERROR line with its suffix, category, file, line, expression and message and yields false, and a holding one yields true, each condition evaluated once") {
    const std::filesystem::path path = Vkm::Test::scratch() / "test.log";
    REQUIRE(Vkm::Log::open(path, "VKM-TESTS", Vkm::Log::Level::Info));
    int evaluated = 0;
    const int line = __LINE__ + 1;
    CHECK(!VKM_GUARD(++evaluated == 0, "slot %d", 7));
    CHECK(evaluated == 1);
    CHECK(VKM_GUARD(++evaluated == 2, "never said"));
    CHECK(evaluated == 2);

    const std::string text = Vkm::Test::readText(path);
    REQUIRE(!text.empty());
    CHECK(text.find('\n') == text.size() - 1);
    const auto logged = Vkm::Log::parseLine(std::string_view(text).substr(0, text.size() - 1));
    REQUIRE(logged.has_value());
    CHECK(logged->level == Vkm::Log::Level::Error);
    CHECK(logged->suffix == "VKM-CALLER");
    CHECK(logged->category == "CHECKS");
    const std::string message(logged->message);
    CHECK(message.find(std::string(__FILE__) + ":" + std::to_string(line)) != std::string::npos);
    CHECK(message.find("++evaluated == 0") != std::string::npos);
    CHECK(message.find("slot 7") != std::string::npos);
}

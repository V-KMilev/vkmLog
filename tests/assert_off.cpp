// Tests VKM_ASSERT and VKM_GUARD with NDEBUG defined and VKM_LOG_ASSERTS off, whatever this suite's own build defines.
#ifndef NDEBUG
    #define NDEBUG
#endif
#undef VKM_LOG_ASSERTS

// In a library, the target defines the suffix and each file its category.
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

TEST("with VKM_LOG_ASSERTS off, a release build never evaluates the condition of a VKM_ASSERT") {
    int evaluated = 0;
    VKM_ASSERT(++evaluated < 0, "never %d", evaluated);
    VKM_ASSERT(false, "never stops");
    CHECK(evaluated == 0);
    CHECK(!Vkm::Log::ASSERTS);
}

TEST("with VKM_LOG_ASSERTS off, a false VKM_GUARD in a release build logs an error and is false") {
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

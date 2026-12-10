// The suite's hooks: after each test the log's file is closed, so on Windows the test's folder can be removed. Its tests read their files themselves, after a flush, so no hook writes the log out for logText().

#include "vkm_log/log_file.h"

#include "vkm_test/hooks.h"

namespace {

void closeLog(const Vkm::Test::Case&) { Vkm::Log::close(); }

const Vkm::Test::Hooks g_hooks(nullptr, nullptr, closeLog);

} // namespace

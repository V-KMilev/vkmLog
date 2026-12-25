// The log is closed after each test, so that Windows can delete the folder of its file.

#include "vkm_log/log_file.h"

#include "vkm_test/hooks.h"

namespace {

void closeLog(const Vkm::Test::Case&) { Vkm::Log::close(); }

const Vkm::Test::Hooks g_hooks(nullptr, nullptr, closeLog);

} // namespace

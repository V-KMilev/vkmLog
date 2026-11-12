// A library that logs while it is loaded, for host.cpp's late mode. On Windows that is under the loader's lock.

#include <chrono>
#include <thread>

#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

namespace {

class Second {
    public:
        Second() {
            LOG_INFO("said as the second library comes");
            // The host closes the file once it holds that line.
            while (!Vkm::Log::filePath().empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            LOG_INFO("said once the file is closed");
        }
        ~Second() = default;

        Second(const Second& other) = delete;
        Second& operator=(const Second& other) = delete;

        Second(Second && other) = delete;
        Second& operator=(Second && other) = delete;
};

const Second g_second;

} // namespace

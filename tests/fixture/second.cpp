// A library that logs as it is loaded, at the end of a static constructor that takes a while: host.cpp's late mode loads it while another of its threads closes the log's file, on Windows under the loader's lock all that while.

#include <chrono>
#include <thread>

#include "vkm_log/logger.h"

namespace {

class Second {
    public:
        Second() {
            // Long enough for the host to begin closing the file.
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            LOG_INFO("said as the second library comes");
        }
        ~Second() = default;

        Second(const Second& other) = delete;
        Second& operator=(const Second& other) = delete;

        Second(Second && other) = delete;
        Second& operator=(Second && other) = delete;
};

const Second g_second;

} // namespace

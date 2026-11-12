// A library that logs, for host.cpp, which does not link the log itself.

#include <cstdlib>
#include <cstring>

#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#if defined(_WIN32)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef NOGDI
        #define NOGDI
    #endif
    #include <windows.h>

    #define GUEST_EXPORT extern "C" __declspec(dllexport)
#else
    #include <unistd.h>

    #define GUEST_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

// Written without the C library, because a thread that Windows ended may hold its lock on stderr.
void tell(const char* step) {
#if defined(_WIN32)
    DWORD wrote = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), step, static_cast<DWORD>(std::strlen(step)), &wrote, nullptr);
#else
    if (write(STDERR_FILENO, step, std::strlen(step)) < 0) return;
#endif
}

class Guest {
    public:
        Guest() {
            // On Windows this runs under the loader's lock, where no new thread starts to run.
            const char* path = std::getenv("VKM_LOG_GUEST_EARLY");
            if (!path) return;
            Vkm::Log::open(path, "GUEST", Vkm::Log::Level::Info);
            LOG_ERROR("said as the library comes");
        }

        ~Guest() {
            // This runs when the library unloads, when a program ends by exit, and on Windows however a program ends.
            tell("guest: going: asks the log's file\n");
            if (Vkm::Log::filePath().empty()) return;
            tell("guest: going: logs an error\n");
            LOG_ERROR("said as the library goes");
            tell("guest: gone\n");
        }

        Guest(const Guest& other) = delete;
        Guest& operator=(const Guest& other) = delete;

        Guest(Guest && other) = delete;
        Guest& operator=(Guest && other) = delete;
};

const Guest g_guest;

} // namespace

GUEST_EXPORT void guestLogs(const char* path) {
    Vkm::Log::open(path, "GUEST", Vkm::Log::Level::Info);
    LOG_INFO("from the guest");
}

GUEST_EXPORT void guestFlushes() { Vkm::Log::flush(); }

GUEST_EXPORT void guestCloses() { Vkm::Log::close(); }

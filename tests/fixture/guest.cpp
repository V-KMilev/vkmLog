// A library that logs, loaded by host.cpp, a program that does not link the log itself: the log comes into the program with this library.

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

// Said past the C library, whose lock on stderr a thread Windows ended may hold: a run that hangs shows the step it stopped at.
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
            // As the library is loaded: on Windows under the loader's lock, where no thread starts to run.
            const char* path = std::getenv("VKM_LOG_GUEST_EARLY");
            if (!path) return;
            Vkm::Log::open(path, "GUEST", Vkm::Log::Level::Info);
            LOG_ERROR("said as the library comes");
        }

        ~Guest() {
            // Where the library's statics are destroyed: as it unloads, and at a program's end by exit and, on Windows, by any end.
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

GUEST_EXPORT void guestCloses() { Vkm::Log::close(); }

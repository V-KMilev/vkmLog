// A program that does not link the log. It runs as host <guest library> <log file> <mode> [<log's library file name>|<second library>], and must end well in each mode:
//   unload: the guest logs and is unloaded. The log's library must stay loaded.
//   quick: the guest logs, and the program ends at once, by quick_exit.
//   early: the guest opens the log and logs an error while it is loaded.
//   late: the guest closes the file while another thread loads the second library, which logs before and after the close.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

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
#else
    #include <dlfcn.h>
    #include <unistd.h>
#endif

namespace {

// Written without the C library, as the guest's is.
void tell(const char* step) {
#if defined(_WIN32)
    DWORD wrote = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), step, static_cast<DWORD>(std::strlen(step)), &wrote, nullptr);
#else
    if (write(STDERR_FILENO, step, std::strlen(step)) < 0) return;
#endif
}

void waitUntilWritten(const char* path, const char* line) {
    std::string text;
    while (text.find(line) == std::string::npos) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::ifstream file(path, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(file), {});
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    using Logs = void (*)(const char* path);
    using Call = void (*)();
    const std::string mode = argv[3];
    // The log goes on at the end of a file that an earlier run left.
    std::remove(argv[2]);

#if defined(_WIN32)
    if (mode == "early") _putenv_s("VKM_LOG_GUEST_EARLY", argv[2]);
    const HMODULE guest = LoadLibraryA(argv[1]);
    if (!guest) return 3;
    const auto find = [guest](const char* name) {
        return reinterpret_cast<void*>(GetProcAddress(guest, name));
    };
#else
    if (mode == "early") setenv("VKM_LOG_GUEST_EARLY", argv[2], 1);
    void* guest = dlopen(argv[1], RTLD_NOW);
    if (!guest) return 3;
    const auto find = [guest](const char* name) { return dlsym(guest, name); };
#endif
    const auto logs    = reinterpret_cast<Logs>(find("guestLogs"));
    const auto flushes = reinterpret_cast<Call>(find("guestFlushes"));
    const auto closes  = reinterpret_cast<Call>(find("guestCloses"));
    if (!logs || !flushes || !closes) return 4;
    if (mode == "early") {
        tell("host: returns from main\n");
        return 0;
    }

    logs(argv[2]);
    if (mode == "quick") {
        // The writer runs once it has written the line, and after the flush it no longer holds the log's lock, which Windows would leave locked.
        waitUntilWritten(argv[2], "from the guest");
        flushes();
        tell("host: ends at once\n");
        std::quick_exit(0);
    }
    if (mode == "late") {
        if (argc != 5) return 2;
        waitUntilWritten(argv[2], "from the guest");
        std::thread loader([argv] {
#if defined(_WIN32)
            const bool loaded = LoadLibraryA(argv[4]) != nullptr;
#else
            const bool loaded = dlopen(argv[4], RTLD_NOW) != nullptr;
#endif
            // The program ends here, because the line that it waits for then never comes.
            if (!loaded) std::_Exit(5);
        });
        // The second library's load then goes on only once the file is closed.
        waitUntilWritten(argv[2], "said as the second library comes");
        closes();
        loader.join();
    }
#if defined(_WIN32)
    FreeLibrary(guest);
#else
    dlclose(guest);
#endif
    if (mode == "unload") {
        if (argc != 5) return 2;
#if defined(_WIN32)
        if (!GetModuleHandleA(argv[4])) return 6;
#else
        if (!dlopen(argv[4], RTLD_NOW | RTLD_NOLOAD)) return 6;
#endif
    }
    tell("host: returns from main\n");
    return 0;
}

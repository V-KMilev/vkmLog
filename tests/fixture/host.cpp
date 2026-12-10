// A program that does not link the log, run as host <guest library> <log file> <unload|quick|early|late> [<log's library file name>|<second library>]. With unload it loads the guest, has it log, unloads it, which must leave the log's library loaded, and returns from main. With quick it has the guest log and, the log's thread running, ends at once, by quick_exit, the guest's file open. With early the guest opens the log and logs an error as it is loaded, and the program returns from main. With late it has the guest log, a thread of its own loads the second library, which must load and logs as it is loaded, and meanwhile it has the guest close the file. Each way it must end, and end well.

#include <chrono>
#include <cstdlib>
#include <cstring>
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

// Said past the C library, as the guest says its steps: a run that hangs shows how far its end came.
void tell(const char* step) {
#if defined(_WIN32)
    DWORD wrote = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), step, static_cast<DWORD>(std::strlen(step)), &wrote, nullptr);
#else
    if (write(STDERR_FILENO, step, std::strlen(step)) < 0) return;
#endif
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    using Logs     = void (*)(const char* path);
    using Closes   = void (*)();
    const std::string mode = argv[3];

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
    const auto logs     = reinterpret_cast<Logs>(find("guestLogs"));
    const auto closes   = reinterpret_cast<Closes>(find("guestCloses"));
    if (!logs || !closes) return 4;
    if (mode == "early") {
        tell("host: returns from main\n");
        return 0;
    }

    logs(argv[2]);
    if (mode == "quick") {
        // Long enough for the log's thread to run, so the end finds a writer that was running.
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        tell("host: ends at once\n");
        std::quick_exit(0);
    }
    if (mode == "late") {
        if (argc != 5) return 2;
        // The writer running, the second library takes a while to load and logs at its end, on Windows under the loader's lock, and this thread closes the file meanwhile.
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        bool loaded = false;
        std::thread loader([argv, &loaded] {
#if defined(_WIN32)
            loaded = LoadLibraryA(argv[4]) != nullptr;
#else
            loaded = dlopen(argv[4], RTLD_NOW) != nullptr;
#endif
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        closes();
        loader.join();
        if (!loaded) return 5;
    }
#if defined(_WIN32)
    FreeLibrary(guest);
#else
    dlclose(guest);
#endif
    if (mode == "unload") {
        if (argc != 5) return 2;
        // The log's library, which came with the guest, stays: its writer thread runs its code to the process's end.
#if defined(_WIN32)
        if (!GetModuleHandleA(argv[4])) return 6;
#else
        if (!dlopen(argv[4], RTLD_NOW | RTLD_NOLOAD)) return 6;
#endif
    }
    tell("host: returns from main\n");
    return 0;
}

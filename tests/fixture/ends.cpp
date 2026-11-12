// ends.cmake runs this as <program> <log file> <lines>, to log that many lines below Error, and as <program> --drain <log file>, to be the console of the first one.
// The drain reads nothing until the first one's main ends, so that one returns from main with lines that its writer has yet to write.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#if defined(_WIN32)
    #include <io.h>
#else
    #include <unistd.h>
#endif

#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

namespace {

class AtEnd {
    public:
        AtEnd() = default;
        ~AtEnd() {
            const std::filesystem::path path = Vkm::Log::filePath();
            if (path.empty()) return;

            // Counted without a flush, because the log's own end came before this and wrote every line.
            std::ifstream file(path, std::ios::binary);
            const auto lines = std::count(
                std::istreambuf_iterator<char>(file),
                std::istreambuf_iterator<char>(),
                '\n'
            );
            LOG_INFO("said at the end, after %d lines", static_cast<int>(lines));
        }

        AtEnd(const AtEnd& other) = delete;
        AtEnd& operator=(const AtEnd& other) = delete;

        AtEnd(AtEnd && other) = delete;
        AtEnd& operator=(AtEnd && other) = delete;
};

const AtEnd g_atEnd;

std::filesystem::path endedPath(const char* log) { return std::string(log) + ".ended"; }

int logLines(const char* path, int lines) {
    // The log's console is stderr, which goes into the pipe to the drain.
#if defined(_WIN32)
    _dup2(_fileno(stdout), _fileno(stderr));
#else
    dup2(fileno(stdout), fileno(stderr));
#endif
    if (!Vkm::Log::open(path, "ENDS", Vkm::Log::Level::Info)) return 2;
    for (int line = 0; line < lines; ++line) LOG_INFO("line %d", line);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    if (std::strcmp(argv[1], "--drain") == 0) {
        while (!std::filesystem::exists(endedPath(argv[2]))) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        char chunk[4096];
        while (std::fread(chunk, 1, sizeof(chunk), stdin) > 0) {}
        return 0;
    }
    const int status = logLines(argv[1], std::atoi(argv[2]));
    std::ofstream(endedPath(argv[1])) << "ended";
    return status;
}

// A program that logs and ends, run by ends.cmake as <program> <log file> <lines>: that many lines below Error from main, then one from the destructor of a static made before the log was first used, which runs after the log's own end has had its writer write every line and says how many lines the file held by then. Run as <program> --drain it is the console the first one writes to, through its stdout, where the first puts its stderr: it reads its input only after a while, so the first ends with lines its writer has yet to write.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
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

            // Counted with no flush: the log's own end, before this one, wrote every line.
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

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--drain") == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        char chunk[4096];
        while (std::fread(chunk, 1, sizeof(chunk), stdin) > 0) {}
        return 0;
    }
    // The log's console, stderr, into the pipe to the console that reads late.
#if defined(_WIN32)
    _dup2(_fileno(stdout), _fileno(stderr));
#else
    dup2(fileno(stdout), fileno(stderr));
#endif
    if (argc != 3 || !Vkm::Log::open(argv[1], "ENDS", Vkm::Log::Level::Info)) return 2;
    const int lines = std::atoi(argv[2]);
    for (int line = 0; line < lines; ++line) LOG_INFO("line %d", line);
    return 0;
}

// What the log wrote, read back by the tests.

#pragma once

#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>

#if defined(_WIN32)
    #include <io.h>
#else
    #include <unistd.h>
#endif

#include "vkm_log/log_file.h"

#include "vkm_test/scratch.h"

/// What the log writes to the console while @p body runs.
inline std::string consoleOf(const std::function<void()>& body) {
    const std::filesystem::path captured = Vkm::Test::scratch() / "console.txt";
    Vkm::Log::flush();
    std::fflush(stderr);
#if defined(_WIN32)
    const int saved = _dup(_fileno(stderr));
    FILE* file = std::fopen(captured.string().c_str(), "wb");
    _dup2(_fileno(file), _fileno(stderr));
    body();
    Vkm::Log::flush();
    std::fflush(stderr);
    _dup2(saved, _fileno(stderr));
    _close(saved);
#else
    const int saved = dup(fileno(stderr));
    FILE* file = std::fopen(captured.string().c_str(), "wb");
    dup2(fileno(file), fileno(stderr));
    body();
    Vkm::Log::flush();
    std::fflush(stderr);
    dup2(saved, fileno(stderr));
    close(saved);
#endif
    std::fclose(file);
    return Vkm::Test::readText(captured);
}

/// The text of the log's file at @p path, with every line logged before.
inline std::string fileText(const std::filesystem::path& path) {
    Vkm::Log::flush();
    return Vkm::Test::readText(path);
}

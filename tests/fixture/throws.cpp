// Checks that a close that throws does not keep the writer held, so the next close returns.
// The log's writer thread never runs here, so a close does the writing itself. The file refuses the write, and then there is no memory for the line that says so.
// The program returns 77, a skip, off Linux and where a sanitizer brings its own operator new and pthread_create.

#include <cstdlib>
#include <new>

#if defined(__linux__)
    #include <dlfcn.h>
    #include <pthread.h>
    #include <unistd.h>
#endif

#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    #define SANITIZED
#elif defined(__has_feature)
    #if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
        #define SANITIZED
    #endif
#endif

#if defined(__linux__) && !defined(SANITIZED)

namespace {

bool g_refused = false;

void* parked(void*) {
    for (;;) pause();
}

} // namespace

void* operator new(std::size_t size) {
    if (g_refused) throw std::bad_alloc();
    if (void* block = std::malloc(size ? size : 1)) return block;
    throw std::bad_alloc();
}

void operator delete(void* block) noexcept {
    std::free(block);
}

void operator delete(void* block, std::size_t) noexcept {
    std::free(block);
}

// Every thread that the program starts is parked at once. The log's writer is the only one.
extern "C" int pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*)(void*), void*) noexcept {
    using Create = int (*)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
    const auto create = reinterpret_cast<Create>(dlsym(RTLD_NEXT, "pthread_create"));
    return create(thread, attr, parked, nullptr);
}

int main() {
    if (!Vkm::Log::open("/dev/full", "THROWS", Vkm::Log::Level::Info)) return 2;
    LOG_INFO("refused by the file");

    bool threw = false;
    g_refused = true;
    try {
        Vkm::Log::close();
    } catch (const std::bad_alloc&) {
        threw = true;
    }
    g_refused = false;
    if (!threw) return 3;
    Vkm::Log::close();
    return 0;
}

#else

int main() {
    return 77;
}

#endif

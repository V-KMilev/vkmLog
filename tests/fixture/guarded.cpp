// Compiled, never linked. The guard must keep out a copy that reads past the struct. If the compiler did not know the guard's false, it would warn about that copy, and -Werror would fail it.

#include "vkm_log/assert.h"

#include <cstddef>
#include <cstring>

namespace {

struct Held {
    unsigned int count;
    unsigned int items[4];
};

unsigned char sent[64];

void send(const Held& data, std::size_t count) {
    if (!VKM_GUARD(count <= sizeof(Held), "%zu bytes read of a %zu byte block", count, sizeof(Held))) return;
    std::memcpy(sent, &data, count);
}

} // namespace

void sendPastTheEnd() {
    send(Held{2, {5, 6, 7, 8}}, sizeof(Held) + 1);
}

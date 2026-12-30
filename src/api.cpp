#include "pulsar/api.h"
#include "pulsar/music.hpp"
#include <algorithm>
#include <cstdio>
#include <stdexcept>
extern "C" int pulsar_compile(const char *source, int address, unsigned char *out, size_t capacity,
                              char *error, size_t error_size) {
    try {
        if (!source || !out) throw std::invalid_argument("missing compiler buffer");
        auto bytes = pulsar::compile(source).link(address);
        if (bytes.size() > capacity) throw std::length_error("output buffer too small");
        std::copy(bytes.begin(), bytes.end(), out);
        return static_cast<int>(bytes.size());
    } catch (const std::exception &e) {
        if (error && error_size) std::snprintf(error, error_size, "%s", e.what());
        return -1;
    }
}

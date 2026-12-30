#pragma once
#include <stddef.h>

#ifdef _WIN32
#ifdef PULSAR_EXPORTS
#define PULSAR_API __declspec(dllexport)
#else
#define PULSAR_API __declspec(dllimport)
#endif
#else
#define PULSAR_API __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C" {
#endif
// Returns the byte count or -1. Buffers belong to the caller. Diagnostics are UTF-8.
PULSAR_API int pulsar_compile(const char *source, int address, unsigned char *out, size_t capacity,
                              char *error, size_t error_size);
#ifdef __cplusplus
}
#endif

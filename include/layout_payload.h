#pragma once
#include <stdint.h>
#include <stdio.h>

#define LAYOUT_LORA_MARKER 0x4D
#define LAYOUT_LORA_HEADER 3 // marker, version major, minor

struct LayoutEntry
{
    uint8_t id;
    uint8_t port;
};

inline size_t encodeLayout(uint8_t *buffer, size_t capacity, const LayoutEntry entries[],
                           size_t n, const char *version)
{
    if (capacity < LAYOUT_LORA_HEADER + 2 * n)
        return 0;

    unsigned major = 0, minor = 0; // TAC_VERSION is "major.minor", e.g. "2.00"
    sscanf(version, "%u.%u", &major, &minor);

    size_t length = 0;
    buffer[length++] = LAYOUT_LORA_MARKER;
    buffer[length++] = (uint8_t)major;
    buffer[length++] = (uint8_t)minor;
    for (size_t i = 0; i < n; i++)
    {
        buffer[length++] = entries[i].id;
        buffer[length++] = entries[i].port;
    }
    return length;
}

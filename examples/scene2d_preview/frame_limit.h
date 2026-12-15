#ifndef HENKA_PREVIEW_FRAME_LIMIT_H
#define HENKA_PREVIEW_FRAME_LIMIT_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#define HENKA_PREVIEW_MAX_FRAMES UINT32_C(100000)
/* Explicit bounded automation only. Zero is reserved for interactive mode. */
static bool preview_parse_frame_limit(const char* text, uint32_t* out)
{
    uint32_t value = 0U;
    if (text == NULL || out == NULL || *text == '\0') return false;
    for (size_t i = 0U; text[i] != '\0'; ++i)
    {
        if (i >= 6U || text[i] < '0' || text[i] > '9') return false;
        const uint32_t digit = (uint32_t)(text[i] - '0');
        if (value > (HENKA_PREVIEW_MAX_FRAMES - digit) / 10U) return false;
        value = value * 10U + digit;
    }
    if (value == 0U) return false;
    *out = value;
    return true;
}
#endif

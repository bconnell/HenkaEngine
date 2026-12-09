#ifndef HENKA_ANIMATION_WORKBENCH_NUMERIC_FIELDS_H
#define HENKA_ANIMATION_WORKBENCH_NUMERIC_FIELDS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static inline bool clip_parse_uint(const char* text,size_t capacity,uint64_t maximum,uint64_t* out)
{
    uint64_t n=0U;
    if (!text || !capacity || !out || !text[0]) return false;
    for (size_t i=0U;i<capacity;++i)
    {
        const char c=text[i];
        if (!c) { *out=n; return true; }
        if (c<'0' || c>'9') return false;
        const uint64_t digit=(uint64_t)(c-'0');
        if (digit>maximum || n>(maximum-digit)/10U) return false;
        n=n*10U+digit;
    }
    return false;
}
#endif

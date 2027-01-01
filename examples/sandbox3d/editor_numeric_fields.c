#include "editor_numeric_fields.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>

#define SANDBOX3D_MAX_LOOP_CUT_COUNT 1024U

bool sandbox3d_parse_loop_cut_factor(
    const char* text,
    float* out_factor)
{
    char* end = NULL;
    float factor;

    if (text == NULL || out_factor == NULL || text[0] == '\0')
    {
        return false;
    }

    errno = 0;
    factor = strtof(text, &end);
    if (errno == ERANGE || end == NULL || *end != '\0' ||
        !isfinite(factor) || factor <= 0.0f || factor >= 1.0f)
    {
        return false;
    }

    *out_factor = factor;
    return true;
}

bool sandbox3d_parse_loop_cut_count(
    const char* text,
    size_t* out_count)
{
    char* end = NULL;
    unsigned long count;

    if (text == NULL || out_count == NULL || text[0] == '\0')
    {
        return false;
    }

    /* strtoul accepts a leading minus and unsigned modular negation can
     * make a huge negative magnitude look like a small positive count. */
    const char* number = text;
    while (isspace((unsigned char)*number)) ++number;
    if (*number == '-') return false;

    errno = 0;
    count = strtoul(text, &end, 10);
    if (errno == ERANGE || end == NULL || *end != '\0' || count == 0UL ||
        count > (unsigned long)SANDBOX3D_MAX_LOOP_CUT_COUNT)
    {
        return false;
    }

    *out_count = (size_t)count;
    return true;
}

bool sandbox3d_parse_edge_slide_factor(
    const char* text,
    float* out_factor)
{
    char* end = NULL;
    float factor;

    if (text == NULL || out_factor == NULL || text[0] == '\0')
    {
        return false;
    }

    errno = 0;
    factor = strtof(text, &end);
    if (errno == ERANGE || end == NULL || *end != '\0' ||
        !isfinite(factor) || factor <= -1.0f || factor >= 1.0f)
    {
        return false;
    }

    *out_factor = factor;
    return true;
}

bool sandbox3d_parse_edge_split_factor(
    const char* text,
    float* out_factor)
{
    char* end = NULL;
    float factor;

    if (text == NULL || out_factor == NULL || text[0] == '\0')
    {
        return false;
    }

    errno = 0;
    factor = strtof(text, &end);
    if (errno == ERANGE || end == NULL || *end != '\0' ||
        !isfinite(factor) || factor <= 0.0f || factor >= 1.0f)
    {
        return false;
    }

    *out_factor = factor;
    return true;
}

bool sandbox3d_parse_vertex_smooth_factor(
    const char* text,
    float* out_factor)
{
    char* end = NULL;
    float factor;

    if (text == NULL || out_factor == NULL || text[0] == '\0')
    {
        return false;
    }

    errno = 0;
    factor = strtof(text, &end);
    if (errno == ERANGE || end == NULL || *end != '\0' ||
        !isfinite(factor) || factor < 0.0f || factor > 1.0f)
    {
        return false;
    }

    *out_factor = factor;
    return true;
}

bool sandbox3d_parse_finite_float(
    const char* text,
    float* out_value)
{
    char* end = NULL;
    float value;

    if (text == NULL || out_value == NULL || text[0] == '\0')
    {
        return false;
    }

    errno = 0;
    value = strtof(text, &end);
    if (errno == ERANGE || end == NULL || *end != '\0' || !isfinite(value))
    {
        return false;
    }

    *out_value = value;
    return true;
}

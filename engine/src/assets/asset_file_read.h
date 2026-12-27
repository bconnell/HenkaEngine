#ifndef HENKA_ASSET_FILE_READ_H
#define HENKA_ASSET_FILE_READ_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <henka/memory.h>
#include "../core/checked.h"

/* Read until the actual end of the file. Chunk size controls I/O granularity,
 * not the maximum supported source. The caller owns the returned buffer. */
static inline char* henka_asset_read_file(const char* path, bool reject_nul, size_t* out_size)
{
    unsigned char chunk[16384];
    char* buffer = NULL;
    size_t length = 0U;
    size_t capacity = 0U;
    FILE* file = NULL;

    if (out_size != NULL) *out_size = 0U;
    if (path == NULL) return NULL;
#if defined(_WIN32)
    if (fopen_s(&file, path, "rb") != 0) return NULL;
#else
    file = fopen(path, "rb");
#endif
    if (file == NULL) return NULL;

    for (;;)
    {
        const size_t bytes_read = fread(chunk, 1U, sizeof(chunk), file);
        size_t next_length;
        size_t required;
        size_t next_capacity;

        /* Text callers reject embedded NUL, binary callers preserve every byte. */
        if (ferror(file) || (reject_nul && memchr(chunk, '\0', bytes_read) != NULL) ||
            !henka_checked_size_add(length, bytes_read, &next_length) ||
            !henka_checked_size_add(next_length, 1U, &required) ||
            !henka_checked_capacity(capacity, required, sizeof(chunk), (size_t)PTRDIFF_MAX, &next_capacity))
        {
            goto failure;
        }
        if (next_capacity != capacity)
        {
            char* resized = henka_realloc(buffer, next_capacity);
            if (resized == NULL)
            {
                goto failure;
            }
            buffer = resized;
            capacity = next_capacity;
        }
        memcpy(buffer + length, chunk, bytes_read);
        length = next_length;

        if (bytes_read < sizeof(chunk))
        {
            if (!feof(file))
            {
                goto failure;
            }
            break;
        }
    }

    if (fclose(file) != 0)
    {
        henka_free(buffer);
        return NULL;
    }
    buffer[length] = '\0';
    if (out_size != NULL) *out_size = length;
    return buffer;

failure:
    (void)fclose(file);
    henka_free(buffer);
    return NULL;
}

#endif

#ifndef HENKA_AUTHORING_OUTPUT_H
#define HENKA_AUTHORING_OUTPUT_H

#include <stdbool.h>
#include <stdio.h>

/* Consume the stream on every path, even if writing or flushing failed.
 * The caller may publish the temporary file only on success. */
static inline bool authoring_output_finish(FILE* file, bool written)
{
    if (file == NULL) return false;
    const bool flushed = written && fflush(file) == 0;
    const bool closed = fclose(file) == 0;
    return flushed && closed;
}

#endif

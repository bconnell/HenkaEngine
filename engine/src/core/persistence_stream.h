#ifndef HENKA_PERSISTENCE_STREAM_H
#define HENKA_PERSISTENCE_STREAM_H

#include <henka/result.h>
#include <stdio.h>

typedef henka_result (*henka_persistence_stream_writer)(FILE* file, const void* context);
/* The callback borrows the reserved file. This owner alone flushes, closes
 * and publishes or removes its reserved temporary. */
henka_result henka_persistence_write_atomic_stream(const char* path,
    henka_persistence_stream_writer writer, const void* context);

#endif

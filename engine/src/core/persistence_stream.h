#ifndef HENKA_PERSISTENCE_STREAM_H
#define HENKA_PERSISTENCE_STREAM_H

#include <henka/result.h>
#include <stdio.h>
#include <stdbool.h>

/* Exact canonical lexical check, no allocation or filesystem access. */
bool henka_persistence_is_canonical_relative_path(const char* relative);

/* Shared renderer-free directory authority. Existing non-directory entries are errors. */
henka_result henka_persistence_create_directory_tree(const char* path);

#define HENKA_PERSISTENCE_SLOT_PATH_CAPACITY 96U
henka_result henka_persistence_slot_relative_path(const char* slot_name,
    char out_path[HENKA_PERSISTENCE_SLOT_PATH_CAPACITY]);

typedef henka_result (*henka_persistence_stream_writer)(FILE* file, const void* context);
/* The callback borrows the reserved file. This owner alone flushes, closes
 * and publishes or removes its reserved temporary. */
henka_result henka_persistence_write_atomic_stream(const char* path,
    henka_persistence_stream_writer writer, const void* context);

/* Same unique temp and flush contract, but a new destination must not
 * already exist. Uses the existing same-volume no-clobber publication. */
henka_result henka_persistence_write_atomic_stream_new(const char* path,
    henka_persistence_stream_writer writer,const void* context);

/* Fixed-suffix asset publication retains caller format and exclusive ownership. */
typedef henka_result (*henka_persistence_asset_encoder)(
    const void* source, void* bytes, size_t capacity, size_t* out_size);
bool henka_persistence_ranges_overlap(const void* a, size_t n, const void* b, size_t m);
henka_result henka_persistence_read_confined_bytes(const char* root, const char* relative,
    void* bytes, size_t limit, size_t* out_size);
henka_result henka_persistence_write_confined_asset(const char* root, const char* relative,
    const char* suffix, const void* source, void* bytes, size_t capacity,
    henka_persistence_asset_encoder encode, bool replace);

#endif

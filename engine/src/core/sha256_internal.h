#ifndef HENKA_SHA256_INTERNAL_H
#define HENKA_SHA256_INTERNAL_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Streaming integrity digest for native artifacts; not a signature or authority. */
typedef struct henka_sha256_state {
    uint32_t words[8];
    uint64_t bit_count;
    uint8_t block[64U];
    size_t block_size;
    bool initialized;
} henka_sha256_state;
bool henka_sha256_init(henka_sha256_state* state);
bool henka_sha256_update(henka_sha256_state* state, const void* bytes, size_t byte_count);
bool henka_sha256_final(henka_sha256_state* state, char out_hex[65U]);
#endif

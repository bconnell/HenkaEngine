#ifndef HENKA_MEMORY_H
#define HENKA_MEMORY_H

#include <stddef.h>

/* Each successful non-NULL allocation is counted until freed. Zero-sized
 * malloc/calloc follow the C allocator; calloc overflow is rejected.
 * realloc with size zero frees its input (if any), returns NULL, and never
 * allocates. Nonzero realloc failure preserves the input allocation.
 * Inputs to free/realloc must be NULL or live allocations of this API. */
void* henka_malloc(size_t size);
void* henka_calloc(size_t count, size_t size);
void* henka_realloc(void* pointer, size_t size);
void henka_free(void* pointer);
size_t henka_memory_get_allocation_count(void);
void henka_memory_report_leaks(void);

#endif

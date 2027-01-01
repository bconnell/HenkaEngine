#ifndef HENKA_RESOURCES_H
#define HENKA_RESOURCES_H

#include <stdbool.h>
#include <stdint.h>
#include <henka/result.h>

/* A zero value is not a substitute for unavailable telemetry. Check the
 * corresponding validity bit, including when a measured value is zero. */
typedef enum henka_system_resource_field
{
    HENKA_RESOURCE_LOGICAL_PROCESSORS = 1U << 0,
    HENKA_RESOURCE_PHYSICAL_TOTAL = 1U << 1,
    HENKA_RESOURCE_PHYSICAL_AVAILABLE = 1U << 2,
    HENKA_RESOURCE_COMMIT_AVAILABLE = 1U << 3,
    HENKA_RESOURCE_ADDRESS_SPACE_AVAILABLE = 1U << 4
} henka_system_resource_field;

typedef struct henka_system_resources
{
    uint32_t known_fields;
    uint32_t logical_processors;
    uint64_t physical_total_bytes;
    uint64_t physical_available_bytes;
    uint64_t commit_available_bytes;
    uint64_t address_space_available_bytes;
} henka_system_resources;

/* CPU memory for this process only, excluding separate child processes and
 * GPU counters. Linux resident/high-water values are OS-reported estimates;
 * private commit is only available where the OS measures that quantity. */
typedef enum henka_process_memory_field
{
    HENKA_PROCESS_RESIDENT = 1U << 0,
    HENKA_PROCESS_PEAK_RESIDENT = 1U << 1,
    HENKA_PROCESS_PRIVATE_COMMIT = 1U << 2,
    HENKA_PROCESS_RESIDENT_ESTIMATED = 1U << 3
} henka_process_memory_field;

typedef struct henka_process_memory
{
    uint32_t known_fields;
    uint64_t resident_bytes;
    uint64_t peak_resident_bytes;
    uint64_t private_commit_bytes;
} henka_process_memory;

typedef struct henka_storage_resources
{
    uint64_t volume_total_bytes;
    uint64_t available_to_caller_bytes;
} henka_storage_resources;

/* The graphics context reports actual feature limits, not guessed VRAM.
 * Memory accounting and video-memory capacity are distinct quantities. */
typedef struct henka_graphics_limits
{
    int max_fragment_texture_image_units;
    int max_combined_texture_image_units;
    int max_draw_buffers;
    int max_color_attachments;
    int max_texture_size;
    int max_cube_map_texture_size;
} henka_graphics_limits;

/* Fresh read-only host snapshot; unsupported or failed individual probes
 * leave their validity bits clear. Logical processors are online host CPUs,
 * not a promise that every CPU is available to this process. */
/* Fresh read-only snapshot of the calling instance. Unsupported fields remain unknown. */
henka_result henka_process_memory_query(henka_process_memory* out);

henka_result henka_system_resources_query(henka_system_resources* out);
/* Queries the volume containing an existing directory. UTF-8 path on
 * Windows; native path bytes on POSIX. No files are created. */
henka_result henka_storage_resources_query(const char* directory, henka_storage_resources* out);

/* Advises how many additional working bytes could be scheduled from the
 * measured available resources, after the caller's requested reserve.
 * Does not reject a user's asset, reserve memory or guarantee allocation.
 * False means no availability telemetry; output is then unchanged. */
bool henka_system_resources_working_bytes(const henka_system_resources* resources,
    uint64_t reserve_bytes, uint64_t* out_bytes);

#endif

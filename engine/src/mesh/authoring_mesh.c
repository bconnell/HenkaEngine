#if !defined(_WIN32)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#endif

#include <henka/authoring_mesh.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <stdatomic.h>
#include <unistd.h>
#endif

#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/resources.h>

#include "../core/checked.h"
#include "authoring_mesh_internal.h"
#include "authoring_output.h"
#include "authoring_mesh_stream.h"

#define HENKA_AUTHORING_MESH_FILE_VERSION 8U
#define HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION 2U
#define HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V3 3U
#define HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V4 4U
#define HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V5 5U
#define HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V6 6U
#define HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V7 7U
#define HENKA_AUTHORING_MESH_LEGACY_MAX_FACE_CORNERS 32U
#define HENKA_AUTHORING_TEMP_BASENAME_CAPACITY 32U

#ifdef _WIN32
static volatile LONG g_authoring_save_sequence = 0L;
static volatile LONG64 g_authoring_mesh_instance_sequence = 0L;
#else
static atomic_uint g_authoring_save_sequence = 0U;
static atomic_uint_fast64_t g_authoring_mesh_instance_sequence = 0U;
#endif

typedef struct authoring_edge_lookup_entry
{
    henka_authoring_vertex_id low;
    henka_authoring_vertex_id high;
    henka_authoring_edge_id edge_id;
    bool occupied;
} authoring_edge_lookup_entry;

typedef enum authoring_id_lookup_state
{
    AUTHORING_ID_LOOKUP_EMPTY = 0U,
    AUTHORING_ID_LOOKUP_OCCUPIED
} authoring_id_lookup_state;

typedef struct authoring_id_lookup_entry
{
    uint32_t id;
    size_t physical_slot;
    authoring_id_lookup_state state;
} authoring_id_lookup_entry;

typedef struct authoring_material_slot_entry
{
    henka_authoring_material_slot_id id;
    char* asset_path;
} authoring_material_slot_entry;

typedef struct authoring_region_material_binding
{
    uint32_t region_id;
    henka_authoring_material_slot_id slot_id;
} authoring_region_material_binding;

typedef struct authoring_evaluation_face
{
    size_t face_index;
    henka_authoring_material_slot_id material_slot_id;
} authoring_evaluation_face;

struct henka_authoring_mesh
{
    henka_authoring_mesh_desc desc;
    uint64_t instance_id;
    uint64_t lineage_id;
    henka_authoring_vertex* vertices;
    henka_authoring_edge* edges;
    henka_authoring_face* faces;
    authoring_id_lookup_entry* vertex_lookup;
    authoring_id_lookup_entry* edge_id_lookup;
    authoring_id_lookup_entry* face_lookup;
    size_t vertex_lookup_capacity;
    size_t edge_id_lookup_capacity;
    size_t face_lookup_capacity;
    authoring_edge_lookup_entry* edge_lookup;
    size_t edge_lookup_capacity;
    bool edge_lookup_ready;
    size_t active_vertices;
    size_t active_edges;
    size_t active_faces;
    /* All slots below this derived cursor are active. */
    size_t next_free_vertex_slot;
    size_t next_unused_edge_slot;
    size_t next_inactive_edge_slot;
    size_t next_free_face_slot;
    henka_authoring_vertex_id next_vertex_id;
    henka_authoring_edge_id next_edge_id;
    henka_authoring_face_id next_face_id;
    authoring_material_slot_entry* material_slots;
    size_t material_slot_count;
    size_t material_slot_capacity;
    authoring_region_material_binding* region_material_bindings;
    size_t region_material_binding_count;
    size_t region_material_binding_capacity;
    henka_authoring_material_slot_id next_material_slot_id;
};

static bool authoring_material_path_valid(const char* path)
{
    size_t length;
    size_t component_start = 0U;
    size_t index;

    if (path == NULL || path[0] == '\0' ||
        path[0] == '/' || path[0] == '\\')
    {
        return false;
    }
    length = strlen(path);
    if (length >= HENKA_AUTHORING_MATERIAL_ASSET_PATH_BYTES)
    {
        return false;
    }
    for (index = 0U; index <= length; ++index)
    {
        const char value = path[index];
        if (value != '\0' &&
            (value == ':' || (unsigned char)value < 0x20U ||
                value == '<' || value == '>' || value == '"' || value == '|' ||
                value == '?' || value == '*'))
        {
            return false;
        }
        if (value == '/' || value == '\\' || value == '\0')
        {
            const size_t component_length = index - component_start;
            if (component_length == 0U ||
                (component_length == 1U && path[component_start] == '.') ||
                (component_length == 2U && path[component_start] == '.' &&
                    path[component_start + 1U] == '.'))
            {
                return false;
            }
            component_start = index + 1U;
        }
    }
    return true;
}

static size_t authoring_material_slot_index(
    const henka_authoring_mesh* mesh,
    henka_authoring_material_slot_id slot_id)
{
    if (mesh == NULL || (size_t)slot_id >= mesh->material_slot_count ||
        mesh->material_slots[slot_id].id != slot_id)
    {
        return SIZE_MAX;
    }
    return (size_t)slot_id;
}

static size_t authoring_region_binding_lower_bound(
    const henka_authoring_mesh* mesh,
    uint32_t region_id,
    bool* out_found)
{
    size_t first = 0U;
    size_t count = mesh != NULL ? mesh->region_material_binding_count : 0U;

    if (out_found != NULL)
    {
        *out_found = false;
    }
    while (count > 0U)
    {
        const size_t step = count / 2U;
        const size_t middle = first + step;
        if (mesh->region_material_bindings[middle].region_id < region_id)
        {
            first = middle + 1U;
            count -= step + 1U;
        }
        else
        {
            count = step;
        }
    }
    if (out_found != NULL && mesh != NULL &&
        first < mesh->region_material_binding_count &&
        mesh->region_material_bindings[first].region_id == region_id)
    {
        *out_found = true;
    }
    return first;
}

static henka_authoring_material_slot_id authoring_region_material_slot(
    const henka_authoring_mesh* mesh,
    uint32_t region_id)
{
    bool found = false;
    const size_t binding_index = authoring_region_binding_lower_bound(
        mesh, region_id, &found);
    return found
        ? mesh->region_material_bindings[binding_index].slot_id
        : HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID;
}

static int authoring_evaluation_face_compare(const void* left, const void* right)
{
    const authoring_evaluation_face* left_face = left;
    const authoring_evaluation_face* right_face = right;
    if (left_face->material_slot_id < right_face->material_slot_id)
    {
        return -1;
    }
    if (left_face->material_slot_id > right_face->material_slot_id)
    {
        return 1;
    }
    if (left_face->face_index < right_face->face_index)
    {
        return -1;
    }
    if (left_face->face_index > right_face->face_index)
    {
        return 1;
    }
    return 0;
}

static bool authoring_material_reserve(
    void** inout_storage,
    size_t* inout_capacity,
    size_t current_count,
    size_t required_count,
    size_t element_size)
{
    size_t new_capacity;
    size_t allocation_size;
    void* replacement;

    if (inout_storage == NULL || inout_capacity == NULL || element_size == 0U ||
        current_count > *inout_capacity)
    {
        return false;
    }
    if (required_count <= *inout_capacity)
    {
        return true;
    }
    if (!henka_checked_array_capacity(*inout_capacity, required_count, 4U,
            element_size, UINT32_MAX, &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, element_size, &allocation_size))
    {
        return false;
    }
    replacement = henka_malloc(allocation_size);
    if (replacement == NULL)
    {
        return false;
    }
    if (*inout_storage != NULL && current_count > 0U)
    {
        memcpy(replacement, *inout_storage, current_count * element_size);
    }
    henka_free(*inout_storage);
    *inout_storage = replacement;
    *inout_capacity = new_capacity;
    return true;
}

static henka_result authoring_copy_material_assignments(
    const henka_authoring_mesh* source,
    henka_authoring_mesh* destination)
{
    authoring_material_slot_entry* slots = NULL;
    authoring_region_material_binding* region_bindings = NULL;
    size_t slot_bytes = 0U;
    size_t binding_bytes = 0U;
    size_t index;

    if (source == NULL || destination == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (source == destination)
    {
        return HENKA_SUCCESS;
    }
    if ((source->material_slot_count > 0U && source->material_slots == NULL) ||
        (source->region_material_binding_count > 0U &&
         source->region_material_bindings == NULL))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (source->material_slot_count > 0U)
    {
        if (!henka_checked_size_multiply(
                source->material_slot_count, sizeof(*slots), &slot_bytes))
        {
            return HENKA_ERROR_LIMIT;
        }
        slots = henka_malloc(slot_bytes);
        if (slots != NULL) memset(slots, 0, slot_bytes);
        if (slots == NULL)
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        for (index = 0U; index < source->material_slot_count; ++index)
        {
            const authoring_material_slot_entry* source_slot =
                &source->material_slots[index];
            slots[index].id = source_slot->id;
            if (source_slot->asset_path != NULL)
            {
                size_t path_bytes;
                if (!henka_checked_size_add(
                        strlen(source_slot->asset_path), 1U, &path_bytes))
                {
                    goto limit_failure;
                }
                slots[index].asset_path = henka_malloc(path_bytes);
                if (slots[index].asset_path == NULL)
                {
                    goto allocation_failure;
                }
                memcpy(slots[index].asset_path, source_slot->asset_path, path_bytes);
            }
        }
    }
    if (source->region_material_binding_count > 0U)
    {
        if (!henka_checked_size_multiply(
                source->region_material_binding_count,
                sizeof(*region_bindings),
                &binding_bytes))
        {
            goto limit_failure;
        }
        region_bindings = henka_malloc(binding_bytes);
        if (region_bindings == NULL)
        {
            goto allocation_failure;
        }
        memcpy(
            region_bindings,
            source->region_material_bindings,
            binding_bytes);
    }

    for (index = 0U; index < destination->material_slot_count; ++index)
    {
        henka_free(destination->material_slots[index].asset_path);
    }
    henka_free(destination->material_slots);
    henka_free(destination->region_material_bindings);
    destination->material_slots = slots;
    destination->material_slot_count = source->material_slot_count;
    destination->material_slot_capacity = source->material_slot_count;
    destination->region_material_bindings = region_bindings;
    destination->region_material_binding_count =
        source->region_material_binding_count;
    destination->region_material_binding_capacity =
        source->region_material_binding_count;
    destination->next_material_slot_id = source->next_material_slot_id;
    return HENKA_SUCCESS;

limit_failure:
    if (slots != NULL)
    {
        for (index = 0U; index < source->material_slot_count; ++index)
        {
            henka_free(slots[index].asset_path);
        }
    }
    henka_free(slots);
    henka_free(region_bindings);
    return HENKA_ERROR_LIMIT;

allocation_failure:
    if (slots != NULL)
    {
        for (index = 0U; index < source->material_slot_count; ++index)
        {
            henka_free(slots[index].asset_path);
        }
    }
    henka_free(slots);
    henka_free(region_bindings);
    return HENKA_ERROR_OUT_OF_MEMORY;
}

static bool authoring_finite_vec2(henka_vec2 value)
{
    return isfinite(value.x) && isfinite(value.y);
}

static bool authoring_finite_vec3(henka_vec3 value)
{
    return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

static uint64_t authoring_next_mesh_instance_id(void)
{
#ifdef _WIN32
    for (;;)
    {
        const LONG64 current = InterlockedCompareExchange64(
            &g_authoring_mesh_instance_sequence, 0L, 0L);
        if (current < 0L || current == INT64_MAX)
        {
            return 0U;
        }
        if (current == 0L)
        {
            if (InterlockedCompareExchange64(
                    &g_authoring_mesh_instance_sequence, 1L, 0L) == 0L)
            {
                return 1U;
            }
            continue;
        }
        if (InterlockedCompareExchange64(
                &g_authoring_mesh_instance_sequence, current + 1L, current) == current)
        {
            return (uint64_t)(current + 1L);
        }
    }
#else
    uint_fast64_t current = atomic_load_explicit(
        &g_authoring_mesh_instance_sequence, memory_order_relaxed);
    for (;;)
    {
        if (current == UINT64_MAX)
        {
            return 0U;
        }
        if (current == 0U)
        {
            if (atomic_compare_exchange_weak_explicit(
                    &g_authoring_mesh_instance_sequence,
                    &current,
                    1U,
                    memory_order_relaxed,
                    memory_order_relaxed))
            {
                return 1U;
            }
            continue;
        }
        if (atomic_compare_exchange_weak_explicit(
                &g_authoring_mesh_instance_sequence,
                &current,
                current + 1U,
                memory_order_relaxed,
                memory_order_relaxed))
        {
            return (uint64_t)(current + 1U);
        }
    }
#endif
}

static bool authoring_desc_valid(const henka_authoring_mesh_desc* desc)
{
    /* Zero and UINT32_MAX are reserved logical component IDs. Serialized
     * capacities remain uint32. Actual arrays must also fit size_t. */
    return desc && desc->max_vertices &&
        desc->max_vertices<=henka_checked_array_maximum(sizeof(henka_authoring_vertex),UINT32_MAX-1U) &&
        desc->max_edges &&
        desc->max_edges<=henka_checked_array_maximum(sizeof(henka_authoring_edge),UINT32_MAX-1U) &&
        desc->max_faces &&
        desc->max_faces<=henka_checked_array_maximum(sizeof(henka_authoring_face),UINT32_MAX-1U) &&
        desc->max_face_corners>=3U &&
        desc->max_face_corners<=henka_checked_array_maximum(sizeof(henka_vec2),UINT32_MAX-1U);
}

static bool authoring_file_has_stable_component_ids(uint32_t version)
{
    return version >= HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V4 &&
        version <= HENKA_AUTHORING_MESH_FILE_VERSION;
}

static bool authoring_file_has_edge_seams(uint32_t version)
{
    return version >= HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V6 &&
        version <= HENKA_AUTHORING_MESH_FILE_VERSION;
}

static bool authoring_file_has_material_bindings(uint32_t version)
{
    return version == HENKA_AUTHORING_MESH_FILE_VERSION;
}

static bool authoring_file_desc_valid(
    uint32_t version,
    const henka_authoring_mesh_desc* desc)
{
    return authoring_desc_valid(desc) &&
        (version == HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V7 ||
         version == HENKA_AUTHORING_MESH_FILE_VERSION ||
         desc->max_face_corners <= HENKA_AUTHORING_MESH_LEGACY_MAX_FACE_CORNERS);
}

static size_t authoring_id_lookup_hash(uint32_t id, size_t capacity)
{
    uint64_t key = (uint64_t)id * UINT64_C(0x9e3779b97f4a7c15);
    key ^= key >> 30U;
    key *= UINT64_C(0xbf58476d1ce4e5b9);
    key ^= key >> 27U;
    return (size_t)(key & (uint64_t)(capacity - 1U));
}

static size_t authoring_id_lookup_find(
    const authoring_id_lookup_entry* entries,
    size_t capacity,
    uint32_t id)
{
    size_t probe;

    if (entries == NULL || capacity == 0U || id == 0U || id == HENKA_AUTHORING_INVALID_ID)
    {
        return SIZE_MAX;
    }

    probe = authoring_id_lookup_hash(id, capacity);
    for (size_t attempt = 0U; attempt < capacity; ++attempt)
    {
        const authoring_id_lookup_entry* entry = &entries[probe];
        if (entry->state == AUTHORING_ID_LOOKUP_EMPTY)
        {
            return SIZE_MAX;
        }
        if (entry->state == AUTHORING_ID_LOOKUP_OCCUPIED && entry->id == id)
        {
            return entry->physical_slot;
        }
        probe = (probe + 1U) & (capacity - 1U);
    }
    return SIZE_MAX;
}

static bool authoring_id_lookup_insert(
    authoring_id_lookup_entry* entries,
    size_t capacity,
    uint32_t id,
    size_t physical_slot)
{
    size_t probe;

    if (entries == NULL || capacity == 0U || id == 0U || id == HENKA_AUTHORING_INVALID_ID ||
        physical_slot == SIZE_MAX)
    {
        return false;
    }

    probe = authoring_id_lookup_hash(id, capacity);
    for (size_t attempt = 0U; attempt < capacity; ++attempt)
    {
        authoring_id_lookup_entry* entry = &entries[probe];
        if (entry->state == AUTHORING_ID_LOOKUP_OCCUPIED)
        {
            if (entry->id == id)
            {
                return false;
            }
        }
        else
        {
            entry->id = id;
            entry->physical_slot = physical_slot;
            entry->state = AUTHORING_ID_LOOKUP_OCCUPIED;
            return true;
        }
        probe = (probe + 1U) & (capacity - 1U);
    }
    return false;
}

static bool authoring_id_lookup_remove(
    authoring_id_lookup_entry* entries,
    size_t capacity,
    uint32_t id)
{
    size_t probe;

    if (entries == NULL || capacity == 0U || id == 0U || id == HENKA_AUTHORING_INVALID_ID)
    {
        return false;
    }

    probe = authoring_id_lookup_hash(id, capacity);
    for (size_t attempt = 0U; attempt < capacity; ++attempt)
    {
        const authoring_id_lookup_entry* entry = &entries[probe];
        if (entry->state == AUTHORING_ID_LOOKUP_EMPTY)
        {
            return false;
        }
        if (entry->state == AUTHORING_ID_LOOKUP_OCCUPIED && entry->id == id)
        {
            /* Back-shift only mappings whose linear probe path crosses the
             * hole. Distances are modulo this power-of-two capacity, so
             * clusters wrapping at the end of the table remain searchable.
             * No tombstones accumulate during long-lived mesh editing, and
             * neither physical components nor their logical IDs are moved. */
            const size_t mask = capacity - 1U;
            size_t hole = probe;
            size_t scan = (probe + 1U) & mask;
            for (size_t count = 1U; count < capacity; ++count)
            {
                const authoring_id_lookup_entry* next = &entries[scan];
                if (next->state == AUTHORING_ID_LOOKUP_EMPTY)
                {
                    break;
                }
                const size_t home = authoring_id_lookup_hash(next->id, capacity);
                if (((hole - home) & mask) < ((scan - home) & mask))
                {
                    entries[hole] = *next;
                    hole = scan;
                }
                scan = (scan + 1U) & mask;
            }
            entries[hole] = (authoring_id_lookup_entry){0};
            return true;
        }
        probe = (probe + 1U) & (capacity - 1U);
    }
    return false;
}

static void authoring_id_lookup_clear(authoring_id_lookup_entry* entries, size_t capacity)
{
    if (entries != NULL && capacity > 0U)
    {
        memset(entries, 0, capacity * sizeof(*entries));
    }
}

static size_t authoring_vertex_slot(const henka_authoring_mesh* mesh, henka_authoring_vertex_id id)
{
    if (mesh == NULL || id == 0U || id == HENKA_AUTHORING_INVALID_ID)
        return SIZE_MAX;
    /* Fresh and unchanged dense meshes commonly retain their original
     * physical slot. Verify the exact component identity before avoiding a
     * hash probe; reused/holey/high-ID storage still uses the canonical map. */
    const size_t direct = (size_t)id - 1U;
    if (direct < mesh->desc.max_vertices && mesh->vertices[direct].active &&
        mesh->vertices[direct].id == id)
        return direct;
    return authoring_id_lookup_find(mesh->vertex_lookup, mesh->vertex_lookup_capacity, id);
}

static size_t authoring_edge_slot(const henka_authoring_mesh* mesh, henka_authoring_edge_id id)
{
    if (mesh == NULL || id == 0U || id == HENKA_AUTHORING_INVALID_ID)
        return SIZE_MAX;
    /* Fresh and unchanged dense meshes commonly retain their original
     * physical slot. Verify the exact component identity before avoiding a
     * hash probe; reused/holey/high-ID storage still uses the canonical map. */
    const size_t direct = (size_t)id - 1U;
    if (direct < mesh->desc.max_edges && mesh->edges[direct].active &&
        mesh->edges[direct].id == id)
        return direct;
    return authoring_id_lookup_find(mesh->edge_id_lookup, mesh->edge_id_lookup_capacity, id);
}

static size_t authoring_face_slot(const henka_authoring_mesh* mesh, henka_authoring_face_id id)
{
    if (mesh == NULL || id == 0U || id == HENKA_AUTHORING_INVALID_ID)
        return SIZE_MAX;
    /* Fresh and unchanged dense meshes commonly retain their original
     * physical slot. Verify the exact component identity before avoiding a
     * hash probe; reused/holey/high-ID storage still uses the canonical map. */
    const size_t direct = (size_t)id - 1U;
    if (direct < mesh->desc.max_faces && mesh->faces[direct].active &&
        mesh->faces[direct].id == id)
        return direct;
    return authoring_id_lookup_find(mesh->face_lookup, mesh->face_lookup_capacity, id);
}

static size_t authoring_lookup_capacity_for(size_t max_components)
{
    size_t capacity = 1U;

    if (max_components > SIZE_MAX / 2U)
    {
        return 0U;
    }
    while (capacity < max_components * 2U)
    {
        if (capacity > SIZE_MAX / 2U)
        {
            return 0U;
        }
        capacity <<= 1U;
    }
    return capacity;
}

static bool authoring_reserve_add(size_t* total,size_t count,size_t element_size)
{
    size_t bytes;
    return henka_checked_size_multiply(count,element_size,&bytes) &&
        bytes<=(size_t)PTRDIFF_MAX && henka_checked_size_add(*total,bytes,total);
}

henka_result henka_authoring_mesh_desc_storage_bytes(
    const henka_authoring_mesh_desc* desc,size_t* out_bytes)
{
    if (!out_bytes || !desc || !desc->max_vertices || !desc->max_edges ||
        !desc->max_faces || desc->max_face_corners<3U) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!authoring_desc_valid(desc)) return HENKA_ERROR_LIMIT;
    const size_t vertices=authoring_lookup_capacity_for(desc->max_vertices);
    const size_t edges=authoring_lookup_capacity_for(desc->max_edges);
    const size_t faces=authoring_lookup_capacity_for(desc->max_faces);
    size_t total=sizeof(henka_authoring_mesh);
    if (!vertices || !edges || !faces ||
        !authoring_reserve_add(&total,desc->max_vertices,sizeof(henka_authoring_vertex)) ||
        !authoring_reserve_add(&total,desc->max_edges,sizeof(henka_authoring_edge)) ||
        !authoring_reserve_add(&total,desc->max_faces,sizeof(henka_authoring_face)) ||
        !authoring_reserve_add(&total,vertices,sizeof(authoring_id_lookup_entry)) ||
        !authoring_reserve_add(&total,edges,sizeof(authoring_id_lookup_entry)) ||
        !authoring_reserve_add(&total,faces,sizeof(authoring_id_lookup_entry)) ||
        !authoring_reserve_add(&total,edges,sizeof(authoring_edge_lookup_entry)) ||
        !authoring_reserve_add(&total,4U,sizeof(authoring_material_slot_entry)))
        return HENKA_ERROR_LIMIT;
    *out_bytes=total;
    return HENKA_SUCCESS;
}

static bool authoring_take_next_id(uint32_t* next_id, uint32_t* out_id)
{
    if (next_id == NULL || out_id == NULL || *next_id == 0U ||
        *next_id == HENKA_AUTHORING_INVALID_ID)
    {
        return false;
    }
    *out_id = *next_id;
    if (*next_id == HENKA_AUTHORING_INVALID_ID - 1U)
    {
        *next_id = HENKA_AUTHORING_INVALID_ID;
    }
    else
    {
        ++*next_id;
    }
    return true;
}

static size_t authoring_edge_lookup_hash(
    henka_authoring_vertex_id low,
    henka_authoring_vertex_id high,
    size_t capacity)
{
    uint64_t key = ((uint64_t)low << 32U) | (uint64_t)high;

    key ^= key >> 30U;
    key *= UINT64_C(0xbf58476d1ce4e5b9);
    key ^= key >> 27U;
    key *= UINT64_C(0x94d049bb133111eb);
    key ^= key >> 31U;
    return (size_t)(key & (uint64_t)(capacity - 1U));
}

static bool authoring_edge_lookup_insert_raw(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id low,
    henka_authoring_vertex_id high,
    henka_authoring_edge_id edge_id)
{
    size_t probe;

    if (mesh == NULL || mesh->edge_lookup == NULL || mesh->edge_lookup_capacity == 0U)
    {
        return false;
    }
    probe = authoring_edge_lookup_hash(low, high, mesh->edge_lookup_capacity);
    for (size_t attempt = 0U; attempt < mesh->edge_lookup_capacity; ++attempt)
    {
        authoring_edge_lookup_entry* entry = &mesh->edge_lookup[probe];
        if (!entry->occupied)
        {
            entry->low = low;
            entry->high = high;
            entry->edge_id = edge_id;
            entry->occupied = true;
            return true;
        }
        if (entry->low == low && entry->high == high)
        {
            return entry->edge_id == edge_id;
        }
        probe = (probe + 1U) & (mesh->edge_lookup_capacity - 1U);
    }
    return false;
}

static bool authoring_edge_lookup_rebuild(henka_authoring_mesh* mesh)
{
    size_t index;

    if (mesh == NULL || mesh->edge_lookup == NULL || mesh->edge_lookup_capacity == 0U)
    {
        return false;
    }
    memset(
        mesh->edge_lookup,
        0,
        mesh->edge_lookup_capacity * sizeof(*mesh->edge_lookup));
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        const henka_authoring_edge* edge = &mesh->edges[index];
        if (edge->active && !authoring_edge_lookup_insert_raw(
                mesh,
                edge->vertices[0],
                edge->vertices[1],
                edge->id))
        {
            return false;
        }
    }
    mesh->edge_lookup_ready = true;
    return true;
}

static bool authoring_mesh_rebuild_maps(henka_authoring_mesh* mesh)
{
    size_t index;
    size_t active_vertices = 0U;
    size_t active_edges = 0U;
    size_t active_faces = 0U;

    if (mesh == NULL)
    {
        return false;
    }
    mesh->next_free_vertex_slot = mesh->desc.max_vertices;
    mesh->next_unused_edge_slot = mesh->desc.max_edges;
    mesh->next_inactive_edge_slot = mesh->desc.max_edges;
    mesh->next_free_face_slot = mesh->desc.max_faces;
    authoring_id_lookup_clear(mesh->vertex_lookup, mesh->vertex_lookup_capacity);
    authoring_id_lookup_clear(mesh->edge_id_lookup, mesh->edge_id_lookup_capacity);
    authoring_id_lookup_clear(mesh->face_lookup, mesh->face_lookup_capacity);
    for (index = 0U; index < mesh->desc.max_vertices; ++index)
    {
        if (mesh->vertices[index].active)
        {
            if (!authoring_id_lookup_insert(
                    mesh->vertex_lookup,
                    mesh->vertex_lookup_capacity,
                    mesh->vertices[index].id,
                    index))
            {
                return false;
            }
            ++active_vertices;
        }
        else if (mesh->next_free_vertex_slot == mesh->desc.max_vertices)
        {
            mesh->next_free_vertex_slot = index;
        }
    }
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        if (mesh->edges[index].active)
        {
            if (!authoring_id_lookup_insert(
                    mesh->edge_id_lookup,
                    mesh->edge_id_lookup_capacity,
                    mesh->edges[index].id,
                    index))
            {
                return false;
            }
            ++active_edges;
        }
        else
        {
            if (mesh->next_inactive_edge_slot == mesh->desc.max_edges)
            {
                mesh->next_inactive_edge_slot = index;
            }
            if (mesh->edges[index].id == 0U &&
                mesh->next_unused_edge_slot == mesh->desc.max_edges)
            {
                mesh->next_unused_edge_slot = index;
            }
        }
    }
    for (index = 0U; index < mesh->desc.max_faces; ++index)
    {
        if (mesh->faces[index].active)
        {
            if (!authoring_id_lookup_insert(
                    mesh->face_lookup,
                    mesh->face_lookup_capacity,
                    mesh->faces[index].id,
                    index))
            {
                return false;
            }
            ++active_faces;
        }
        else if (mesh->next_free_face_slot == mesh->desc.max_faces)
        {
            mesh->next_free_face_slot = index;
        }
    }
    mesh->active_vertices = active_vertices;
    mesh->active_edges = active_edges;
    mesh->active_faces = active_faces;
    mesh->edge_lookup_ready = false;
    return authoring_edge_lookup_rebuild(mesh);
}

static bool authoring_edge_lookup_insert(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    henka_authoring_edge_id edge_id)
{
    const henka_authoring_vertex_id low = first < second ? first : second;
    const henka_authoring_vertex_id high = first < second ? second : first;

    if (mesh == NULL)
    {
        return false;
    }
    if (!mesh->edge_lookup_ready && !authoring_edge_lookup_rebuild(mesh))
    {
        return false;
    }
    return authoring_edge_lookup_insert_raw(mesh, low, high, edge_id);
}

static henka_authoring_vertex* authoring_vertex(henka_authoring_mesh* mesh, henka_authoring_vertex_id id)
{
    size_t slot = authoring_vertex_slot(mesh, id);
    if (mesh == NULL || slot >= mesh->desc.max_vertices || mesh->vertices[slot].id != id)
    {
        return NULL;
    }
    return &mesh->vertices[slot];
}

static const henka_authoring_vertex* authoring_vertex_const(const henka_authoring_mesh* mesh, henka_authoring_vertex_id id)
{
    size_t slot = authoring_vertex_slot(mesh, id);
    if (mesh == NULL || slot >= mesh->desc.max_vertices || mesh->vertices[slot].id != id)
    {
        return NULL;
    }
    return &mesh->vertices[slot];
}

static henka_authoring_edge* authoring_edge(henka_authoring_mesh* mesh, henka_authoring_edge_id id)
{
    size_t slot = authoring_edge_slot(mesh, id);
    if (mesh == NULL || slot >= mesh->desc.max_edges || mesh->edges[slot].id != id)
    {
        return NULL;
    }
    return &mesh->edges[slot];
}

static const henka_authoring_edge* authoring_edge_const(const henka_authoring_mesh* mesh, henka_authoring_edge_id id)
{
    size_t slot = authoring_edge_slot(mesh, id);
    if (mesh == NULL || slot >= mesh->desc.max_edges || mesh->edges[slot].id != id)
    {
        return NULL;
    }
    return &mesh->edges[slot];
}

static henka_authoring_face* authoring_face(henka_authoring_mesh* mesh, henka_authoring_face_id id)
{
    size_t slot = authoring_face_slot(mesh, id);
    if (mesh == NULL || slot >= mesh->desc.max_faces || mesh->faces[slot].id != id)
    {
        return NULL;
    }
    return &mesh->faces[slot];
}

static const henka_authoring_face* authoring_face_const(const henka_authoring_mesh* mesh, henka_authoring_face_id id)
{
    size_t slot = authoring_face_slot(mesh, id);
    if (mesh == NULL || slot >= mesh->desc.max_faces || mesh->faces[slot].id != id)
    {
        return NULL;
    }
    return &mesh->faces[slot];
}

static henka_authoring_edge* authoring_find_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second)
{
    size_t index;
    henka_authoring_vertex_id low = first < second ? first : second;
    henka_authoring_vertex_id high = first < second ? second : first;

    if (mesh != NULL && mesh->edge_lookup != NULL && mesh->edge_lookup_capacity > 0U)
    {
        size_t probe;

        if (!mesh->edge_lookup_ready && !authoring_edge_lookup_rebuild(mesh))
        {
            goto linear_search;
        }
        probe = authoring_edge_lookup_hash(low, high, mesh->edge_lookup_capacity);
        for (size_t attempt = 0U; attempt < mesh->edge_lookup_capacity; ++attempt)
        {
            const authoring_edge_lookup_entry* entry = &mesh->edge_lookup[probe];
            if (!entry->occupied)
            {
                return NULL;
            }
            if (entry->low == low && entry->high == high)
            {
                henka_authoring_edge* edge = authoring_edge(mesh, entry->edge_id);
                return edge != NULL && edge->active ? edge : NULL;
            }
            probe = (probe + 1U) & (mesh->edge_lookup_capacity - 1U);
        }
        return NULL;
    }

linear_search:
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        henka_authoring_edge* edge = &mesh->edges[index];
        if (edge->active && edge->vertices[0] == low && edge->vertices[1] == high)
        {
            return edge;
        }
    }
    return NULL;
}

static size_t authoring_find_free_vertex_slot(const henka_authoring_mesh* mesh)
{
    size_t index;
    if (mesh == NULL) return SIZE_MAX;
    for (index = mesh->next_free_vertex_slot; index < mesh->desc.max_vertices; ++index)
    {
        if (!mesh->vertices[index].active) return index;
    }
    return SIZE_MAX;
}

static void authoring_note_edge_slot_free(henka_authoring_mesh* mesh, size_t slot)
{
    if (mesh == NULL || slot >= mesh->desc.max_edges)
    {
        return;
    }
    if (slot < mesh->next_unused_edge_slot)
    {
        mesh->next_unused_edge_slot = slot;
    }
    if (slot < mesh->next_inactive_edge_slot)
    {
        mesh->next_inactive_edge_slot = slot;
    }
}

static void authoring_note_edge_slot_active(henka_authoring_mesh* mesh, size_t slot)
{
    if (mesh == NULL || slot >= mesh->desc.max_edges)
    {
        return;
    }
    if (slot == mesh->next_unused_edge_slot)
    {
        while (mesh->next_unused_edge_slot < mesh->desc.max_edges &&
               (mesh->edges[mesh->next_unused_edge_slot].id != 0U ||
                mesh->edges[mesh->next_unused_edge_slot].active))
        {
            ++mesh->next_unused_edge_slot;
        }
    }
    if (slot == mesh->next_inactive_edge_slot)
    {
        while (mesh->next_inactive_edge_slot < mesh->desc.max_edges &&
               mesh->edges[mesh->next_inactive_edge_slot].active)
        {
            ++mesh->next_inactive_edge_slot;
        }
    }
}

static size_t authoring_find_free_edge_slot(henka_authoring_mesh* mesh)
{
    size_t index;
    if (mesh == NULL) return SIZE_MAX;
    for (index = mesh->next_unused_edge_slot;
         index < mesh->desc.max_edges;
         ++index)
    {
        if (mesh->edges[index].id == 0U && !mesh->edges[index].active)
        {
            mesh->next_unused_edge_slot = index;
            return index;
        }
    }
    mesh->next_unused_edge_slot = mesh->desc.max_edges;
    for (index = mesh->next_inactive_edge_slot;
         index < mesh->desc.max_edges;
         ++index)
    {
        if (!mesh->edges[index].active)
        {
            mesh->next_inactive_edge_slot = index;
            return index;
        }
    }
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        if (!mesh->edges[index].active)
        {
            mesh->next_inactive_edge_slot = index;
            if (mesh->edges[index].id == 0U &&
                index < mesh->next_unused_edge_slot)
            {
                mesh->next_unused_edge_slot = index;
            }
            return index;
        }
    }
    mesh->next_inactive_edge_slot = mesh->desc.max_edges;
    return SIZE_MAX;
}

static size_t authoring_find_free_face_slot(henka_authoring_mesh* mesh)
{
    size_t index;
    if (mesh == NULL) return SIZE_MAX;
    for (index = mesh->next_free_face_slot;
         index < mesh->desc.max_faces;
         ++index)
    {
        if (!mesh->faces[index].active)
        {
            mesh->next_free_face_slot = index;
            return index;
        }
    }
    for (index = 0U; index < mesh->desc.max_faces; ++index)
    {
        if (!mesh->faces[index].active)
        {
            mesh->next_free_face_slot = index;
            return index;
        }
    }
    mesh->next_free_face_slot = mesh->desc.max_faces;
    return SIZE_MAX;
}

static void authoring_note_face_slot_free(henka_authoring_mesh* mesh, size_t slot)
{
    if (mesh != NULL && slot < mesh->next_free_face_slot)
    {
        mesh->next_free_face_slot = slot;
    }
}

static void authoring_note_face_slot_active(henka_authoring_mesh* mesh, size_t slot)
{
    if (mesh == NULL || slot != mesh->next_free_face_slot)
    {
        return;
    }
    ++mesh->next_free_face_slot;
    while (mesh->next_free_face_slot < mesh->desc.max_faces &&
           mesh->faces[mesh->next_free_face_slot].active)
    {
        ++mesh->next_free_face_slot;
    }
}

static henka_result authoring_append_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    henka_authoring_face_id face_id,
    bool hard,
    henka_authoring_edge_id* out_id)
{
    henka_authoring_edge* edge;
    henka_authoring_vertex_id low = first < second ? first : second;
    henka_authoring_vertex_id high = first < second ? second : first;
    const henka_authoring_edge_id previous_next_id = mesh != NULL ? mesh->next_edge_id : 0U;
    size_t slot;
    if (mesh == NULL || out_id == NULL || mesh->active_edges >= mesh->desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    slot = authoring_find_free_edge_slot(mesh);
    if (slot == SIZE_MAX)
    {
        return HENKA_ERROR_LIMIT;
    }
    edge = &mesh->edges[slot];
    memset(edge, 0, sizeof(*edge));
    if (!authoring_take_next_id(&mesh->next_edge_id, &edge->id))
    {
        mesh->next_edge_id = previous_next_id;
        authoring_note_edge_slot_free(mesh, slot);
        return HENKA_ERROR_LIMIT;
    }
    edge->vertices[0] = low;
    edge->vertices[1] = high;
    edge->hard = hard;
    edge->faces[0] = HENKA_AUTHORING_INVALID_ID;
    edge->faces[1] = HENKA_AUTHORING_INVALID_ID;
    if (face_id != HENKA_AUTHORING_INVALID_ID)
    {
        edge->faces[0] = face_id;
        edge->face_count = 1U;
    }
    edge->active = true;
    if (!authoring_id_lookup_insert(
            mesh->edge_id_lookup,
            mesh->edge_id_lookup_capacity,
            edge->id,
            slot))
    {
        memset(edge, 0, sizeof(*edge));
        mesh->next_edge_id = previous_next_id;
        authoring_note_edge_slot_free(mesh, slot);
        return HENKA_ERROR_LIMIT;
    }
    ++mesh->active_edges;
    authoring_note_edge_slot_active(mesh, slot);
    if (!authoring_edge_lookup_insert(mesh, low, high, edge->id))
    {
        --mesh->active_edges;
        (void)authoring_id_lookup_remove(
            mesh->edge_id_lookup,
            mesh->edge_id_lookup_capacity,
            edge->id);
        memset(edge, 0, sizeof(*edge));
        mesh->next_edge_id = previous_next_id;
        authoring_note_edge_slot_free(mesh, slot);
        return HENKA_ERROR_LIMIT;
    }
    *out_id = edge->id;
    return HENKA_SUCCESS;
}

henka_authoring_mesh_desc henka_authoring_mesh_desc_default(void)
{
    return (henka_authoring_mesh_desc){
        HENKA_AUTHORING_MESH_DEFAULT_MAX_VERTICES,
        HENKA_AUTHORING_MESH_DEFAULT_MAX_EDGES,
        HENKA_AUTHORING_MESH_DEFAULT_MAX_FACES,
        HENKA_AUTHORING_MESH_DEFAULT_MAX_FACE_CORNERS};
}

henka_result henka_authoring_mesh_create(const henka_authoring_mesh_desc* desc, henka_authoring_mesh** out_mesh)
{
    henka_authoring_mesh* mesh;
    uint64_t instance_id;
    size_t vertex_lookup_capacity;
    size_t edge_id_lookup_capacity;
    size_t face_lookup_capacity;
    size_t edge_lookup_capacity;
    if (out_mesh != NULL)
    {
        *out_mesh = NULL;
    }
    if (!out_mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t reserve_bytes;
    const henka_result reserve=henka_authoring_mesh_desc_storage_bytes(desc,&reserve_bytes);
    if (reserve!=HENKA_SUCCESS) return reserve;
    vertex_lookup_capacity = authoring_lookup_capacity_for(desc->max_vertices);
    edge_id_lookup_capacity = authoring_lookup_capacity_for(desc->max_edges);
    face_lookup_capacity = authoring_lookup_capacity_for(desc->max_faces);
    edge_lookup_capacity = authoring_lookup_capacity_for(desc->max_edges);
    if (vertex_lookup_capacity == 0U || edge_id_lookup_capacity == 0U ||
        face_lookup_capacity == 0U || edge_lookup_capacity == 0U)
    {
        return HENKA_ERROR_LIMIT;
    }
    instance_id = authoring_next_mesh_instance_id();
    if (instance_id == 0U)
    {
        return HENKA_ERROR_LIMIT;
    }
    mesh = henka_calloc(1U, sizeof(*mesh));
    if (mesh == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    mesh->desc = *desc;
    mesh->instance_id = instance_id;
    mesh->lineage_id = instance_id;
    mesh->vertices = henka_calloc(desc->max_vertices, sizeof(*mesh->vertices));
    mesh->edges = henka_calloc(desc->max_edges, sizeof(*mesh->edges));
    mesh->faces = henka_calloc(desc->max_faces, sizeof(*mesh->faces));
    mesh->vertex_lookup = henka_calloc(vertex_lookup_capacity, sizeof(*mesh->vertex_lookup));
    mesh->edge_id_lookup = henka_calloc(edge_id_lookup_capacity, sizeof(*mesh->edge_id_lookup));
    mesh->face_lookup = henka_calloc(face_lookup_capacity, sizeof(*mesh->face_lookup));
    mesh->edge_lookup = henka_calloc(
        edge_lookup_capacity,
        sizeof(*mesh->edge_lookup));
    mesh->vertex_lookup_capacity = vertex_lookup_capacity;
    mesh->edge_id_lookup_capacity = edge_id_lookup_capacity;
    mesh->face_lookup_capacity = face_lookup_capacity;
    mesh->edge_lookup_capacity = edge_lookup_capacity;
    mesh->edge_lookup_ready = true;
    if (mesh->vertices == NULL || mesh->edges == NULL || mesh->faces == NULL ||
        mesh->vertex_lookup == NULL || mesh->edge_id_lookup == NULL ||
        mesh->face_lookup == NULL || mesh->edge_lookup == NULL)
    {
        henka_free(mesh->vertices);
        henka_free(mesh->edges);
        henka_free(mesh->faces);
        henka_free(mesh->vertex_lookup);
        henka_free(mesh->edge_id_lookup);
        henka_free(mesh->face_lookup);
        henka_free(mesh->edge_lookup);
        henka_free(mesh);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    mesh->next_vertex_id = 1U;
    mesh->next_edge_id = 1U;
    mesh->next_face_id = 1U;
    mesh->next_material_slot_id = 1U;
    if (!authoring_material_reserve(
            (void**)&mesh->material_slots,
            &mesh->material_slot_capacity,
            mesh->material_slot_count,
            1U,
            sizeof(*mesh->material_slots)))
    {
        henka_authoring_mesh_destroy(mesh);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    mesh->material_slots[0] = (authoring_material_slot_entry){
        HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID, NULL};
    mesh->material_slot_count = 1U;
    *out_mesh = mesh;
    return HENKA_SUCCESS;
}

void henka_authoring_mesh_destroy(henka_authoring_mesh* mesh)
{
    size_t index;
    if (mesh == NULL)
    {
        return;
    }
    for (index = 0U; mesh->faces != NULL && index < mesh->desc.max_faces; ++index)
    {
        henka_free(mesh->faces[index].vertices);
        henka_free(mesh->faces[index].edges);
        henka_free(mesh->faces[index].uvs);
    }
    henka_free(mesh->vertices);
    henka_free(mesh->edges);
    henka_free(mesh->faces);
    henka_free(mesh->vertex_lookup);
    henka_free(mesh->edge_id_lookup);
    henka_free(mesh->face_lookup);
    henka_free(mesh->edge_lookup);
    for (index = 0U; index < mesh->material_slot_count; ++index)
    {
        henka_free(mesh->material_slots[index].asset_path);
    }
    henka_free(mesh->material_slots);
    henka_free(mesh->region_material_bindings);
    henka_free(mesh);
}

henka_authoring_mesh_counts henka_authoring_mesh_get_counts(const henka_authoring_mesh* mesh)
{
    henka_authoring_mesh_counts counts = {0};
    if (mesh != NULL)
    {
        counts.vertices = mesh->active_vertices;
        counts.edges = mesh->active_edges;
        counts.faces = mesh->active_faces;
    }
    return counts;
}

henka_authoring_mesh_desc henka_authoring_mesh_get_desc(const henka_authoring_mesh* mesh)
{
    return mesh != NULL ? mesh->desc : (henka_authoring_mesh_desc){0};
}

henka_result henka_authoring_mesh_get_vertex_id_at(
    const henka_authoring_mesh* mesh,
    size_t physical_slot,
    henka_authoring_vertex_id* out_id)
{
    if (out_id != NULL)
    {
        *out_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_id == NULL || physical_slot >= mesh->desc.max_vertices ||
        !mesh->vertices[physical_slot].active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_id = mesh->vertices[physical_slot].id;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_edge_id_at(
    const henka_authoring_mesh* mesh,
    size_t physical_slot,
    henka_authoring_edge_id* out_id)
{
    if (out_id != NULL)
    {
        *out_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_id == NULL || physical_slot >= mesh->desc.max_edges ||
        !mesh->edges[physical_slot].active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_id = mesh->edges[physical_slot].id;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_face_id_at(
    const henka_authoring_mesh* mesh,
    size_t physical_slot,
    henka_authoring_face_id* out_id)
{
    if (out_id != NULL)
    {
        *out_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_id == NULL || physical_slot >= mesh->desc.max_faces ||
        !mesh->faces[physical_slot].active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_id = mesh->faces[physical_slot].id;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_vertex_slot(
    const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id id,
    size_t* out_physical_slot)
{
    const size_t slot = authoring_vertex_slot(mesh, id);
    if (out_physical_slot != NULL)
    {
        *out_physical_slot = SIZE_MAX;
    }
    if (mesh == NULL || out_physical_slot == NULL ||
        slot >= mesh->desc.max_vertices || !mesh->vertices[slot].active ||
        mesh->vertices[slot].id != id)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_physical_slot = slot;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_edge_slot(
    const henka_authoring_mesh* mesh,
    henka_authoring_edge_id id,
    size_t* out_physical_slot)
{
    const size_t slot = authoring_edge_slot(mesh, id);
    if (out_physical_slot != NULL)
    {
        *out_physical_slot = SIZE_MAX;
    }
    if (mesh == NULL || out_physical_slot == NULL ||
        slot >= mesh->desc.max_edges || !mesh->edges[slot].active ||
        mesh->edges[slot].id != id)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_physical_slot = slot;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_face_slot(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id id,
    size_t* out_physical_slot)
{
    const size_t slot = authoring_face_slot(mesh, id);
    if (out_physical_slot != NULL)
    {
        *out_physical_slot = SIZE_MAX;
    }
    if (mesh == NULL || out_physical_slot == NULL ||
        slot >= mesh->desc.max_faces || !mesh->faces[slot].active ||
        mesh->faces[slot].id != id)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_physical_slot = slot;
    return HENKA_SUCCESS;
}

bool henka_authoring_mesh_validate(const henka_authoring_mesh* mesh)
{
    size_t index;
    size_t active_vertices = 0U;
    size_t active_edges = 0U;
    size_t active_faces = 0U;
    if (mesh == NULL || mesh->instance_id == 0U || mesh->lineage_id == 0U ||
        !authoring_desc_valid(&mesh->desc) ||
        mesh->next_free_vertex_slot > mesh->desc.max_vertices ||
        mesh->vertex_lookup == NULL || mesh->edge_id_lookup == NULL || mesh->face_lookup == NULL ||
        mesh->vertex_lookup_capacity == 0U || mesh->edge_id_lookup_capacity == 0U ||
        mesh->face_lookup_capacity == 0U || mesh->next_vertex_id == 0U ||
        mesh->next_edge_id == 0U || mesh->next_face_id == 0U ||
        mesh->material_slots == NULL || mesh->material_slot_count == 0U ||
        mesh->material_slot_count > henka_checked_array_maximum(
            sizeof(*mesh->material_slots), UINT32_MAX) ||
        mesh->material_slot_capacity < mesh->material_slot_count ||
        mesh->material_slots[0].id != HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID ||
        (mesh->material_slots[0].asset_path != NULL &&
            mesh->material_slots[0].asset_path[0] != '\0') ||
        mesh->next_material_slot_id == 0U ||
        mesh->region_material_binding_count > henka_checked_array_maximum(
            sizeof(*mesh->region_material_bindings), UINT32_MAX) ||
        (mesh->region_material_binding_count > 0U &&
            (mesh->region_material_bindings == NULL ||
                mesh->region_material_binding_capacity <
                    mesh->region_material_binding_count)))
    {
        return false;
    }
    for (index = 0U; index < mesh->material_slot_count; ++index)
    {
        const authoring_material_slot_entry* slot = &mesh->material_slots[index];
        if (slot->id != (henka_authoring_material_slot_id)index ||
            slot->id == HENKA_AUTHORING_INVALID_ID ||
            (index > 0U && !authoring_material_path_valid(slot->asset_path)) ||
            (index == 0U && slot->asset_path != NULL &&
                slot->asset_path[0] != '\0'))
        {
            return false;
        }
    }
    if (mesh->next_material_slot_id != HENKA_AUTHORING_INVALID_ID &&
        mesh->next_material_slot_id != (henka_authoring_material_slot_id)
            mesh->material_slot_count)
    {
        return false;
    }
    for (index = 0U; index < mesh->region_material_binding_count; ++index)
    {
        const authoring_region_material_binding* binding =
            &mesh->region_material_bindings[index];
        if (binding->region_id == HENKA_AUTHORING_INVALID_ID ||
            authoring_material_slot_index(mesh, binding->slot_id) == SIZE_MAX ||
            (index > 0U &&
                mesh->region_material_bindings[index - 1U].region_id >=
                    binding->region_id))
        {
            return false;
        }
    }
    for (index = 0U; index < mesh->desc.max_vertices; ++index)
    {
        const henka_authoring_vertex* vertex = &mesh->vertices[index];
        if (!vertex->active)
        {
            if (index < mesh->next_free_vertex_slot || vertex->id != 0U ||
                authoring_id_lookup_find(mesh->vertex_lookup, mesh->vertex_lookup_capacity, vertex->id) != SIZE_MAX)
            {
                return false;
            }
            continue;
        }
        ++active_vertices;
        if (vertex->id == 0U || vertex->id == HENKA_AUTHORING_INVALID_ID ||
            authoring_id_lookup_find(mesh->vertex_lookup, mesh->vertex_lookup_capacity, vertex->id) != index ||
            (mesh->next_vertex_id != HENKA_AUTHORING_INVALID_ID && vertex->id >= mesh->next_vertex_id) ||
            !authoring_finite_vec3(vertex->position) || !authoring_finite_vec2(vertex->uv))
        {
            return false;
        }
    }
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        const henka_authoring_edge* edge = &mesh->edges[index];
        size_t face_index;
        if (!edge->active)
        {
            if (edge->id != 0U || authoring_id_lookup_find(mesh->edge_id_lookup, mesh->edge_id_lookup_capacity, edge->id) != SIZE_MAX)
            {
                return false;
            }
            continue;
        }
        ++active_edges;
        if (edge->id == 0U || edge->id == HENKA_AUTHORING_INVALID_ID ||
            authoring_id_lookup_find(mesh->edge_id_lookup, mesh->edge_id_lookup_capacity, edge->id) != index ||
            (mesh->next_edge_id != HENKA_AUTHORING_INVALID_ID && edge->id >= mesh->next_edge_id) ||
            edge->vertices[0] >= edge->vertices[1] || edge->face_count > 2U ||
            henka_authoring_mesh_get_vertex(mesh, edge->vertices[0]) == NULL ||
            henka_authoring_mesh_get_vertex(mesh, edge->vertices[1]) == NULL)
        {
            return false;
        }
        if ((edge->face_count == 0U &&
             (edge->faces[0] != HENKA_AUTHORING_INVALID_ID ||
              edge->faces[1] != HENKA_AUTHORING_INVALID_ID)) ||
            (edge->face_count == 1U &&
             edge->faces[1] != HENKA_AUTHORING_INVALID_ID) ||
            (edge->face_count == 2U && edge->faces[0] == edge->faces[1]))
        {
            return false;
        }
        for (face_index = 0U; face_index < edge->face_count; ++face_index)
        {
            const henka_authoring_face* face = authoring_face_const(mesh, edge->faces[face_index]);
            size_t corner;
            bool found = false;
            if (face == NULL || !face->active)
            {
                return false;
            }
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                if (face->edges[corner] == edge->id)
                {
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                return false;
            }
        }
    }
    for (index = 0U; index < mesh->desc.max_faces; ++index)
    {
        const henka_authoring_face* face = &mesh->faces[index];
        size_t corner;
        if (!face->active)
        {
            if (face->id != 0U || authoring_id_lookup_find(mesh->face_lookup, mesh->face_lookup_capacity, face->id) != SIZE_MAX ||
                face->vertices != NULL || face->edges != NULL || face->uvs != NULL)
            {
                return false;
            }
            continue;
        }
        ++active_faces;
        if (face->id == 0U || face->id == HENKA_AUTHORING_INVALID_ID ||
            authoring_id_lookup_find(mesh->face_lookup, mesh->face_lookup_capacity, face->id) != index ||
            (mesh->next_face_id != HENKA_AUTHORING_INVALID_ID && face->id >= mesh->next_face_id) ||
            face->corner_count < 3U ||
            face->corner_count > mesh->desc.max_face_corners || face->vertices == NULL ||
            face->edges == NULL || face->uvs == NULL)
        {
            return false;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            size_t next = (corner + 1U) % face->corner_count;
            const henka_authoring_edge* edge = authoring_edge_const(mesh, face->edges[corner]);
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, face->vertices[corner]);
            const henka_authoring_vertex* next_vertex = henka_authoring_mesh_get_vertex(mesh, face->vertices[next]);
            henka_authoring_vertex_id low = face->vertices[corner] < face->vertices[next] ?
                face->vertices[corner] : face->vertices[next];
            henka_authoring_vertex_id high = face->vertices[corner] < face->vertices[next] ?
                face->vertices[next] : face->vertices[corner];
            if (vertex == NULL || next_vertex == NULL || edge == NULL ||
                edge->vertices[0] != low || edge->vertices[1] != high ||
                !authoring_finite_vec2(face->uvs[corner]))
            {
                return false;
            }
        }
    }
    return active_vertices == mesh->active_vertices && active_edges == mesh->active_edges &&
        active_faces == mesh->active_faces;
}

henka_result henka_authoring_mesh_get_bounds(
    const henka_authoring_mesh* mesh,
    henka_vec3* out_center,
    henka_vec3* out_extents)
{
    henka_vec3 minimum = {0.0f, 0.0f, 0.0f};
    henka_vec3 maximum = {0.0f, 0.0f, 0.0f};
    size_t index;
    bool found = false;

    if (out_center != NULL)
    {
        *out_center = (henka_vec3){0.0f, 0.0f, 0.0f};
    }
    if (out_extents != NULL)
    {
        *out_extents = (henka_vec3){0.0f, 0.0f, 0.0f};
    }

    if (mesh == NULL || out_center == NULL || out_extents == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < mesh->desc.max_vertices; ++index)
    {
        const henka_authoring_vertex* vertex = &mesh->vertices[index];
        if (!vertex->active)
        {
            continue;
        }
        if (!found)
        {
            minimum = vertex->position;
            maximum = vertex->position;
            found = true;
        }
        else
        {
            minimum.x = fminf(minimum.x, vertex->position.x);
            minimum.y = fminf(minimum.y, vertex->position.y);
            minimum.z = fminf(minimum.z, vertex->position.z);
            maximum.x = fmaxf(maximum.x, vertex->position.x);
            maximum.y = fmaxf(maximum.y, vertex->position.y);
            maximum.z = fmaxf(maximum.z, vertex->position.z);
        }
    }
    if (!found)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_center = (henka_vec3){
        minimum.x * 0.5f + maximum.x * 0.5f,
        minimum.y * 0.5f + maximum.y * 0.5f,
        minimum.z * 0.5f + maximum.z * 0.5f};
    *out_extents = (henka_vec3){
        maximum.x * 0.5f - minimum.x * 0.5f,
        maximum.y * 0.5f - minimum.y * 0.5f,
        maximum.z * 0.5f - minimum.z * 0.5f};
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_add_vertex(henka_authoring_mesh* mesh, henka_vec3 position, henka_vec2 uv, uint32_t material_region, henka_authoring_vertex_id* out_id)
{
    henka_authoring_vertex* vertex;
    const henka_authoring_vertex_id previous_next_id = mesh != NULL ? mesh->next_vertex_id : 0U;
    size_t slot;
    if (out_id != NULL)
    {
        *out_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_id == NULL || !authoring_finite_vec3(position) || !authoring_finite_vec2(uv))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (mesh->active_vertices >= mesh->desc.max_vertices)
    {
        return HENKA_ERROR_LIMIT;
    }
    slot = authoring_find_free_vertex_slot(mesh);
    if (slot == SIZE_MAX || !authoring_take_next_id(&mesh->next_vertex_id, out_id))
    {
        return HENKA_ERROR_LIMIT;
    }
    vertex = &mesh->vertices[slot];
    memset(vertex, 0, sizeof(*vertex));
    vertex->id = *out_id;
    vertex->position = position;
    vertex->uv = uv;
    vertex->material_region = material_region;
    vertex->active = true;
    if (!authoring_id_lookup_insert(
            mesh->vertex_lookup,
            mesh->vertex_lookup_capacity,
            vertex->id,
            slot))
    {
        memset(vertex, 0, sizeof(*vertex));
        mesh->next_vertex_id = previous_next_id;
        *out_id = HENKA_AUTHORING_INVALID_ID;
        return HENKA_ERROR_LIMIT;
    }
    mesh->next_free_vertex_slot = slot + 1U;
    ++mesh->active_vertices;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_remove_vertex(henka_authoring_mesh* mesh, henka_authoring_vertex_id id)
{
    henka_authoring_vertex* vertex = authoring_vertex(mesh, id);
    size_t index;
    size_t corner;
    if (vertex == NULL || !vertex->active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < mesh->desc.max_faces; ++index)
    {
        const henka_authoring_face* face = &mesh->faces[index];
        if (!face->active)
        {
            continue;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            if (face->vertices[corner] == id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        const henka_authoring_edge* edge = &mesh->edges[index];
        if (edge->active &&
            (edge->vertices[0] == id || edge->vertices[1] == id))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    const size_t slot = (size_t)(vertex - mesh->vertices);
    (void)authoring_id_lookup_remove(mesh->vertex_lookup, mesh->vertex_lookup_capacity, id);
    memset(vertex, 0, sizeof(*vertex));
    if (slot < mesh->next_free_vertex_slot)
    {
        mesh->next_free_vertex_slot = slot;
    }
    --mesh->active_vertices;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_remove_unreferenced_vertices_internal(
    henka_authoring_mesh* mesh,const henka_authoring_vertex_id* ids,size_t count)
{
    if(mesh==NULL||ids==NULL||count==0U||count>mesh->active_vertices)return HENKA_ERROR_INVALID_ARGUMENT;
    bool* selected=henka_calloc(mesh->desc.max_vertices,sizeof(*selected));
    if(selected==NULL)return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result result=HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<count;++i)
    {
        const size_t slot=authoring_vertex_slot(mesh,ids[i]);
        if(slot>=mesh->desc.max_vertices||!mesh->vertices[slot].active||selected[slot])goto cleanup;
        selected[slot]=true;
    }
    for(size_t i=0;i<mesh->desc.max_faces;++i)
    {
        const henka_authoring_face* face=&mesh->faces[i];if(!face->active)continue;
        for(size_t j=0;j<face->corner_count;++j)
        {
            const size_t slot=authoring_vertex_slot(mesh,face->vertices[j]);
            if(slot>=mesh->desc.max_vertices||selected[slot])goto cleanup;
        }
    }
    for(size_t i=0;i<mesh->desc.max_edges;++i)
    {
        const henka_authoring_edge* edge=&mesh->edges[i];if(!edge->active)continue;
        for(size_t j=0;j<2U;++j)
        {
            const size_t slot=authoring_vertex_slot(mesh,edge->vertices[j]);
            if(slot>=mesh->desc.max_vertices||selected[slot])goto cleanup;
        }
    }
    /* No fallible operation follows validation. Lookup removal cannot fail
     * because these active, unique ids were resolved before publication. */
    for(size_t i=0;i<count;++i)
    {
        const size_t slot=authoring_vertex_slot(mesh,ids[i]);
        (void)authoring_id_lookup_remove(mesh->vertex_lookup,mesh->vertex_lookup_capacity,ids[i]);
        memset(&mesh->vertices[slot],0,sizeof(mesh->vertices[slot]));
        if(slot<mesh->next_free_vertex_slot)mesh->next_free_vertex_slot=slot;
        --mesh->active_vertices;
    }
    result=HENKA_SUCCESS;
cleanup:
    henka_free(selected);return result;
}

const henka_authoring_vertex* henka_authoring_mesh_get_vertex(const henka_authoring_mesh* mesh, henka_authoring_vertex_id id)
{
    const henka_authoring_vertex* vertex = authoring_vertex_const(mesh, id);
    return vertex != NULL && vertex->active ? vertex : NULL;
}

henka_result henka_authoring_mesh_set_vertex_position(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id id,
    henka_vec3 position)
{
    henka_authoring_vertex* vertex = authoring_vertex(mesh, id);
    if (vertex == NULL || !vertex->active || !authoring_finite_vec3(position))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    vertex->position = position;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_set_vertex_uv(henka_authoring_mesh* mesh, henka_authoring_vertex_id id, henka_vec2 uv)
{
    henka_authoring_vertex* vertex = authoring_vertex(mesh, id);
    if (vertex == NULL || !vertex->active || !authoring_finite_vec2(uv))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    vertex->uv = uv;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_add_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first_vertex_id,
    henka_authoring_vertex_id second_vertex_id,
    bool hard,
    henka_authoring_edge_id* out_id)
{
    henka_result result;

    if (out_id != NULL)
    {
        *out_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_id == NULL || first_vertex_id == second_vertex_id ||
        henka_authoring_mesh_get_vertex(mesh, first_vertex_id) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, second_vertex_id) == NULL ||
        authoring_find_edge(mesh, first_vertex_id, second_vertex_id) != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = authoring_append_edge(
        mesh,
        first_vertex_id,
        second_vertex_id,
        HENKA_AUTHORING_INVALID_ID,
        hard,
        out_id);
    return result;
}

henka_result henka_authoring_mesh_remove_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id id)
{
    henka_authoring_edge* edge = authoring_edge(mesh, id);
    size_t slot;

    if (edge == NULL || !edge->active || edge->face_count != 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    slot = (size_t)(edge - mesh->edges);
    (void)authoring_id_lookup_remove(
        mesh->edge_id_lookup,
        mesh->edge_id_lookup_capacity,
        edge->id);
    memset(edge, 0, sizeof(*edge));
    authoring_note_edge_slot_free(mesh, slot);
    --mesh->active_edges;
    mesh->edge_lookup_ready = false;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_add_face(henka_authoring_mesh* mesh, const henka_authoring_vertex_id* vertices, size_t corner_count, uint32_t material_region, bool smooth, henka_authoring_face_id* out_id)
{
    henka_authoring_face* face;
    henka_authoring_edge_id* new_edges;
    henka_vec2* new_uvs;
    henka_authoring_vertex_id* new_vertices;
    size_t corner;
    const henka_authoring_face_id previous_next_face_id = mesh != NULL ? mesh->next_face_id : 0U;
    const henka_authoring_edge_id previous_next_edge_id = mesh != NULL ? mesh->next_edge_id : 0U;
    size_t face_slot;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    size_t corner_bytes;
    if (out_id != NULL)
    {
        *out_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || vertices == NULL || out_id == NULL || corner_count < 3U ||
        corner_count > mesh->desc.max_face_corners)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (mesh->active_faces >= mesh->desc.max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    face_slot = authoring_find_free_face_slot(mesh);
    if (face_slot == SIZE_MAX || !authoring_take_next_id(&mesh->next_face_id, out_id))
    {
        return HENKA_ERROR_LIMIT;
    }
    for (corner = 0U; corner < corner_count; ++corner)
    {
        size_t other;
        if (henka_authoring_mesh_get_vertex(mesh, vertices[corner]) == NULL)
        {
            mesh->next_face_id = previous_next_face_id;
            *out_id = HENKA_AUTHORING_INVALID_ID;
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (other = corner + 1U; other < corner_count; ++other)
        {
            if (vertices[corner] == vertices[other])
            {
                mesh->next_face_id = previous_next_face_id;
                *out_id = HENKA_AUTHORING_INVALID_ID;
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    if (!henka_checked_size_multiply(corner_count, sizeof(*new_vertices), &corner_bytes))
    {
        mesh->next_face_id = previous_next_face_id;
        *out_id = HENKA_AUTHORING_INVALID_ID;
        return HENKA_ERROR_LIMIT;
    }
    new_vertices = henka_malloc(corner_bytes);
    new_edges = henka_malloc(corner_bytes);
    if (!henka_checked_size_multiply(corner_count, sizeof(*new_uvs), &corner_bytes))
    {
        henka_free(new_vertices);
        henka_free(new_edges);
        mesh->next_face_id = previous_next_face_id;
        *out_id = HENKA_AUTHORING_INVALID_ID;
        return HENKA_ERROR_LIMIT;
    }
    new_uvs = henka_malloc(corner_bytes);
    if (new_vertices == NULL || new_edges == NULL || new_uvs == NULL)
    {
        henka_free(new_vertices);
        henka_free(new_edges);
        henka_free(new_uvs);
        mesh->next_face_id = previous_next_face_id;
        *out_id = HENKA_AUTHORING_INVALID_ID;
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (corner = 0U; corner < corner_count; ++corner)
    {
        new_edges[corner] = HENKA_AUTHORING_INVALID_ID;
    }
    memcpy(new_vertices, vertices, corner_count * sizeof(*new_vertices));
    for (corner = 0U; corner < corner_count; ++corner)
    {
        new_uvs[corner] = henka_authoring_mesh_get_vertex(mesh, vertices[corner])->uv;
    }
    face = &mesh->faces[face_slot];
    memset(face, 0, sizeof(*face));
    face->id = *out_id;
    face->corner_count = corner_count;
    face->vertices = new_vertices;
    face->edges = new_edges;
    face->uvs = new_uvs;
    face->material_region = material_region;
    face->smooth = smooth;
    face->active = true;
    for (corner = 0U; corner < corner_count; ++corner)
    {
        henka_authoring_edge* edge = authoring_find_edge(
            mesh, vertices[corner], vertices[(corner + 1U) % corner_count]);
        if (edge != NULL)
        {
            if (edge->face_count >= 2U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto rollback;
            }
            edge->faces[edge->face_count] = face->id;
            ++edge->face_count;
            new_edges[corner] = edge->id;
        }
        else
        {
            result = authoring_append_edge(
                mesh,
                vertices[corner],
                vertices[(corner + 1U) % corner_count],
                face->id,
                false,
                &new_edges[corner]);
            if (result != HENKA_SUCCESS)
            {
                goto rollback;
            }
        }
    }
    if (!authoring_id_lookup_insert(
            mesh->face_lookup,
            mesh->face_lookup_capacity,
            face->id,
            face_slot))
    {
        result = HENKA_ERROR_LIMIT;
        goto rollback;
    }
    ++mesh->active_faces;
    authoring_note_face_slot_active(mesh, face_slot);
    /* Adding a face changes edge adjacency, not the endpoint-to-edge mapping.
     * Existing edges keep their keys and authoring_append_edge inserts every
     * new edge, so invalidating this map here would rebuild it on every face
     * in a large batch. */
    *out_id = face->id;
    return HENKA_SUCCESS;

rollback:
    for (corner = 0U; corner < corner_count; ++corner)
    {
        henka_authoring_edge* edge = authoring_edge(mesh, new_edges[corner]);
        size_t face_index;
        if (edge == NULL || !edge->active)
        {
            continue;
        }
        for (face_index = 0U; face_index < edge->face_count; ++face_index)
        {
            if (edge->faces[face_index] == face->id)
            {
                for (; face_index + 1U < edge->face_count; ++face_index)
                {
                    edge->faces[face_index] = edge->faces[face_index + 1U];
                }
                --edge->face_count;
                edge->faces[edge->face_count] = HENKA_AUTHORING_INVALID_ID;
                if (edge->face_count == 0U)
                {
                    edge->active = false;
                    (void)authoring_id_lookup_remove(
                        mesh->edge_id_lookup,
                        mesh->edge_id_lookup_capacity,
                        edge->id);
                    memset(edge, 0, sizeof(*edge));
                    authoring_note_edge_slot_free(
                        mesh, (size_t)(edge - mesh->edges));
                    --mesh->active_edges;
                }
                break;
            }
        }
    }
    mesh->next_face_id = previous_next_face_id;
    mesh->next_edge_id = previous_next_edge_id;
    mesh->edge_lookup_ready = false;
    henka_free(face->vertices);
    henka_free(face->edges);
    henka_free(face->uvs);
    memset(face, 0, sizeof(*face));
    authoring_note_face_slot_free(mesh, face_slot);
    *out_id = HENKA_AUTHORING_INVALID_ID;
    return result;
}

henka_result henka_authoring_mesh_remove_face(henka_authoring_mesh* mesh, henka_authoring_face_id id)
{
    henka_authoring_face* face = authoring_face(mesh, id);
    size_t face_slot;
    size_t corner;
    if (face == NULL || !face->active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face_slot = (size_t)(face - mesh->faces);
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        henka_authoring_edge* edge = authoring_edge(mesh, face->edges[corner]);
        size_t face_index;
        if (edge == NULL || !edge->active)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (face_index = 0U; face_index < edge->face_count; ++face_index)
        {
            if (edge->faces[face_index] == id)
            {
                for (; face_index + 1U < edge->face_count; ++face_index)
                {
                    edge->faces[face_index] = edge->faces[face_index + 1U];
                }
                --edge->face_count;
                edge->faces[edge->face_count] = HENKA_AUTHORING_INVALID_ID;
                if (edge->face_count == 0U)
                {
                    (void)authoring_id_lookup_remove(
                        mesh->edge_id_lookup,
                        mesh->edge_id_lookup_capacity,
                        edge->id);
                    memset(edge, 0, sizeof(*edge));
                    authoring_note_edge_slot_free(
                        mesh, (size_t)(edge - mesh->edges));
                    --mesh->active_edges;
                }
                break;
            }
        }
    }
    henka_free(face->vertices);
    henka_free(face->edges);
    henka_free(face->uvs);
    (void)authoring_id_lookup_remove(
        mesh->face_lookup,
        mesh->face_lookup_capacity,
        face->id);
    memset(face, 0, sizeof(*face));
    authoring_note_face_slot_free(mesh, face_slot);
    --mesh->active_faces;
    mesh->edge_lookup_ready = false;
    return HENKA_SUCCESS;
}

typedef struct authoring_face_loop_work
{
    const henka_authoring_face_loop_update* update;
    bool active;
    size_t corner_count;
    henka_authoring_vertex_id* vertices;
    henka_authoring_edge_id* edges;
    henka_vec2* uvs;
    uint32_t material_region;
    bool smooth;
} authoring_face_loop_work;

typedef struct authoring_edge_relation
{
    henka_authoring_vertex_id low;
    henka_authoring_vertex_id high;
    henka_authoring_face_id face_id;
    size_t corner;
    henka_authoring_edge_id edge_id;
    bool hard;
    bool seam;
} authoring_edge_relation;

static int authoring_edge_relation_compare(const void* left_pointer, const void* right_pointer)
{
    const authoring_edge_relation* left = (const authoring_edge_relation*)left_pointer;
    const authoring_edge_relation* right = (const authoring_edge_relation*)right_pointer;
    if (left->low != right->low) return left->low < right->low ? -1 : 1;
    if (left->high != right->high) return left->high < right->high ? -1 : 1;
    if (left->face_id != right->face_id) return left->face_id < right->face_id ? -1 : 1;
    if (left->corner != right->corner) return left->corner < right->corner ? -1 : 1;
    return 0;
}

static henka_authoring_edge* authoring_find_edge_by_id(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id)
{
    return authoring_edge(mesh, edge_id);
}

henka_result henka_authoring_mesh_apply_face_loop_updates_internal(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_loop_update* updates,
    size_t update_count)
{
    authoring_face_loop_work* work = NULL;
    authoring_edge_relation* relations = NULL;
    size_t relation_count = 0U;
    size_t relation_capacity = 0U;
    size_t unique_relation_count = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (mesh == NULL || (update_count > 0U && updates == NULL) ||
        !henka_authoring_mesh_validate(mesh) || update_count > mesh->desc.max_faces)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < update_count; ++index)
    {
        const henka_authoring_face_loop_update* update = &updates[index];
        size_t corner;
        if (update->face_id == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_get_face(mesh, update->face_id) == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (update->remove) continue;
        if (update->vertices == NULL || update->uvs == NULL ||
            update->corner_count < 3U || update->corner_count > mesh->desc.max_face_corners)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (corner = 0U; corner < update->corner_count; ++corner)
        {
            size_t other;
            if (henka_authoring_mesh_get_vertex(mesh, update->vertices[corner]) == NULL ||
                !authoring_finite_vec2(update->uvs[corner]))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (other = corner + 1U; other < update->corner_count; ++other)
            {
                if (update->vertices[corner] == update->vertices[other])
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
        }
    }

    if (mesh->desc.max_faces > 0U)
    {
        work = henka_calloc(mesh->desc.max_faces, sizeof(*work));
        if (work == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (index = 0U; index < update_count; ++index)
    {
        const size_t slot = authoring_face_slot(mesh, updates[index].face_id);
        if (slot >= mesh->desc.max_faces || work[slot].update != NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        work[slot].update = &updates[index];
    }
    for (index = 0U; index < mesh->desc.max_faces; ++index)
    {
        const henka_authoring_face* source = &mesh->faces[index];
        const henka_authoring_face_loop_update* update;
        authoring_face_loop_work* target = &work[index];
        size_t bytes;
        if (!source->active) continue;
        update = target->update;
        if (update != NULL && update->remove) continue;
        target->active = true;
        target->corner_count = update != NULL ? update->corner_count : source->corner_count;
        target->material_region = update != NULL ? update->material_region : source->material_region;
        target->smooth = update != NULL ? update->smooth : source->smooth;
        if (!henka_checked_size_multiply(target->corner_count, sizeof(*target->vertices), &bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        target->vertices = henka_malloc(bytes);
        if (!henka_checked_size_multiply(target->corner_count, sizeof(*target->edges), &bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        target->edges = henka_malloc(bytes);
        if (!henka_checked_size_multiply(target->corner_count, sizeof(*target->uvs), &bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        target->uvs = henka_malloc(bytes);
        if (target->vertices == NULL || target->edges == NULL || target->uvs == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto cleanup;
        }
        if (update != NULL)
        {
            memcpy(target->vertices, update->vertices, target->corner_count * sizeof(*target->vertices));
            memcpy(target->uvs, update->uvs, target->corner_count * sizeof(*target->uvs));
        }
        else
        {
            memcpy(target->vertices, source->vertices, target->corner_count * sizeof(*target->vertices));
            memcpy(target->uvs, source->uvs, target->corner_count * sizeof(*target->uvs));
        }
        if (relation_capacity > SIZE_MAX - target->corner_count)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        relation_capacity += target->corner_count;
    }
    if (relation_capacity > 0U)
    {
        size_t bytes;
        if (!henka_checked_size_multiply(relation_capacity, sizeof(*relations), &bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        relations = henka_calloc(relation_capacity, sizeof(*relations));
        if (relations == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto cleanup;
        }
    }
    for (index = 0U; index < mesh->desc.max_faces; ++index)
    {
        const authoring_face_loop_work* face = &work[index];
        size_t corner;
        if (!face->active) continue;
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex_id first = face->vertices[corner];
            const henka_authoring_vertex_id second = face->vertices[(corner + 1U) % face->corner_count];
            authoring_edge_relation* relation = &relations[relation_count++];
            if (first == second)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            relation->low = first < second ? first : second;
            relation->high = first < second ? second : first;
            relation->face_id = mesh->faces[index].id;
            relation->corner = corner;
        }
    }
    if (relation_count > 1U)
    {
        qsort(relations, relation_count, sizeof(*relations), authoring_edge_relation_compare);
    }
    index = 0U;
    while (index < relation_count)
    {
        size_t end = index + 1U;
        henka_authoring_edge* existing;
        while (end < relation_count && relations[end].low == relations[index].low &&
            relations[end].high == relations[index].high)
        {
            ++end;
        }
        if (end - index > 2U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        existing = authoring_find_edge(mesh, relations[index].low, relations[index].high);
        if (existing != NULL)
        {
            relations[index].edge_id = existing->id;
            relations[index].hard = existing->hard;
            relations[index].seam = existing->seam;
        }
        else
        {
            relations[index].edge_id = HENKA_AUTHORING_INVALID_ID;
            relations[index].hard = false;
            relations[index].seam = false;
        }
        {
            size_t owner;
            for (owner = index + 1U; owner < end; ++owner)
            {
                relations[owner].edge_id = relations[index].edge_id;
                relations[owner].hard = relations[index].hard;
                relations[owner].seam = relations[index].seam;
            }
        }
        if (unique_relation_count >= mesh->desc.max_edges)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        ++unique_relation_count;
        index = end;
    }
    /* Keep loose edges and reserve every retained slot before allocating any
     * replacement diagonals. Otherwise a new relation can reuse a later
     * survivor's slot on an exactly sized mesh. */
    mesh->next_inactive_edge_slot = 0U;
    mesh->active_edges = 0U;
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        henka_authoring_edge* edge = &mesh->edges[index];
        edge->active = edge->active && edge->face_count == 0U;
        if (edge->active) ++mesh->active_edges;
        edge->face_count = 0U;
        edge->faces[0] = HENKA_AUTHORING_INVALID_ID;
        edge->faces[1] = HENKA_AUTHORING_INVALID_ID;
    }
    for (index = 0U; index < relation_count; ++index)
    {
        if (relations[index].edge_id == HENKA_AUTHORING_INVALID_ID) continue;
        henka_authoring_edge* edge = authoring_find_edge_by_id(mesh, relations[index].edge_id);
        if (!edge)
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto cleanup;
        }
        if (!edge->active) ++mesh->active_edges;
        edge->active = true;
    }
    mesh->edge_lookup_ready = false;
    for (index = 0U; index < relation_count; )
    {
        const size_t start = index;
        henka_authoring_edge* edge;
        size_t end = index + 1U;
        henka_authoring_edge_id edge_id = relations[start].edge_id;
        while (end < relation_count && relations[end].low == relations[start].low &&
            relations[end].high == relations[start].high) ++end;

        if (edge_id == HENKA_AUTHORING_INVALID_ID)
        {
            result = authoring_append_edge(
                mesh,
                relations[start].low,
                relations[start].high,
                relations[start].face_id,
                false,
                &edge_id);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            edge = authoring_find_edge_by_id(mesh, edge_id);
        }
        else
        {
            edge = authoring_find_edge_by_id(mesh, edge_id);
            if (edge != NULL)
            {
                edge->active = true;
                authoring_note_edge_slot_active(
                    mesh, (size_t)(edge - mesh->edges));
                edge->vertices[0] = relations[start].low;
                edge->vertices[1] = relations[start].high;
            }
        }
        if (edge == NULL)
        {
            result = HENKA_ERROR_UNKNOWN;
            goto cleanup;
        }
        edge->face_count = 0U;
        edge->faces[0] = HENKA_AUTHORING_INVALID_ID;
        edge->faces[1] = HENKA_AUTHORING_INVALID_ID;
        edge->hard = relations[start].hard;
        edge->seam = relations[start].seam;
        for (size_t relation_index = start; relation_index < end; ++relation_index)
        {
            if (edge->face_count < 2U)
            {
                edge->faces[edge->face_count++] = relations[relation_index].face_id;
            }
            {
                const size_t face_slot = authoring_face_slot(mesh, relations[relation_index].face_id);
                if (face_slot == SIZE_MAX)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                work[face_slot].edges[relations[relation_index].corner] = edge_id;
            }
        }
        index = end;
    }
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        if (!mesh->edges[index].active)
        {
            memset(&mesh->edges[index], 0, sizeof(mesh->edges[index]));
        }
    }
    for (index = 0U; index < mesh->desc.max_faces; ++index)
    {
        henka_authoring_face* target = &mesh->faces[index];
        authoring_face_loop_work* replacement = &work[index];
        if (target->active)
        {
            henka_free(target->vertices);
            henka_free(target->edges);
            henka_free(target->uvs);
        }
        if (!replacement->active)
        {
            if (target->active)
            {
                memset(target, 0, sizeof(*target));
                --mesh->active_faces;
            }
            continue;
        }
        target->corner_count = replacement->corner_count;
        target->vertices = replacement->vertices;
        target->edges = replacement->edges;
        target->uvs = replacement->uvs;
        target->material_region = replacement->material_region;
        target->smooth = replacement->smooth;
        target->active = true;
        replacement->vertices = NULL;
        replacement->edges = NULL;
        replacement->uvs = NULL;
    }
    result = authoring_mesh_rebuild_maps(mesh) && henka_authoring_mesh_validate(mesh)
                 ? HENKA_SUCCESS
                 : HENKA_ERROR_UNKNOWN;

cleanup:
    if (work != NULL)
    {
        for (index = 0U; index < mesh->desc.max_faces; ++index)
        {
            henka_free(work[index].vertices);
            henka_free(work[index].edges);
            henka_free(work[index].uvs);
        }
    }
    henka_free(work);
    henka_free(relations);
    return result;
}

henka_result henka_authoring_mesh_reverse_face_winding_internal(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id)
{
    henka_authoring_face* face;
    size_t first;
    size_t last;

    if (mesh == NULL || face_id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face = authoring_face(mesh, face_id);
    if (face == NULL || !face->active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (face->corner_count < 3U ||
        face->corner_count > mesh->desc.max_face_corners ||
        face->vertices == NULL || face->edges == NULL || face->uvs == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Keep corner zero fixed while reversing the remainder of the vertex/UV
     * loop. Edge IDs follow the reversed directed-corner order, while each
     * edge's undirected endpoints, adjacency, and flags remain unchanged. */
    first = 1U;
    last = face->corner_count - 1U;
    while (first < last)
    {
        const henka_authoring_vertex_id vertex = face->vertices[first];
        const henka_vec2 uv = face->uvs[first];
        face->vertices[first] = face->vertices[last];
        face->uvs[first] = face->uvs[last];
        face->vertices[last] = vertex;
        face->uvs[last] = uv;
        ++first;
        --last;
    }

    first = 0U;
    last = face->corner_count - 1U;
    while (first < last)
    {
        const henka_authoring_edge_id edge = face->edges[first];
        face->edges[first] = face->edges[last];
        face->edges[last] = edge;
        ++first;
        --last;
    }
    return HENKA_SUCCESS;
}

const henka_authoring_face* henka_authoring_mesh_get_face(const henka_authoring_mesh* mesh, henka_authoring_face_id id)
{
    const henka_authoring_face* face = authoring_face_const(mesh, id);
    return face != NULL && face->active ? face : NULL;
}

const henka_authoring_edge* henka_authoring_mesh_get_edge(const henka_authoring_mesh* mesh, henka_authoring_edge_id id)
{
    const henka_authoring_edge* edge = authoring_edge_const(mesh, id);
    return edge != NULL && edge->active ? edge : NULL;
}

henka_result henka_authoring_mesh_set_face_material_region(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id id,
    uint32_t material_region)
{
    henka_authoring_face* face = authoring_face(mesh, id);
    if (face == NULL || !face->active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face->material_region = material_region;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_add_material_slot(
    henka_authoring_mesh* mesh,
    const char* material_asset_path,
    henka_authoring_material_slot_id* out_slot_id)
{
    size_t path_length;
    char* path_copy;
    henka_authoring_material_slot_id slot_id;

    if (out_slot_id != NULL)
    {
        *out_slot_id = HENKA_AUTHORING_INVALID_ID;
    }
    /* This opaque owner is validated at construction/import. Appending one
     * material preserves existing mesh topology and table invariants. */
    if (mesh == NULL || out_slot_id == NULL ||
        !authoring_material_path_valid(material_asset_path) ||
        !mesh->material_slots || !mesh->material_slot_count ||
        mesh->material_slot_count > mesh->material_slot_capacity ||
        mesh->next_material_slot_id != (uint32_t)mesh->material_slot_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (mesh->next_material_slot_id == HENKA_AUTHORING_INVALID_ID ||
        mesh->material_slot_count >= henka_checked_array_maximum(
            sizeof(*mesh->material_slots), UINT32_MAX))
    {
        return HENKA_ERROR_LIMIT;
    }
    path_length = strlen(material_asset_path);
    path_copy = henka_malloc(path_length + 1U);
    if (path_copy == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memcpy(path_copy, material_asset_path, path_length + 1U);
    if (!authoring_material_reserve(
            (void**)&mesh->material_slots,
            &mesh->material_slot_capacity,
            mesh->material_slot_count,
            mesh->material_slot_count + 1U,
            sizeof(*mesh->material_slots)))
    {
        henka_free(path_copy);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    slot_id = mesh->next_material_slot_id;
    mesh->material_slots[mesh->material_slot_count] =
        (authoring_material_slot_entry){slot_id, path_copy};
    mesh->material_slot_count += 1U;
    mesh->next_material_slot_id = slot_id + 1U;
    *out_slot_id = slot_id;
    return HENKA_SUCCESS;
}

size_t henka_authoring_mesh_get_material_slot_count(
    const henka_authoring_mesh* mesh)
{
    return mesh != NULL ? mesh->material_slot_count : 0U;
}

henka_result henka_authoring_mesh_get_referenced_material_paths(
    const henka_authoring_mesh* mesh, const char** paths, size_t slot_count)
{
    if (!mesh || !paths || slot_count != mesh->material_slot_count ||
        !henka_authoring_mesh_validate(mesh))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U; i<slot_count; ++i) paths[i]=NULL;
    for (size_t i=0U; i<mesh->desc.max_faces; ++i)
    {
        const henka_authoring_face* face=&mesh->faces[i];
        if (!face->active) continue;
        const henka_authoring_material_slot_id slot=authoring_region_material_slot(mesh,face->material_region);
        paths[slot]=slot==HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID
            ? "" : mesh->material_slots[slot].asset_path;
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_material_slot_at(
    const henka_authoring_mesh* mesh,
    size_t ordinal,
    henka_authoring_material_slot* out_slot)
{
    if (out_slot != NULL)
    {
        *out_slot = (henka_authoring_material_slot){
            HENKA_AUTHORING_INVALID_ID, NULL};
    }
    if (mesh == NULL || out_slot == NULL ||
        !henka_authoring_mesh_validate(mesh) ||
        ordinal >= mesh->material_slot_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    out_slot->id = mesh->material_slots[ordinal].id;
    out_slot->material_asset_path = mesh->material_slots[ordinal].asset_path != NULL
        ? mesh->material_slots[ordinal].asset_path : "";
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_material_slot_path(
    const henka_authoring_mesh* mesh,
    henka_authoring_material_slot_id slot_id,
    const char** out_material_asset_path)
{
    size_t slot_index;
    if (out_material_asset_path != NULL)
    {
        *out_material_asset_path = NULL;
    }
    if (mesh == NULL || out_material_asset_path == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    slot_index = authoring_material_slot_index(mesh, slot_id);
    if (slot_index == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_material_asset_path = mesh->material_slots[slot_index].asset_path != NULL
        ? mesh->material_slots[slot_index].asset_path : "";
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_set_region_material_slot(
    henka_authoring_mesh* mesh,
    uint32_t material_region,
    henka_authoring_material_slot_id slot_id)
{
    bool found;
    size_t binding_index;
    if (mesh == NULL || material_region == HENKA_AUTHORING_INVALID_ID ||
        authoring_material_slot_index(mesh, slot_id) == SIZE_MAX ||
        mesh->region_material_binding_count > mesh->region_material_binding_capacity ||
        (mesh->region_material_binding_count && !mesh->region_material_bindings))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    binding_index = authoring_region_binding_lower_bound(
        mesh, material_region, &found);
    if (slot_id == HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID)
    {
        if (found)
        {
            memmove(
                &mesh->region_material_bindings[binding_index],
                &mesh->region_material_bindings[binding_index + 1U],
                (mesh->region_material_binding_count - binding_index - 1U) *
                    sizeof(*mesh->region_material_bindings));
            mesh->region_material_binding_count -= 1U;
        }
        return HENKA_SUCCESS;
    }
    if (found)
    {
        mesh->region_material_bindings[binding_index].slot_id = slot_id;
        return HENKA_SUCCESS;
    }
    if (mesh->region_material_binding_count >= henka_checked_array_maximum(
        sizeof(*mesh->region_material_bindings), UINT32_MAX))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!authoring_material_reserve(
            (void**)&mesh->region_material_bindings,
            &mesh->region_material_binding_capacity,
            mesh->region_material_binding_count,
            mesh->region_material_binding_count + 1U,
            sizeof(*mesh->region_material_bindings)))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (binding_index < mesh->region_material_binding_count)
    {
        memmove(
            &mesh->region_material_bindings[binding_index + 1U],
            &mesh->region_material_bindings[binding_index],
            (mesh->region_material_binding_count - binding_index) *
                sizeof(*mesh->region_material_bindings));
    }
    mesh->region_material_bindings[binding_index] =
        (authoring_region_material_binding){material_region, slot_id};
    mesh->region_material_binding_count += 1U;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_region_material_slot(
    const henka_authoring_mesh* mesh,
    uint32_t material_region,
    henka_authoring_material_slot_id* out_slot_id)
{
    bool found;
    size_t binding_index;
    if (out_slot_id != NULL)
    {
        *out_slot_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_slot_id == NULL ||
        material_region == HENKA_AUTHORING_INVALID_ID ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    binding_index = authoring_region_binding_lower_bound(
        mesh, material_region, &found);
    *out_slot_id = found
        ? mesh->region_material_bindings[binding_index].slot_id
        : HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_set_face_smoothing(henka_authoring_mesh* mesh, henka_authoring_face_id id, bool smooth)
{
    henka_authoring_face* face = authoring_face(mesh, id);
    if (face == NULL || !face->active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face->smooth = smooth;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_set_face_corner_uv(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id id,
    size_t corner,
    henka_vec2 uv)
{
    henka_authoring_face* face = authoring_face(mesh, id);
    if (face == NULL || !face->active || face->uvs == NULL || corner >= face->corner_count ||
        !authoring_finite_vec2(uv))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face->uvs[corner] = uv;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_face_corner_uv(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id id,
    size_t corner,
    henka_vec2* out_uv)
{
    const henka_authoring_face* face = authoring_face_const(mesh, id);
    if (out_uv != NULL)
    {
        *out_uv = (henka_vec2){0.0f, 0.0f};
    }
    if (face == NULL || !face->active || face->uvs == NULL || out_uv == NULL || corner >= face->corner_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_uv = face->uvs[corner];
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_set_edge_hard(henka_authoring_mesh* mesh, henka_authoring_edge_id id, bool hard)
{
    henka_authoring_edge* edge = authoring_edge(mesh, id);
    if (edge == NULL || !edge->active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    edge->hard = hard;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_set_edge_seam(henka_authoring_mesh* mesh, henka_authoring_edge_id id, bool seam)
{
    henka_authoring_edge* edge = authoring_edge(mesh, id);
    if (edge == NULL || !edge->active)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    edge->seam = seam;
    return HENKA_SUCCESS;
}

bool henka_authoring_mesh_edge_is_seam(const henka_authoring_mesh* mesh, henka_authoring_edge_id id)
{
    const henka_authoring_edge* edge = authoring_edge_const(mesh, id);
    return edge != NULL && edge->active && edge->seam;
}

size_t henka_authoring_mesh_get_vertex_edge_count(const henka_authoring_mesh* mesh, henka_authoring_vertex_id vertex_id)
{
    size_t count = 0U;
    size_t index;
    if (henka_authoring_mesh_get_vertex(mesh, vertex_id) == NULL)
    {
        return 0U;
    }
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        if (mesh->edges[index].active && (mesh->edges[index].vertices[0] == vertex_id ||
            mesh->edges[index].vertices[1] == vertex_id))
        {
            ++count;
        }
    }
    return count;
}

henka_result henka_authoring_mesh_get_vertex_edge_at(const henka_authoring_mesh* mesh, henka_authoring_vertex_id vertex_id, size_t ordinal, henka_authoring_edge_id* out_edge_id)
{
    size_t index;
    if (out_edge_id != NULL)
    {
        *out_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_edge_id == NULL || henka_authoring_mesh_get_vertex(mesh, vertex_id) == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < mesh->desc.max_edges; ++index)
    {
        const henka_authoring_edge* edge = &mesh->edges[index];
        if (edge->active && (edge->vertices[0] == vertex_id || edge->vertices[1] == vertex_id))
        {
            if (ordinal == 0U)
            {
                *out_edge_id = edge->id;
                return HENKA_SUCCESS;
            }
            --ordinal;
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

size_t henka_authoring_mesh_get_edge_face_count(const henka_authoring_mesh* mesh, henka_authoring_edge_id edge_id)
{
    const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    return edge == NULL ? 0U : edge->face_count;
}

henka_result henka_authoring_mesh_get_edge_face_at(const henka_authoring_mesh* mesh, henka_authoring_edge_id edge_id, size_t ordinal, henka_authoring_face_id* out_face_id)
{
    const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (out_face_id != NULL)
    {
        *out_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (edge == NULL || out_face_id == NULL || ordinal >= edge->face_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_face_id = edge->faces[ordinal];
    return HENKA_SUCCESS;
}

bool henka_authoring_mesh_edge_is_boundary(const henka_authoring_mesh* mesh, henka_authoring_edge_id edge_id)
{
    const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    return edge != NULL && edge->face_count == 1U;
}

static bool authoring_face_normal_components(
    const henka_authoring_mesh* mesh, const henka_authoring_face* face,
    bool area_weighted, double out[3])
{
    if (mesh == NULL || face == NULL || out == NULL || face->corner_count < 3U)
        return false;
    const henka_authoring_vertex* first = authoring_vertex_const(mesh, face->vertices[0]);
    if (first == NULL) return false;
    double normal[3] = {0.0, 0.0, 0.0};
    for (size_t j = 1U; j + 1U < face->corner_count; ++j)
    {
        const henka_authoring_vertex* a = authoring_vertex_const(mesh, face->vertices[j]);
        if (a == NULL) return false;
        const size_t end = area_weighted ? j + 2U : face->corner_count;
        for (size_t k = j + 1U; k < end; ++k)
        {
            const henka_authoring_vertex* b = authoring_vertex_const(mesh, face->vertices[k]);
            if (b == NULL) return false;
            const double u[3] = {(double)a->position.x - first->position.x,
                (double)a->position.y - first->position.y, (double)a->position.z - first->position.z};
            const double v[3] = {(double)b->position.x - first->position.x,
                (double)b->position.y - first->position.y, (double)b->position.z - first->position.z};
            const double n[3] = {u[1]*v[2] - u[2]*v[1], u[2]*v[0] - u[0]*v[2], u[0]*v[1] - u[1]*v[0]};
            if (!area_weighted)
            {
                const double length = sqrt(n[0]*n[0] + n[1]*n[1] + n[2]*n[2]);
                if (isfinite(length) && length > 0.0)
                {
                    for (size_t c = 0U; c < 3U; ++c) out[c] = n[c] / length;
                    return true;
                }
            }
            else for (size_t c = 0U; c < 3U; ++c) normal[c] += n[c];
        }
    }
    const double length = hypot(hypot(normal[0], normal[1]), normal[2]);
    if (!isfinite(length) || length <= 0.0) return false;
    for (size_t c = 0U; c < 3U; ++c) out[c] = normal[c] / length;
    return true;
}

bool henka_authoring_mesh_face_normal_area_internal(
    const henka_authoring_mesh* mesh, const henka_authoring_face* face, double out[3])
{
    return authoring_face_normal_components(mesh, face, true, out);
}

henka_result henka_authoring_mesh_get_face_normal(
    const henka_authoring_mesh* mesh, henka_authoring_face_id id, henka_vec3* out)
{
    double n[3];
    if (out == NULL || !henka_authoring_mesh_face_normal_area_internal(
            mesh, henka_authoring_mesh_get_face(mesh, id), n))
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out = (henka_vec3){(float)n[0], (float)n[1], (float)n[2]};
    return HENKA_SUCCESS;
}

static henka_vec3 authoring_face_normal(const henka_authoring_mesh* mesh, const henka_authoring_face* face)
{
    double n[3];
    /* Prefer the same area-derived normal exposed by the public face query.
     * The first nonzero cross product can be dominated by rounding when
     * a face loop contains a nearly collinear inserted edge point. Retain
     * the historical fallback for transient surfaces with cancelling area. */
    if (!henka_authoring_mesh_face_normal_area_internal(mesh, face, n) &&
        !authoring_face_normal_components(mesh, face, false, n))
        return (henka_vec3){0.0f, 0.0f, 0.0f};
    return (henka_vec3){(float)n[0], (float)n[1], (float)n[2]};
}

/* An exact collinear point at the beginning/end of a historical fan
 * can be put into the adjacent nonzero triangle without changing that
 * triangle's geometric surface, including on nonplanar polygon loops. */
static bool authoring_fan_triangle_is_zero(
    const henka_authoring_mesh* mesh, const henka_authoring_face* face, size_t triangle)
{
    const henka_vec3 p = authoring_vertex_const(mesh, face->vertices[0])->position;
    const henka_vec3 q = authoring_vertex_const(mesh, face->vertices[triangle + 1U])->position;
    const henka_vec3 r = authoring_vertex_const(mesh, face->vertices[triangle + 2U])->position;
    const double a[3] = {(double)q.x - p.x, (double)q.y - p.y, (double)q.z - p.z};
    const double b[3] = {(double)r.x - p.x, (double)r.y - p.y, (double)r.z - p.z};
    return a[1]*b[2] - a[2]*b[1] == 0.0 &&
        a[2]*b[0] - a[0]*b[2] == 0.0 &&
        a[0]*b[1] - a[1]*b[0] == 0.0;
}

static bool authoring_fan_boundary_ordered(
    const henka_authoring_mesh* mesh, const henka_authoring_face* face,
    size_t first, size_t final)
{
    const henka_vec3 p = authoring_vertex_const(mesh, face->vertices[first])->position;
    const henka_vec3 q = authoring_vertex_const(mesh, face->vertices[final % face->corner_count])->position;
    const double axis[3] = {(double)q.x-p.x, (double)q.y-p.y, (double)q.z-p.z};
    const double length_squared = axis[0]*axis[0] + axis[1]*axis[1] + axis[2]*axis[2];
    if (!isfinite(length_squared) || length_squared <= 0.0) return false;
    double previous = 0.0;
    for (size_t i = first + 1U; i < final; ++i)
    {
        const henka_vec3 point = authoring_vertex_const(mesh, face->vertices[i])->position;
        const double delta[3] = {(double)point.x-p.x, (double)point.y-p.y, (double)point.z-p.z};
        const double projection = delta[0]*axis[0] + delta[1]*axis[1] + delta[2]*axis[2];
        if (!(projection > previous && projection < length_squared)) return false;
        previous = projection;
    }
    return true;
}

static henka_result authoring_repair_collinear_fan(
    const henka_authoring_mesh* mesh, const henka_authoring_face* face,
    henka_authoring_triangle_corners** out)
{
    const size_t count = face->corner_count - 2U;
    size_t prefix = 0U;
    size_t suffix = 0U;
    while (prefix < count && authoring_fan_triangle_is_zero(mesh, face, prefix)) ++prefix;
    if (prefix == count) return HENKA_SUCCESS;
    while (suffix < count - prefix &&
        authoring_fan_triangle_is_zero(mesh, face, count - suffix - 1U)) ++suffix;
    if (prefix == 0U && suffix == 0U) return HENKA_SUCCESS;
    /* A single valid triangle bounded by both collinear chains is planar;
     * the ordinary planar triangulator handles that case. */
    if (prefix != 0U && suffix != 0U && count - prefix - suffix == 1U) return HENKA_SUCCESS;
    for (size_t i = prefix; i < count - suffix; ++i)
        if (authoring_fan_triangle_is_zero(mesh, face, i)) return HENKA_SUCCESS;
    if (prefix != 0U && !authoring_fan_boundary_ordered(mesh, face, 0U, prefix + 1U)) return HENKA_SUCCESS;
    if (suffix != 0U && !authoring_fan_boundary_ordered(mesh, face,
        count - suffix + 1U, face->corner_count)) return HENKA_SUCCESS;

    henka_authoring_triangle_corners* triangles = henka_calloc(count, sizeof(*triangles));
    if (triangles == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    for (size_t i = 0U; i < count; ++i)
        triangles[i] = (henka_authoring_triangle_corners){{0U, i + 1U, i + 2U}};
    if (prefix != 0U)
    {
        for (size_t i = 0U; i <= prefix; ++i)
            triangles[i] = (henka_authoring_triangle_corners){{i, i + 1U, prefix + 2U}};
    }
    if (suffix != 0U)
    {
        const size_t start = count - suffix - 1U;
        for (size_t i = start; i < count; ++i)
            triangles[i] = (henka_authoring_triangle_corners){{
                start + 1U, i + 2U, (i + 3U) % face->corner_count}};
    }
    *out = triangles;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_face_tessellation(
    const henka_authoring_mesh* mesh, henka_authoring_face_id id,
    henka_authoring_triangle_corners** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out = NULL;
    const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, id);
    if (!face || face->corner_count < 3U) return HENKA_ERROR_INVALID_ARGUMENT;
    if (face->corner_count == 3U) return HENKA_SUCCESS;
    /* Retain the historical diagonal when possible. A planar fan with a
     * degenerate triangle can omit a real boundary vertex from the rendered
     * surface, so use the shared polygon triangulation in that case as well. */
    const henka_authoring_vertex* first = authoring_vertex_const(mesh, face->vertices[0]);
    if (!first) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_vec3 origin = first->position;
    henka_vec3 prior = {0};
    henka_vec3 reference = {0};
    bool reversed = false;
    bool degenerate = false;
    for (size_t i = 1U; i < face->corner_count; ++i)
    {
        const henka_authoring_vertex* v = authoring_vertex_const(mesh, face->vertices[i]);
        if (!v) return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_vec3 delta = henka_vec3_subtract(v->position, origin);
        const henka_vec3 area = henka_vec3_cross(prior, delta);
        if (henka_vec3_dot(area, reference) < 0.0f) reversed = true;
        if (henka_vec3_dot(area, area) > 0.0f) reference = area;
        else if (i > 1U) degenerate = true;
        prior = delta;
    }
    if (!reversed && !degenerate) return HENKA_SUCCESS;
    if (!reversed && degenerate)
    {
        const henka_result repair = authoring_repair_collinear_fan(mesh, face, out);
        if (repair != HENKA_SUCCESS || *out != NULL) return repair;
    }

    double normal[3];
    if (!henka_authoring_mesh_face_normal_area_internal(mesh, face, normal))
        return HENKA_SUCCESS;
    for (size_t i = 1U; i < face->corner_count; ++i)
    {
        const henka_vec3 delta = henka_vec3_subtract(
            authoring_vertex_const(mesh, face->vertices[i])->position, origin);
        const double offset = normal[0]*delta.x + normal[1]*delta.y + normal[2]*delta.z;
        if (fabs(offset) > 1e-4) return HENKA_SUCCESS;
    }

    henka_authoring_vertex_id (*triangles)[3] = NULL;
    henka_vec2 (*uvs)[3] = NULL;
    henka_result result = henka_authoring_face_triangles_internal(mesh, face, &triangles, &uvs);
    /* A pose or interactive bevel can give a retained loop no simple planar
     * interior (e.g. an overlap or collapse). Render and query the historical
     * triangles in that domain rather than rejecting an existing surface.
     * Resource/representation failures must still reach the caller. */
    if (result == HENKA_ERROR_INVALID_ARGUMENT) return HENKA_SUCCESS;
    if (result != HENKA_SUCCESS) return result;
    henka_authoring_triangle_corners* spans = henka_calloc(face->corner_count - 2U, sizeof(*spans));
    if (!spans) result = HENKA_ERROR_OUT_OF_MEMORY;
    for (size_t i = 0; result == HENKA_SUCCESS && i < face->corner_count - 2U; ++i)
    {
        for (size_t j = 0; j < 3U; ++j)
        {
            size_t k = 0;
            while (k < face->corner_count && face->vertices[k] != triangles[i][j]) ++k;
            if (k == face->corner_count)
            {
                result = HENKA_ERROR_INVALID_STATE;
                break;
            }
            spans[i].corner[j] = k;
        }
    }
    henka_free(triangles);
    henka_free(uvs);
    if (result == HENKA_SUCCESS) *out = spans;
    else henka_free(spans);
    return result;
}

henka_result henka_authoring_mesh_evaluate(const henka_authoring_mesh* mesh, henka_authoring_render_data* out_data)
{
    enum { SMOOTH_NORMAL_PRESENT = 1U, FACE_HARD_ENDPOINT = 2U };
    henka_vec3* face_normals = NULL;
    henka_vec3* smooth_vertex_normals = NULL;
    unsigned char* smooth_vertex_normal_valid = NULL;
    authoring_evaluation_face* ordered_faces = NULL;
    size_t required_vertices = 0U;
    size_t required_indices = 0U;
    size_t required_faces = 0U;
    size_t required_sections = 0U;
    size_t face_index;
    size_t output_face_ordinal;
    size_t face_cursor = 0U;
    size_t output_vertex = 0U;
    size_t output_index = 0U;
    henka_result result = HENKA_SUCCESS;
    if (out_data != NULL)
    {
        out_data->vertex_count = 0U;
        out_data->index_count = 0U;
        out_data->section_count = 0U;
    }
    if (mesh == NULL || out_data == NULL || !henka_authoring_mesh_validate(mesh) ||
        out_data->vertices == NULL || out_data->indices == NULL ||
        (out_data->sections == NULL && out_data->section_capacity != 0U))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (face_index = 0U; face_index < mesh->desc.max_faces; ++face_index)
    {
        const henka_authoring_face* face = &mesh->faces[face_index];
        if (face->active)
        {
            required_vertices += face->corner_count;
            required_indices += (face->corner_count - 2U) * 3U;
            required_faces += 1U;
        }
    }
    if (out_data->sections != NULL && required_faces > 0U)
    {
        size_t allocation_size;
        if (!henka_checked_size_multiply(
                required_faces, sizeof(*ordered_faces), &allocation_size))
        {
            return HENKA_ERROR_LIMIT;
        }
        ordered_faces = henka_malloc(allocation_size);
        if (ordered_faces == NULL)
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        output_face_ordinal = 0U;
        for (face_index = 0U; face_index < mesh->desc.max_faces; ++face_index)
        {
            const henka_authoring_face* face = &mesh->faces[face_index];
            if (face->active)
            {
                ordered_faces[output_face_ordinal++] = (authoring_evaluation_face){
                    face_index,
                    authoring_region_material_slot(mesh, face->material_region)};
            }
        }
        qsort(
            ordered_faces,
            required_faces,
            sizeof(*ordered_faces),
            authoring_evaluation_face_compare);
        for (output_face_ordinal = 0U;
            output_face_ordinal < required_faces;
            ++output_face_ordinal)
        {
            if (output_face_ordinal == 0U ||
                ordered_faces[output_face_ordinal - 1U].material_slot_id !=
                    ordered_faces[output_face_ordinal].material_slot_id)
            {
                required_sections += 1U;
            }
        }
    }
    if (required_vertices > out_data->vertex_capacity ||
        required_indices > out_data->index_capacity ||
        (out_data->sections != NULL &&
            required_sections > out_data->section_capacity))
    {
        henka_free(ordered_faces);
        return HENKA_ERROR_LIMIT;
    }

    if (mesh->desc.max_faces > 0U)
    {
        face_normals = henka_calloc(mesh->desc.max_faces, sizeof(*face_normals));
        if (face_normals == NULL)
        {
            henka_free(ordered_faces);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
    }
    if (mesh->desc.max_vertices > 0U)
    {
        smooth_vertex_normals = henka_calloc(mesh->desc.max_vertices, sizeof(*smooth_vertex_normals));
        smooth_vertex_normal_valid = henka_calloc(mesh->desc.max_vertices, sizeof(*smooth_vertex_normal_valid));
        if (smooth_vertex_normals == NULL || smooth_vertex_normal_valid == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto cleanup;
        }
    }

    for (face_index = 0U; face_index < mesh->desc.max_faces; ++face_index)
    {
        const henka_authoring_face* face = &mesh->faces[face_index];
        size_t corner;
        if (!face->active)
        {
            continue;
        }
        face_normals[face_index] = authoring_face_normal(mesh, face);
        if (face->corner_count > 3U)
        {
            henka_vec3 winding;
            if (henka_authoring_mesh_get_face_normal(mesh, face->id, &winding) == HENKA_SUCCESS &&
                henka_vec3_dot(winding, face_normals[face_index]) < 0.0f)
                face_normals[face_index] = winding;
        }
        if (henka_vec3_length(face_normals[face_index]) <= 0.00001f)
        {
            result = HENKA_ERROR_NUMERIC_RANGE;
            goto cleanup;
        }
        if (!face->smooth)
        {
            continue;
        }
        /* Mark hard-edge endpoints once for this face, using a transient
         * second bit in the already-owned vertex status array. This also
         * handles repeated vertex references in accepted legacy meshes;
         * unlike scanning every edge for every corner, the work is linear
         * in the polygon's corner count. Clear the transient marks before
         * proceeding to the next face. */
        bool hard_edge_seen = false;
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_edge* edge = authoring_edge_const(mesh, face->edges[corner]);
            if (edge != NULL && edge->hard)
            {
                for (size_t endpoint = 0U; endpoint < 2U; ++endpoint)
                {
                    const size_t slot = authoring_vertex_slot(mesh, edge->vertices[endpoint]);
                    if (slot >= mesh->desc.max_vertices)
                    {
                        result = HENKA_ERROR_INVALID_ARGUMENT;
                        goto cleanup;
                    }
                    smooth_vertex_normal_valid[slot] |= FACE_HARD_ENDPOINT;
                }
                hard_edge_seen = true;
            }
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex_id vertex_id = face->vertices[corner];
            const size_t vertex_index = authoring_vertex_slot(mesh, vertex_id);
            if (vertex_index == SIZE_MAX || vertex_index >= mesh->desc.max_vertices)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            if ((smooth_vertex_normal_valid[vertex_index] & FACE_HARD_ENDPOINT) == 0U)
            {
                smooth_vertex_normals[vertex_index] = henka_vec3_add(
                    smooth_vertex_normals[vertex_index],
                    face_normals[face_index]);
                smooth_vertex_normal_valid[vertex_index] |= SMOOTH_NORMAL_PRESENT;
            }
        }
        if (hard_edge_seen)
        {
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                const size_t slot = authoring_vertex_slot(mesh, face->vertices[corner]);
                smooth_vertex_normal_valid[slot] &= SMOOTH_NORMAL_PRESENT;
            }
        }
    }
    for (face_index = 0U; face_index < mesh->desc.max_vertices; ++face_index)
    {
        if (smooth_vertex_normal_valid[face_index] != 0U &&
            henka_vec3_length(smooth_vertex_normals[face_index]) > 0.00001f)
        {
            smooth_vertex_normals[face_index] = henka_vec3_normalize(smooth_vertex_normals[face_index]);
        }
        else
        {
            smooth_vertex_normal_valid[face_index] = 0U;
        }
    }

    if (out_data->sections != NULL)
    {
        size_t section_index = 0U;
        size_t section_first_index = 0U;
        for (output_face_ordinal = 0U;
            output_face_ordinal < required_faces;
            ++output_face_ordinal)
        {
            const authoring_evaluation_face* ordered_face =
                &ordered_faces[output_face_ordinal];
            const henka_authoring_face* face =
                &mesh->faces[ordered_face->face_index];
            const size_t face_index_count = (face->corner_count - 2U) * 3U;
            if (output_face_ordinal == 0U ||
                ordered_faces[output_face_ordinal - 1U].material_slot_id !=
                    ordered_face->material_slot_id)
            {
                out_data->sections[section_index] =
                    (henka_authoring_render_section){
                        ordered_face->material_slot_id,
                        section_first_index,
                        0U};
                section_index += 1U;
            }
            out_data->sections[section_index - 1U].index_count +=
                face_index_count;
            section_first_index += face_index_count;
        }
    }

    for (output_face_ordinal = 0U;
        output_face_ordinal < required_faces;
        ++output_face_ordinal)
    {
        const henka_authoring_face* face;
        henka_vec3 face_normal;
        size_t corner;
        if (ordered_faces != NULL)
        {
            face_index = ordered_faces[output_face_ordinal].face_index;
        }
        else
        {
            while (face_cursor < mesh->desc.max_faces &&
                !mesh->faces[face_cursor].active)
            {
                face_cursor += 1U;
            }
            face_index = face_cursor++;
        }
        face = &mesh->faces[face_index];
        face_normal = face_normals[face_index];
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex* source = authoring_vertex_const(mesh, face->vertices[corner]);
            const size_t vertex_index = authoring_vertex_slot(mesh, source->id);
            out_data->vertices[output_vertex].position = source->position;
            out_data->vertices[output_vertex].uv = face->uvs[corner];
            out_data->vertices[output_vertex].material_region = face->material_region;
            out_data->vertices[output_vertex].normal = face->smooth &&
                    vertex_index < mesh->desc.max_vertices &&
                    smooth_vertex_normal_valid[vertex_index] != 0U
                ? smooth_vertex_normals[vertex_index]
                : face_normal;
            out_data->vertices[output_vertex].tangent = (henka_vec4){1.0f, 0.0f, 0.0f, 1.0f};
            ++output_vertex;
        }
        henka_authoring_triangle_corners* triangles = NULL;
        result = henka_authoring_mesh_face_tessellation(mesh, face->id, &triangles);
        if (result != HENKA_SUCCESS) goto cleanup;
        for (corner = 0; corner < face->corner_count - 2U; ++corner)
        {
            const henka_authoring_triangle_corners tri = henka_authoring_triangle_at(triangles, corner);
            for (size_t k = 0; k < 3U; ++k)
                out_data->indices[output_index++] = (uint32_t)(output_vertex - face->corner_count + tri.corner[k]);
        }
        henka_free(triangles);
    }
    out_data->vertex_count = required_vertices;
    out_data->index_count = required_indices;
    out_data->section_count = required_sections;
cleanup:
    henka_free(ordered_faces);
    henka_free(smooth_vertex_normal_valid);
    henka_free(smooth_vertex_normals);
    henka_free(face_normals);
    return result;
}

henka_result henka_authoring_mesh_export_triangle_geometry(
    const henka_authoring_mesh* mesh,henka_authoring_triangle_geometry* out_geometry)
{
    if (!mesh || !out_geometry || out_geometry->positions || out_geometry->indices ||
        out_geometry->vertex_count || out_geometry->index_count ||
        !henka_authoring_mesh_validate(mesh) || !mesh->active_faces)
        return HENKA_ERROR_INVALID_ARGUMENT;

    size_t required_indices=0,map_bytes=0;
    for (size_t i=0;i<mesh->desc.max_faces;++i)
    {
        const henka_authoring_face* face=&mesh->faces[i];
        if (!face->active) continue;
        size_t count;
        if (face->corner_count<3U ||
            !henka_checked_size_multiply(face->corner_count-2U,3U,&count) ||
            !henka_checked_size_add(required_indices,count,&required_indices) ||
            required_indices>UINT32_MAX) return HENKA_ERROR_LIMIT;
    }
    if (!required_indices || !henka_checked_size_multiply(mesh->desc.max_vertices,
            sizeof(uint32_t),&map_bytes)) return HENKA_ERROR_LIMIT;

    uint32_t* map=henka_malloc(map_bytes);
    if (!map) return HENKA_ERROR_OUT_OF_MEMORY;
    memset(map,0xff,map_bytes);
    henka_authoring_triangle_geometry candidate={0};
    henka_result result=HENKA_SUCCESS;

    /* Only actual face references enter the dense vertex map. IDs are
     * resolved through the canonical slot lookup, not position welding. */
    for (size_t i=0;i<mesh->desc.max_faces;++i)
    {
        const henka_authoring_face* face=&mesh->faces[i];
        if (!face->active) continue;
        for (size_t j=0;j<face->corner_count;++j)
        {
            const size_t slot=authoring_vertex_slot(mesh,face->vertices[j]);
            if (slot>=mesh->desc.max_vertices || !mesh->vertices[slot].active)
            {result=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup_geometry;}
            if (map[slot]==UINT32_MAX)
            {
                if (candidate.vertex_count==UINT32_MAX)
                {result=HENKA_ERROR_LIMIT;goto cleanup_geometry;}
                ++candidate.vertex_count;
                map[slot]=0;
            }
        }
    }
    size_t position_bytes=0,index_bytes=0;
    if (!henka_checked_size_multiply(candidate.vertex_count,sizeof(*candidate.positions),&position_bytes) ||
        !henka_checked_size_multiply(required_indices,sizeof(*candidate.indices),&index_bytes))
    {result=HENKA_ERROR_LIMIT;goto cleanup_geometry;}
    candidate.positions=henka_malloc(position_bytes);
    candidate.indices=henka_malloc(index_bytes);
    if (!candidate.positions || !candidate.indices)
    {result=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup_geometry;}
    uint32_t next=0;
    for (size_t i=0;i<mesh->desc.max_vertices;++i)
    {
        if (map[i]==UINT32_MAX) continue;
        map[i]=next;
        candidate.positions[next++]=mesh->vertices[i].position;
    }
    for (size_t i=0;i<mesh->desc.max_faces;++i)
    {
        const henka_authoring_face* face=&mesh->faces[i];
        if (!face->active) continue;
        henka_authoring_triangle_corners* triangles=NULL;
        result=henka_authoring_mesh_face_tessellation(mesh,face->id,&triangles);
        if (result!=HENKA_SUCCESS)
        {henka_free(triangles);goto cleanup_geometry;}
        for (size_t j=0;j<face->corner_count-2U;++j)
        {
            const henka_authoring_triangle_corners tri=henka_authoring_triangle_at(triangles,j);
            for (size_t k=0;k<3U;++k)
            {
                const size_t slot=authoring_vertex_slot(mesh,face->vertices[tri.corner[k]]);
                if (slot>=mesh->desc.max_vertices || map[slot]==UINT32_MAX)
                {henka_free(triangles);result=HENKA_ERROR_INVALID_STATE;goto cleanup_geometry;}
                candidate.indices[candidate.index_count++]=map[slot];
            }
        }
        henka_free(triangles);
    }
    if (candidate.index_count!=required_indices || next!=candidate.vertex_count)
    {result=HENKA_ERROR_INVALID_STATE;goto cleanup_geometry;}
    *out_geometry=candidate;
    candidate=(henka_authoring_triangle_geometry){0};
cleanup_geometry:
    henka_free(map);
    henka_authoring_triangle_geometry_destroy(&candidate);
    return result;
}
void henka_authoring_triangle_geometry_destroy(henka_authoring_triangle_geometry* geometry)
{
    if (geometry==NULL) return;
    henka_free(geometry->positions);
    henka_free(geometry->indices);
    *geometry=(henka_authoring_triangle_geometry){0};
}

static bool authoring_desc_equal(const henka_authoring_mesh_desc* left, const henka_authoring_mesh_desc* right)
{
    return left->max_vertices == right->max_vertices && left->max_edges == right->max_edges &&
        left->max_faces == right->max_faces && left->max_face_corners == right->max_face_corners;
}

static henka_result authoring_clone_with_space(const henka_authoring_mesh* source,
    const henka_authoring_mesh_desc* space, henka_authoring_mesh** out_mesh)
{
    henka_authoring_mesh* clone;
    size_t index;
    henka_result result;
    if (source == NULL || out_mesh == NULL || !henka_authoring_mesh_validate(source))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (space && (space->max_vertices < source->desc.max_vertices ||
        space->max_edges < source->desc.max_edges || space->max_faces < source->desc.max_faces ||
        space->max_face_corners < source->desc.max_face_corners)) return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_authoring_mesh_create(space ? space : &source->desc, &clone);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    clone->active_vertices = source->active_vertices;
    clone->active_edges = source->active_edges;
    clone->active_faces = source->active_faces;
    clone->next_vertex_id = source->next_vertex_id;
    clone->next_edge_id = source->next_edge_id;
    clone->next_face_id = source->next_face_id;
    clone->lineage_id = source->lineage_id;
    result = authoring_copy_material_assignments(source, clone);
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(clone);
        return result;
    }
    memcpy(clone->vertices, source->vertices, source->desc.max_vertices * sizeof(*source->vertices));
    memcpy(clone->edges, source->edges, source->desc.max_edges * sizeof(*source->edges));
    clone->edge_lookup_ready = false;
    for (index = 0U; index < source->desc.max_faces; ++index)
    {
        const henka_authoring_face* source_face = &source->faces[index];
        henka_authoring_face* clone_face = &clone->faces[index];
        *clone_face = *source_face;
        clone_face->vertices = NULL;
        clone_face->edges = NULL;
        clone_face->uvs = NULL;
        if (source_face->active)
        {
            clone_face->vertices = henka_malloc(source_face->corner_count * sizeof(*clone_face->vertices));
            clone_face->edges = henka_malloc(source_face->corner_count * sizeof(*clone_face->edges));
            clone_face->uvs = henka_malloc(source_face->corner_count * sizeof(*clone_face->uvs));
            if (clone_face->vertices == NULL || clone_face->edges == NULL || clone_face->uvs == NULL)
            {
                henka_authoring_mesh_destroy(clone);
                return HENKA_ERROR_OUT_OF_MEMORY;
            }
            memcpy(clone_face->vertices, source_face->vertices,
                source_face->corner_count * sizeof(*clone_face->vertices));
            memcpy(clone_face->edges, source_face->edges,
                source_face->corner_count * sizeof(*clone_face->edges));
            memcpy(clone_face->uvs, source_face->uvs,
                source_face->corner_count * sizeof(*clone_face->uvs));
        }
    }
    if (!authoring_mesh_rebuild_maps(clone) || !henka_authoring_mesh_validate(clone))
    {
        henka_authoring_mesh_destroy(clone);
        return HENKA_ERROR_UNKNOWN;
    }
    *out_mesh = clone;
    return HENKA_SUCCESS;
}

static henka_result authoring_mesh_clone_internal(const henka_authoring_mesh* source,
    henka_authoring_mesh** out_mesh)
{
    return authoring_clone_with_space(source, NULL, out_mesh);
}

#include "authoring_combine.inc"

henka_result henka_authoring_mesh_clone(const henka_authoring_mesh* source, henka_authoring_mesh** out_mesh)
{
    if (out_mesh != NULL)
    {
        *out_mesh = NULL;
    }
    return authoring_mesh_clone_internal(source, out_mesh);
}

static void authoring_mesh_swap(henka_authoring_mesh* left, henka_authoring_mesh* right)
{
    const uint64_t left_instance_id = left->instance_id;
    const uint64_t right_instance_id = right->instance_id;
    const uint64_t left_lineage_id = left->lineage_id;
    const uint64_t right_lineage_id = right->lineage_id;
    henka_authoring_mesh temporary = *left;
    *left = *right;
    *right = temporary;
    left->instance_id = left_instance_id;
    right->instance_id = right_instance_id;
    left->lineage_id = left_lineage_id;
    right->lineage_id = right_lineage_id;
}

henka_result henka_authoring_mesh_reserve(henka_authoring_mesh* mesh,
    const henka_authoring_mesh_desc* minimum)
{
    if(mesh==NULL||minimum==NULL)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh_desc target=mesh->desc;
    if(minimum->max_vertices>target.max_vertices)target.max_vertices=minimum->max_vertices;
    if(minimum->max_edges>target.max_edges)target.max_edges=minimum->max_edges;
    if(minimum->max_faces>target.max_faces)target.max_faces=minimum->max_faces;
    if(minimum->max_face_corners>target.max_face_corners)target.max_face_corners=minimum->max_face_corners;
    if(authoring_desc_equal(&mesh->desc,&target))return HENKA_SUCCESS;
    henka_authoring_mesh* candidate=NULL;
    const henka_result result=authoring_clone_with_space(mesh,&target,&candidate);
    if(result!=HENKA_SUCCESS)return result;
    authoring_mesh_swap(mesh,candidate);
    henka_authoring_mesh_destroy(candidate);
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_copy(henka_authoring_mesh* destination, const henka_authoring_mesh* source)
{
    henka_authoring_mesh* replacement = NULL;
    henka_result result;
    if (destination == NULL || source == NULL || !authoring_desc_equal(&destination->desc, &source->desc))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = authoring_mesh_clone_internal(source, &replacement);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    authoring_mesh_swap(destination, replacement);
    henka_authoring_mesh_destroy(replacement);
    return HENKA_SUCCESS;
}

typedef struct authoring_quad_boundary
{
    henka_authoring_vertex_id previous;
    henka_authoring_vertex_id opposite;
    henka_authoring_vertex_id next;
    henka_vec2 previous_uv;
    henka_vec2 opposite_uv;
    henka_vec2 next_uv;
} authoring_quad_boundary;

typedef struct authoring_quad_candidate
{
    henka_authoring_edge_id edge_id;
    henka_authoring_face_id first_face;
    henka_authoring_face_id second_face;
    float score;
} authoring_quad_candidate;

static bool authoring_quad_uv_near(
    henka_vec2 left,
    henka_vec2 right,
    float epsilon)
{
    return fabsf(left.x - right.x) <= epsilon &&
        fabsf(left.y - right.y) <= epsilon;
}

static float authoring_quad_vec3_dot(
    henka_vec3 left,
    henka_vec3 right)
{
    return left.x * right.x +
        left.y * right.y +
        left.z * right.z;
}

static bool authoring_quad_triangle_boundary(
    const henka_authoring_face* face,
    henka_authoring_vertex_id shared_first,
    henka_authoring_vertex_id shared_second,
    authoring_quad_boundary* out_boundary)
{
    size_t opposite_index;
    size_t previous_index;
    size_t next_index;
    henka_authoring_vertex_id opposite;

    if (face == NULL ||
        out_boundary == NULL ||
        face->corner_count != 3U)
    {
        return false;
    }

    for (opposite_index = 0U;
         opposite_index < 3U;
         ++opposite_index)
    {
        opposite = face->vertices[opposite_index];

        if (opposite != shared_first &&
            opposite != shared_second)
        {
            break;
        }
    }

    if (opposite_index >= 3U)
    {
        return false;
    }

    previous_index = (opposite_index + 2U) % 3U;
    next_index = (opposite_index + 1U) % 3U;

    if (!(
            (face->vertices[previous_index] == shared_first &&
             face->vertices[next_index] == shared_second) ||
            (face->vertices[previous_index] == shared_second &&
             face->vertices[next_index] == shared_first)))
    {
        return false;
    }

    out_boundary->previous = face->vertices[previous_index];
    out_boundary->opposite = face->vertices[opposite_index];
    out_boundary->next = face->vertices[next_index];

    out_boundary->previous_uv = face->uvs[previous_index];
    out_boundary->opposite_uv = face->uvs[opposite_index];
    out_boundary->next_uv = face->uvs[next_index];

    return true;
}

static bool authoring_quad_candidate_from_edge(
    const henka_authoring_mesh* mesh,
    const henka_authoring_edge* edge,
    float minimum_normal_dot,
    float minimum_diagonal_ratio,
    float uv_epsilon,
    authoring_quad_candidate* out_candidate)
{
    const henka_authoring_face* first;
    const henka_authoring_face* second;
    authoring_quad_boundary first_boundary;
    authoring_quad_boundary second_boundary;
    const henka_authoring_vertex* previous_vertex;
    const henka_authoring_vertex* first_opposite_vertex;
    const henka_authoring_vertex* next_vertex;
    const henka_authoring_vertex* second_opposite_vertex;
    henka_vec3 first_normal;
    henka_vec3 second_normal;
    float normal_dot;
    float shared_length;
    float perimeter_total;
    float average_perimeter;
    float diagonal_ratio;
    float first_area;
    float second_area;
    float area_balance;

    if (mesh == NULL ||
        edge == NULL ||
        out_candidate == NULL ||
        !edge->active ||
        edge->hard || edge->seam ||
        edge->face_count != 2U)
    {
        return false;
    }

    first = henka_authoring_mesh_get_face(
        mesh,
        edge->faces[0]);
    second = henka_authoring_mesh_get_face(
        mesh,
        edge->faces[1]);

    if (first == NULL ||
        second == NULL ||
        first->corner_count != 3U ||
        second->corner_count != 3U ||
        first->material_region != second->material_region ||
        first->smooth != second->smooth)
    {
        return false;
    }

    if (!authoring_quad_triangle_boundary(
            first,
            edge->vertices[0],
            edge->vertices[1],
            &first_boundary) ||
        !authoring_quad_triangle_boundary(
            second,
            edge->vertices[0],
            edge->vertices[1],
            &second_boundary))
    {
        return false;
    }

    if (first_boundary.previous != second_boundary.next ||
        first_boundary.next != second_boundary.previous)
    {
        return false;
    }

    if (!authoring_quad_uv_near(
            first_boundary.previous_uv,
            second_boundary.next_uv,
            uv_epsilon) ||
        !authoring_quad_uv_near(
            first_boundary.next_uv,
            second_boundary.previous_uv,
            uv_epsilon))
    {
        return false;
    }

    first_normal = authoring_face_normal(mesh, first);
    second_normal = authoring_face_normal(mesh, second);

    normal_dot = authoring_quad_vec3_dot(
        first_normal,
        second_normal);

    if (!isfinite(normal_dot) ||
        normal_dot < minimum_normal_dot)
    {
        return false;
    }

    previous_vertex = henka_authoring_mesh_get_vertex(
        mesh,
        first_boundary.previous);
    first_opposite_vertex = henka_authoring_mesh_get_vertex(
        mesh,
        first_boundary.opposite);
    next_vertex = henka_authoring_mesh_get_vertex(
        mesh,
        first_boundary.next);
    second_opposite_vertex = henka_authoring_mesh_get_vertex(
        mesh,
        second_boundary.opposite);

    if (previous_vertex == NULL ||
        first_opposite_vertex == NULL ||
        next_vertex == NULL ||
        second_opposite_vertex == NULL)
    {
        return false;
    }

    shared_length = henka_vec3_length(
        henka_vec3_subtract(
            previous_vertex->position,
            next_vertex->position));

    perimeter_total =
        henka_vec3_length(
            henka_vec3_subtract(
                previous_vertex->position,
                first_opposite_vertex->position)) +
        henka_vec3_length(
            henka_vec3_subtract(
                first_opposite_vertex->position,
                next_vertex->position)) +
        henka_vec3_length(
            henka_vec3_subtract(
                next_vertex->position,
                second_opposite_vertex->position)) +
        henka_vec3_length(
            henka_vec3_subtract(
                second_opposite_vertex->position,
                previous_vertex->position));

    average_perimeter = perimeter_total * 0.25f;

    if (!isfinite(shared_length) ||
        !isfinite(average_perimeter) ||
        average_perimeter <= 0.000001f)
    {
        return false;
    }

    diagonal_ratio = shared_length / average_perimeter;

    if (!isfinite(diagonal_ratio) ||
        diagonal_ratio < minimum_diagonal_ratio)
    {
        return false;
    }

    first_area =
        0.5f *
        henka_vec3_length(
            henka_vec3_cross(
                henka_vec3_subtract(
                    first_opposite_vertex->position,
                    previous_vertex->position),
                henka_vec3_subtract(
                    next_vertex->position,
                    previous_vertex->position)));

    second_area =
        0.5f *
        henka_vec3_length(
            henka_vec3_cross(
                henka_vec3_subtract(
                    second_opposite_vertex->position,
                    next_vertex->position),
                henka_vec3_subtract(
                    previous_vertex->position,
                    next_vertex->position)));

    if (first_area <= 0.0000001f ||
        second_area <= 0.0000001f)
    {
        return false;
    }

    area_balance =
        first_area < second_area
            ? first_area / second_area
            : second_area / first_area;

    out_candidate->edge_id = edge->id;
    out_candidate->first_face = first->id;
    out_candidate->second_face = second->id;
    out_candidate->score =
        normal_dot * 4.0f +
        diagonal_ratio * 2.0f +
        area_balance;

    return true;
}

static int authoring_quad_candidate_compare(
    const void* left_pointer,
    const void* right_pointer)
{
    const authoring_quad_candidate* left =
        (const authoring_quad_candidate*)left_pointer;
    const authoring_quad_candidate* right =
        (const authoring_quad_candidate*)right_pointer;

    if (left->score > right->score)
    {
        return -1;
    }
    if (left->score < right->score)
    {
        return 1;
    }
    if (left->edge_id < right->edge_id)
    {
        return -1;
    }
    if (left->edge_id > right->edge_id)
    {
        return 1;
    }
    return 0;
}

henka_result henka_authoring_mesh_recover_quads(
    henka_authoring_mesh* mesh,
    float minimum_normal_dot,
    float minimum_diagonal_ratio,
    float uv_epsilon,
    size_t* out_merged_pairs)
{
    return henka_authoring_mesh_recover_quads_internal(mesh, minimum_normal_dot,
        minimum_diagonal_ratio, uv_epsilon, NULL, 0U, out_merged_pairs);
}

henka_result henka_authoring_mesh_recover_quads_internal(
    henka_authoring_mesh* mesh,
    float minimum_normal_dot,
    float minimum_diagonal_ratio,
    float uv_epsilon,
    const henka_authoring_face_id* region, size_t region_count,
    size_t* out_merged_pairs)
{
    authoring_quad_candidate* candidates = NULL;
    typedef struct quad_loop
    {
        henka_authoring_vertex_id vertices[4];
        henka_vec2 uvs[4];
    } quad_loop;
    bool* paired = NULL;
    quad_loop* loops = NULL;
    henka_authoring_face_loop_update* updates = NULL;
    henka_authoring_mesh* replacement = NULL;
    size_t candidate_count = 0U;
    size_t merged_pairs = 0U;
    size_t edge_index;
    size_t candidate_index;
    henka_result result = HENKA_SUCCESS;

    if (out_merged_pairs != NULL)
    {
        *out_merged_pairs = 0U;
    }

    if (mesh == NULL ||
        out_merged_pairs == NULL ||
        !henka_authoring_mesh_validate(mesh) ||
        !isfinite(minimum_normal_dot) ||
        !isfinite(minimum_diagonal_ratio) ||
        !isfinite(uv_epsilon) ||
        minimum_normal_dot < 0.0f ||
        minimum_normal_dot > 1.0f ||
        minimum_diagonal_ratio <= 0.0f ||
        uv_epsilon < 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if ((region == NULL) != (region_count == 0U) || region_count > mesh->active_faces)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (region)
    {
        /* Use the pairing scratch space for membership before sorting. */
        paired = henka_calloc(mesh->desc.max_faces, sizeof(*paired));
        if (!paired) return HENKA_ERROR_OUT_OF_MEMORY;
        for (size_t i = 0; i < region_count; ++i)
        {
            const size_t slot = authoring_face_slot(mesh, region[i]);
            if (slot >= mesh->desc.max_faces || paired[slot])
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            paired[slot] = true;
        }
        if (region_count < 2U) goto cleanup;
    }
    if (mesh->active_faces < 2U) goto cleanup;
    candidates = henka_calloc(mesh->active_edges, sizeof(*candidates));
    if (!candidates)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    for (edge_index = 0U;
         edge_index < mesh->desc.max_edges;
         ++edge_index)
    {
        if (authoring_quad_candidate_from_edge(
                mesh,
                &mesh->edges[edge_index],
                minimum_normal_dot,
                minimum_diagonal_ratio,
                uv_epsilon,
                &candidates[candidate_count]))
        {
            if (region)
            {
                const authoring_quad_candidate* pair = &candidates[candidate_count];
                const size_t a = authoring_face_slot(mesh, pair->first_face);
                const size_t b = authoring_face_slot(mesh, pair->second_face);
                if (a >= mesh->desc.max_faces || b >= mesh->desc.max_faces)
                {
                    result = HENKA_ERROR_INVALID_STATE;
                    goto cleanup;
                }
                if (!paired[a] || !paired[b]) continue;
            }
            ++candidate_count;
        }
    }

    if (candidate_count == 0U)
    {
        goto cleanup;
    }

    qsort(
        candidates,
        candidate_count,
        sizeof(*candidates),
        authoring_quad_candidate_compare);

    if (mesh->desc.max_face_corners < 4U)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    const size_t capacity = mesh->active_faces / 2U < candidate_count
        ? mesh->active_faces / 2U : candidate_count;
    if (paired) memset(paired, 0, mesh->desc.max_faces * sizeof(*paired));
    else paired = henka_calloc(mesh->desc.max_faces, sizeof(*paired));
    loops = henka_calloc(capacity, sizeof(*loops));
    updates = henka_calloc(capacity * 2U, sizeof(*updates));
    if (!paired || !loops || !updates)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (candidate_index = 0U; candidate_index < candidate_count; ++candidate_index)
    {
        const authoring_quad_candidate* candidate = &candidates[candidate_index];
        const size_t a = authoring_face_slot(mesh, candidate->first_face);
        const size_t b = authoring_face_slot(mesh, candidate->second_face);
        if (a >= mesh->desc.max_faces || b >= mesh->desc.max_faces || a == b)
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto cleanup;
        }
        if (paired[a] || paired[b]) continue;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, candidate->edge_id);
        const henka_authoring_face* first = &mesh->faces[a];
        authoring_quad_boundary left, right;
        if (!edge || !authoring_quad_triangle_boundary(first, edge->vertices[0], edge->vertices[1], &left) ||
            !authoring_quad_triangle_boundary(&mesh->faces[b], edge->vertices[0], edge->vertices[1], &right))
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto cleanup;
        }
        quad_loop* loop = &loops[merged_pairs];
        *loop = (quad_loop){{left.previous, left.opposite, left.next, right.opposite},
            {left.previous_uv, left.opposite_uv, left.next_uv, right.opposite_uv}};
        updates[2U*merged_pairs] = (henka_authoring_face_loop_update){
            first->id, false, loop->vertices, loop->uvs, 4U, first->material_region, first->smooth};
        updates[2U*merged_pairs+1U] = (henka_authoring_face_loop_update){
            .face_id = candidate->second_face, .remove = true};
        paired[a] = paired[b] = true;
        ++merged_pairs;
    }
    result = henka_authoring_mesh_clone(mesh, &replacement);
    if (result == HENKA_SUCCESS)
        result = henka_authoring_mesh_apply_face_loop_updates_internal(replacement, updates, merged_pairs * 2U);
    if (result == HENKA_SUCCESS)
    {
        authoring_mesh_swap(mesh, replacement);
        *out_merged_pairs = merged_pairs;
    }

cleanup:
    henka_authoring_mesh_destroy(replacement);
    henka_free(updates);
    henka_free(loops);
    henka_free(paired);
    henka_free(candidates);
    return result;
}

struct henka_authoring_mesh_history
{
    size_t max_steps;
    size_t undo_count;
    size_t redo_count;
    size_t undo_capacity;
    size_t redo_capacity;
    uint64_t owner_lineage_id;
    henka_authoring_mesh** undo;
    henka_authoring_mesh** redo;
};

static void authoring_history_discard_oldest(henka_authoring_mesh** snapshots, size_t* count)
{
    if (*count == 0U)
    {
        return;
    }
    henka_authoring_mesh_destroy(snapshots[0]);
    if (*count > 1U)
    {
        memmove(&snapshots[0], &snapshots[1], (*count - 1U) * sizeof(*snapshots));
    }
    --*count;
    snapshots[*count]=NULL;
}

/* Reserve before modifying either the mesh or the logical history. A zero
 * policy means no eviction; nonzero limits are explicitly caller-selected. */
static henka_result authoring_history_reserve(
    henka_authoring_mesh*** snapshots,size_t* capacity,size_t count,size_t max_steps)
{
    if (max_steps && count>=max_steps) return HENKA_SUCCESS;
    size_t required, next, bytes;
    if (!henka_checked_size_add(count,1U,&required)) return HENKA_ERROR_LIMIT;
    if (required<=*capacity) return HENKA_SUCCESS;
    const size_t representable=SIZE_MAX/sizeof(**snapshots);
    const size_t maximum=max_steps && max_steps<representable?max_steps:representable;
    const size_t initial=maximum<8U?maximum:8U;
    if (!henka_checked_capacity(*capacity,required,initial,maximum,&next) ||
        !henka_checked_size_multiply(next,sizeof(**snapshots),&bytes))
        return HENKA_ERROR_LIMIT;
    henka_authoring_mesh** grown=henka_realloc(*snapshots,bytes);
    if (!grown) return HENKA_ERROR_OUT_OF_MEMORY;
    *snapshots=grown;
    *capacity=next;
    return HENKA_SUCCESS;
}

static henka_result authoring_history_append(
    henka_authoring_mesh** snapshots,
    size_t* count,
    size_t max_steps,
    henka_authoring_mesh* snapshot)
{
    if (max_steps && *count >= max_steps)
    {
        authoring_history_discard_oldest(snapshots, count);
    }
    snapshots[(*count)++] = snapshot;
    return HENKA_SUCCESS;
}

static bool authoring_history_mesh_matches(
    const henka_authoring_mesh_history* history,
    const henka_authoring_mesh* mesh,
    bool allow_growth)
{
    if (!history || !mesh || !history->undo_count || !history->owner_lineage_id ||
        history->owner_lineage_id != mesh->lineage_id)
        return false;

    /* Only checkpointing may introduce larger storage. Restore always
     * requires the current capacity, even after crossing a growth step. */
    const henka_authoring_mesh_desc* current = &history->undo[history->undo_count - 1U]->desc;
    return authoring_desc_equal(current, &mesh->desc) ||
        (allow_growth && current->max_vertices <= mesh->desc.max_vertices &&
         current->max_edges <= mesh->desc.max_edges &&
         current->max_faces <= mesh->desc.max_faces &&
         current->max_face_corners <= mesh->desc.max_face_corners);
}

henka_result henka_authoring_mesh_history_create(const henka_authoring_mesh* initial_mesh, size_t max_steps, henka_authoring_mesh_history** out_history)
{
    henka_authoring_mesh_history* history;
    henka_authoring_mesh* initial = NULL;
    henka_result result;
    if (out_history != NULL)
    {
        *out_history = NULL;
    }
    if (out_history == NULL || initial_mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = authoring_mesh_clone_internal(initial_mesh, &initial);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    history = henka_calloc(1U, sizeof(*history));
    if (!history)
    {
        henka_authoring_mesh_destroy(initial);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    history->max_steps=max_steps;
    result=authoring_history_reserve(&history->undo,&history->undo_capacity,0U,max_steps);
    if (result!=HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(initial);
        henka_authoring_mesh_history_destroy(history);
        return result;
    }
    history->owner_lineage_id = initial_mesh->lineage_id;
    history->undo[0] = initial;
    history->undo_count = 1U;
    *out_history = history;
    return HENKA_SUCCESS;
}

void henka_authoring_mesh_history_destroy(henka_authoring_mesh_history* history)
{
    size_t index;
    if (history == NULL)
    {
        return;
    }
    for (index = 0U; index < history->undo_count; ++index)
    {
        henka_authoring_mesh_destroy(history->undo[index]);
    }
    for (index = 0U; index < history->redo_count; ++index)
    {
        henka_authoring_mesh_destroy(history->redo[index]);
    }
    henka_free(history->undo);
    henka_free(history->redo);
    henka_free(history);
}

henka_result henka_authoring_mesh_history_checkpoint(henka_authoring_mesh_history* history, const henka_authoring_mesh* mesh)
{
    henka_authoring_mesh* snapshot = NULL;
    henka_result result;
    if (!authoring_history_mesh_matches(history, mesh, true) || !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result=authoring_history_reserve(&history->undo,&history->undo_capacity,
        history->undo_count,history->max_steps);
    if (result!=HENKA_SUCCESS) return result;
    result = authoring_mesh_clone_internal(mesh, &snapshot);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    for (result = HENKA_SUCCESS; history->redo_count > 0U; --history->redo_count)
    {
        henka_authoring_mesh_destroy(history->redo[history->redo_count - 1U]);
    }
    return authoring_history_append(history->undo, &history->undo_count, history->max_steps, snapshot);
}

bool henka_authoring_mesh_history_can_undo(const henka_authoring_mesh_history* history)
{
    return history != NULL && history->undo_count > 1U;
}

bool henka_authoring_mesh_history_can_redo(const henka_authoring_mesh_history* history)
{
    return history != NULL && history->redo_count > 0U;
}

static uint32_t authoring_max_watermark(uint32_t left, uint32_t right)
{
    if (left == HENKA_AUTHORING_INVALID_ID || right == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_AUTHORING_INVALID_ID;
    }
    return left > right ? left : right;
}

static henka_result authoring_history_restore(
    henka_authoring_mesh_history* history,
    henka_authoring_mesh* mesh,
    henka_authoring_mesh** target,
    size_t target_index,
    henka_authoring_mesh** opposite,
    size_t* target_count,
    size_t* opposite_count,
    henka_authoring_history_publish_fn publish,
    void* context)
{
    henka_authoring_mesh* current = NULL;
    henka_authoring_mesh* replacement = NULL;
    henka_authoring_mesh* opposite_snapshot;
    const bool restoring_redo = target == history->redo;
    henka_result result;
    result = authoring_mesh_clone_internal(mesh, &current);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = authoring_mesh_clone_internal(target[target_index], &replacement);
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(current);
        return result;
    }
    replacement->next_vertex_id = authoring_max_watermark(
        mesh->next_vertex_id,
        replacement->next_vertex_id);
    replacement->next_edge_id = authoring_max_watermark(
        mesh->next_edge_id,
        replacement->next_edge_id);
    replacement->next_face_id = authoring_max_watermark(
        mesh->next_face_id,
        replacement->next_face_id);
    opposite_snapshot = restoring_redo
        ? target[*target_count - 1U]
        : current;
    if (publish)
    {
        result = publish(context, replacement);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(replacement);
            henka_authoring_mesh_destroy(current);
            return result;
        }
    }
    else
    {
        authoring_mesh_swap(mesh, replacement);
        henka_authoring_mesh_destroy(replacement);
    }
    if (!restoring_redo)
    {
        henka_authoring_mesh_destroy(target[*target_count - 1U]);
    }
    else
    {
        henka_authoring_mesh_destroy(current);
    }
    --*target_count;
    return authoring_history_append(
        opposite, opposite_count, history->max_steps, opposite_snapshot);
}

static henka_result authoring_history_move(
    henka_authoring_mesh_history* history, henka_authoring_mesh* mesh, bool undo,
    henka_authoring_history_publish_fn publish, void* context)
{
    if (!authoring_history_mesh_matches(history, mesh, false) ||
        !(undo ? henka_authoring_mesh_history_can_undo(history)
               : henka_authoring_mesh_history_can_redo(history)))
        return HENKA_ERROR_INVALID_ARGUMENT;

    henka_authoring_mesh*** opposite = undo ? &history->redo : &history->undo;
    size_t* capacity = undo ? &history->redo_capacity : &history->undo_capacity;
    size_t* count = undo ? &history->redo_count : &history->undo_count;
    const henka_result reserve = authoring_history_reserve(opposite, capacity, *count, history->max_steps);
    if (reserve != HENKA_SUCCESS) return reserve;
    return authoring_history_restore(history, mesh, undo ? history->undo : history->redo,
        undo ? history->undo_count - 2U : history->redo_count - 1U,
        *opposite, undo ? &history->undo_count : &history->redo_count, count, publish, context);
}

henka_result henka_authoring_mesh_history_publish(
    henka_authoring_mesh_history* history, henka_authoring_mesh* mesh, bool undo,
    henka_authoring_history_publish_fn publish, void* context)
{
    if (!publish) return HENKA_ERROR_INVALID_ARGUMENT;
    return authoring_history_move(history, mesh, undo, publish, context);
}

henka_result henka_authoring_mesh_history_undo(henka_authoring_mesh_history* history, henka_authoring_mesh* mesh)
{
    return authoring_history_move(history, mesh, true, NULL, NULL);
}

henka_result henka_authoring_mesh_history_redo(henka_authoring_mesh_history* history, henka_authoring_mesh* mesh)
{
    return authoring_history_move(history, mesh, false, NULL, NULL);
}

typedef struct authoring_binary_sink
{
    FILE* file;
    bool compare;
    bool mismatch;
} authoring_binary_sink;

/* The canonical HAMS encoder can emit bytes or compare them against an
 * existing file in one pass. No second mesh, temporary file or digest
 * collision is required to validate an unchanged checkpoint. */
static bool authoring_sink_bytes(authoring_binary_sink* sink,const void* bytes,size_t count)
{
    if (!count) return true;
    if (!bytes || !sink || !sink->file) return false;
    if (!sink->compare) return fwrite(bytes,1U,count,sink->file)==count;
    const unsigned char* expected=bytes;
    unsigned char buffer[256];
    while (count)
    {
        size_t n=count<sizeof(buffer)?count:sizeof(buffer);
        if (fread(buffer,1U,n,sink->file)!=n || memcmp(buffer,expected,n))
        {
            sink->mismatch=true;
            return false;
        }
        count-=n;expected+=n;
    }
    return true;
}

static bool authoring_sink_u32(authoring_binary_sink* sink,uint32_t value)
{
    const unsigned char bytes[sizeof(value)] = {
        (unsigned char)(value & 0xffU),
        (unsigned char)((value >> 8U) & 0xffU),
        (unsigned char)((value >> 16U) & 0xffU),
        (unsigned char)((value >> 24U) & 0xffU)};
    return authoring_sink_bytes(sink,bytes,sizeof(bytes));
}

static bool authoring_write_u32(FILE* file,uint32_t value)
{
    authoring_binary_sink sink={file,false,false};
    return authoring_sink_u32(&sink,value);
}

static bool authoring_read_u32(FILE* file, uint32_t* out_value)
{
    unsigned char bytes[sizeof(uint32_t)];
    if (out_value == NULL || fread(bytes, sizeof(bytes), 1U, file) != 1U)
    {
        return false;
    }
    *out_value = (uint32_t)bytes[0] |
        ((uint32_t)bytes[1] << 8U) |
        ((uint32_t)bytes[2] << 16U) |
        ((uint32_t)bytes[3] << 24U);
    return true;
}

static bool authoring_sink_f32(authoring_binary_sink* sink,float value)
{
    uint32_t bits;
    memcpy(&bits,&value,sizeof(bits));
    return authoring_sink_u32(sink,bits);
}

static bool authoring_write_f32(FILE* file,float value)
{
    authoring_binary_sink sink={file,false,false};
    return authoring_sink_f32(&sink,value);
}

static bool authoring_read_f32(FILE* file, float* out_value)
{
    uint32_t bits;
    if (out_value == NULL || !authoring_read_u32(file, &bits))
    {
        return false;
    }
    memcpy(out_value, &bits, sizeof(*out_value));
    return true;
}

static bool authoring_sink_byte(authoring_binary_sink* sink,unsigned char value)
{
    return authoring_sink_bytes(sink,&value,sizeof(value));
}

static bool authoring_read_byte(FILE* file, unsigned char* out_value)
{
    return out_value != NULL && fread(out_value, sizeof(*out_value), 1U, file) == 1U;
}

static bool authoring_read_bytes(FILE* file, void* bytes, size_t count)
{
    return count == 0U ||
        (bytes != NULL && fread(bytes, 1U, count, file) == count);
}

static bool authoring_write_vec3(FILE* file, henka_vec3 value)
{
    return authoring_write_f32(file, value.x) && authoring_write_f32(file, value.y) && authoring_write_f32(file, value.z);
}

static bool authoring_read_vec3(FILE* file, henka_vec3* out_value)
{
    return out_value != NULL && authoring_read_f32(file, &out_value->x) && authoring_read_f32(file, &out_value->y) && authoring_read_f32(file, &out_value->z);
}

static bool authoring_write_vec2(FILE* file, henka_vec2 value)
{
    return authoring_write_f32(file, value.x) && authoring_write_f32(file, value.y);
}

static FILE* authoring_open_file(const char* path, const char* mode)
{
    FILE* file = NULL;
#ifdef _WIN32
    if (fopen_s(&file, path, mode) != 0)
    {
        return NULL;
    }
#else
    file = fopen(path, mode);
#endif
    return file;
}

static uint32_t authoring_next_save_sequence(void)
{
#ifdef _WIN32
    return (uint32_t)InterlockedIncrement(&g_authoring_save_sequence);
#else
    return atomic_fetch_add_explicit(
        &g_authoring_save_sequence,
        1U,
        memory_order_relaxed) + 1U;
#endif
}

static bool authoring_make_temporary_path(const char* path, char** out_path)
{
    const char* slash;
    const char* backslash;
    size_t directory_length = 0U;
    size_t allocation_size;
    char* temporary_path;
    int written;
    unsigned long process_id;
    uint32_t sequence;
    if (out_path == NULL || path == NULL || path[0] == '\0')
    {
        return false;
    }
    *out_path = NULL;
    slash = strrchr(path, '/');
    backslash = strrchr(path, '\\');
    if (slash != NULL || backslash != NULL)
    {
        const char* last_separator = slash;
        if (backslash != NULL && (last_separator == NULL || backslash > last_separator))
        {
            last_separator = backslash;
        }
        directory_length = (size_t)(last_separator - path) + 1U;
        if (path[directory_length] == '\0')
        {
            return false;
        }
    }
    if (!henka_checked_size_add(
            directory_length,
            HENKA_AUTHORING_TEMP_BASENAME_CAPACITY,
            &allocation_size))
    {
        return false;
    }
    temporary_path = henka_malloc(allocation_size);
    if (temporary_path == NULL)
    {
        return false;
    }
    sequence = authoring_next_save_sequence();
#ifdef _WIN32
    process_id = (unsigned long)GetCurrentProcessId();
#else
    process_id = (unsigned long)getpid();
#endif
    if (directory_length > 0U)
    {
        memcpy(temporary_path, path, directory_length);
    }
    /* Keep atomic-write temporaries beside the destination, but independent
     * of its basename so legal destinations near legacy Windows MAX_PATH
     * still have room for the temporary filename. The process-wide sequence
     * keeps concurrent saves in this process distinct. */
    written = snprintf(
        temporary_path + directory_length,
        allocation_size - directory_length,
        ".h%08lX%08lX",
        process_id,
        (unsigned long)sequence);
    if (written < 0 || (size_t)written >= allocation_size - directory_length)
    {
        henka_free(temporary_path);
        return false;
    }
    *out_path = temporary_path;
    return true;
}

static bool authoring_read_vec2(FILE* file, henka_vec2* out_value)
{
    return out_value != NULL && authoring_read_f32(file, &out_value->x) && authoring_read_f32(file, &out_value->y);
}

static bool authoring_sink_vec2(authoring_binary_sink* sink,henka_vec2 value)
{
    return authoring_sink_f32(sink,value.x) && authoring_sink_f32(sink,value.y);
}

static bool authoring_sink_vec3(authoring_binary_sink* sink,henka_vec3 value)
{
    return authoring_sink_f32(sink,value.x) && authoring_sink_f32(sink,value.y) && authoring_sink_f32(sink,value.z);
}

static henka_result authoring_mesh_encode(const henka_authoring_mesh* mesh,authoring_binary_sink* sink)
{
    if (!sink || !sink->file || !henka_authoring_mesh_validate(mesh)) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t index;
    bool ok;
    ok = authoring_sink_bytes(sink,"HAMS",4U) && authoring_sink_u32(sink, HENKA_AUTHORING_MESH_FILE_VERSION) &&
        authoring_sink_u32(sink, (uint32_t)mesh->desc.max_vertices) &&
        authoring_sink_u32(sink, (uint32_t)mesh->desc.max_edges) &&
        authoring_sink_u32(sink, (uint32_t)mesh->desc.max_faces) &&
        authoring_sink_u32(sink, (uint32_t)mesh->desc.max_face_corners) &&
        authoring_sink_u32(sink, (uint32_t)mesh->active_vertices) &&
        authoring_sink_u32(sink, (uint32_t)mesh->active_edges) &&
        authoring_sink_u32(sink, (uint32_t)mesh->active_faces) &&
        authoring_sink_u32(sink, mesh->next_vertex_id) &&
        authoring_sink_u32(sink, mesh->next_edge_id) &&
        authoring_sink_u32(sink, mesh->next_face_id);
    for (index = 0U; ok && index < mesh->desc.max_vertices; ++index)
    {
        const henka_authoring_vertex* vertex = &mesh->vertices[index];
        if (vertex->active)
        {
            ok = authoring_sink_u32(sink, vertex->id) &&
                authoring_sink_vec3(sink, vertex->position) && authoring_sink_vec2(sink, vertex->uv) &&
                authoring_sink_u32(sink, vertex->material_region);
        }
    }
    for (index = 0U; ok && index < mesh->desc.max_edges; ++index)
    {
        const henka_authoring_edge* edge = &mesh->edges[index];
        if (edge->active)
        {
            ok = authoring_sink_u32(sink, edge->id) &&
                authoring_sink_u32(sink, edge->vertices[0]) && authoring_sink_u32(sink, edge->vertices[1]) &&
                authoring_sink_u32(sink, edge->faces[0]) && authoring_sink_u32(sink, edge->faces[1]) &&
                authoring_sink_u32(sink, (uint32_t)edge->face_count) &&
                authoring_sink_byte(sink, edge->hard ? 1U : 0U) &&
                authoring_sink_byte(sink, edge->seam ? 1U : 0U);
        }
    }
    for (index = 0U; ok && index < mesh->desc.max_faces; ++index)
    {
        const henka_authoring_face* face = &mesh->faces[index];
        size_t corner;
        if (face->active)
        {
            ok = authoring_sink_u32(sink, face->id) &&
                authoring_sink_u32(sink, (uint32_t)face->corner_count) &&
                authoring_sink_u32(sink, face->material_region) && authoring_sink_byte(sink, face->smooth ? 1U : 0U);
            for (corner = 0U; ok && corner < face->corner_count; ++corner)
            {
                ok = authoring_sink_u32(sink, face->vertices[corner]);
            }
            for (corner = 0U; ok && corner < face->corner_count; ++corner)
            {
                ok = authoring_sink_vec2(sink, face->uvs[corner]);
            }
            for (corner = 0U; ok && corner < face->corner_count; ++corner)
            {
                ok = authoring_sink_u32(sink, face->edges[corner]);
            }
        }
    }
    if (ok)
    {
        ok = authoring_sink_u32(sink, (uint32_t)mesh->material_slot_count) &&
            authoring_sink_u32(sink, (uint32_t)mesh->region_material_binding_count) &&
            authoring_sink_u32(sink, mesh->next_material_slot_id);
    }
    for (index = 0U; ok && index < mesh->material_slot_count; ++index)
    {
        const authoring_material_slot_entry* slot = &mesh->material_slots[index];
        const size_t path_length = slot->asset_path != NULL
            ? strlen(slot->asset_path) : 0U;
        ok = path_length < HENKA_AUTHORING_MATERIAL_ASSET_PATH_BYTES &&
            authoring_sink_u32(sink, slot->id) &&
            authoring_sink_u32(sink, (uint32_t)path_length) &&
            authoring_sink_bytes(sink, slot->asset_path, path_length);
    }
    for (index = 0U; ok && index < mesh->region_material_binding_count; ++index)
    {
        const authoring_region_material_binding* binding =
            &mesh->region_material_bindings[index];
        ok = authoring_sink_u32(sink, binding->region_id) &&
            authoring_sink_u32(sink, binding->slot_id);
    }
    return ok ? HENKA_SUCCESS : HENKA_ERROR_ASSET_SOURCE;
}

henka_result henka_authoring_mesh_write_stream(const henka_authoring_mesh* mesh,FILE* file)
{
    authoring_binary_sink sink={file,false,false};
    return authoring_mesh_encode(mesh,&sink);
}

henka_result henka_authoring_mesh_matches_file(const henka_authoring_mesh* mesh,const char* path,bool* out_matches)
{
    if (!mesh || !path || !path[0] || !out_matches) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_matches=false;
    FILE* file=authoring_open_file(path,"rb");
    if (!file) return HENKA_ERROR_ASSET_SOURCE;
    authoring_binary_sink sink={file,true,false};
    henka_result r=authoring_mesh_encode(mesh,&sink);
    if (r==HENKA_SUCCESS)
        *out_matches=fgetc(file)==EOF && !ferror(file);
    else if (sink.mismatch && !ferror(file)) r=HENKA_SUCCESS;
    if (ferror(file)) r=HENKA_ERROR_ASSET_SOURCE;
    if (fclose(file)!=0) r=HENKA_ERROR_ASSET_SOURCE;
    if (r!=HENKA_SUCCESS) *out_matches=false;
    return r;
}

typedef struct authoring_image
{
    const unsigned char* pixels;
    uint16_t width,height;
} authoring_image;

static henka_result authoring_write_tga(const authoring_image* image,FILE* file)
{
    const unsigned char header[18]={0,0,2,0,0,0,0,0,0,0,0,0,
        (unsigned char)image->width,(unsigned char)(image->width>>8),
        (unsigned char)image->height,(unsigned char)(image->height>>8),32,0x28};
    if (fwrite(header,1,sizeof(header),file)!=sizeof(header)) return HENKA_ERROR_ASSET_SOURCE;
    const size_t count=(size_t)image->width*image->height;
    for (size_t i=0;i<count;++i)
    {
        const unsigned char* p=image->pixels+i*4U;
        const unsigned char bgra[]={p[2],p[1],p[0],p[3]};
        if (fwrite(bgra,1,4,file)!=4) return HENKA_ERROR_ASSET_SOURCE;
    }
    return HENKA_SUCCESS;
}

static henka_result authoring_publish_output(const henka_authoring_mesh* mesh,
    const authoring_image* image,const char* path,
    henka_result (*write_mesh)(const henka_authoring_mesh*, FILE*), bool replace)
{
    FILE* file = NULL;
    char* temporary_path = NULL;
    bool ok = false;
    henka_result result;
    if (path == NULL || path[0] == '\0' || (!image && (!mesh || !henka_authoring_mesh_validate(mesh))))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_path_ensure_parent_directory(path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (!authoring_make_temporary_path(path, &temporary_path))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    file = authoring_open_file(temporary_path, "wbx");
    if (file == NULL)
    {
        henka_free(temporary_path);
        return HENKA_ERROR_ASSET_SOURCE;
    }
    result = image ? authoring_write_tga(image,file) : write_mesh(mesh,file);
    ok = result == HENKA_SUCCESS;
    ok = authoring_output_finish(file, ok);
    file = NULL;
    if (ok)
    {
        ok = (replace ? henka_file_atomic_replace(temporary_path, path)
            : henka_file_publish_new(temporary_path, path)) == HENKA_SUCCESS;
    }
    if (!ok || !replace)
    {
        remove(temporary_path);
    }
    henka_free(temporary_path);
    if (result != HENKA_SUCCESS) return result;
    return ok ? HENKA_SUCCESS : HENKA_ERROR_ASSET_SOURCE;
}

henka_result henka_authoring_save_tga(const char* path,const unsigned char* rgba,
    size_t bytes,uint16_t width,uint16_t height)
{
    if (!rgba || !width || !height || bytes%4U || bytes/4U!=(size_t)width*height)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const authoring_image image={rgba,width,height};
    return authoring_publish_output(NULL,&image,path,NULL,true);
}

static henka_result authoring_publish_mesh(const henka_authoring_mesh* mesh, const char* path,
    henka_result (*write_mesh)(const henka_authoring_mesh*, FILE*))
{
    return authoring_publish_output(mesh,NULL,path,write_mesh,true);
}

henka_result henka_authoring_mesh_save_file(const henka_authoring_mesh* mesh, const char* path)
{
    return authoring_publish_mesh(mesh, path, henka_authoring_mesh_write_stream);
}

henka_result henka_authoring_mesh_save_file_new(const henka_authoring_mesh* mesh, const char* path)
{
    return authoring_publish_output(mesh, NULL, path, henka_authoring_mesh_write_stream, false);
}

/* PLY uses shared vertex indices. Corner texture coordinates remain face
 * properties, so UV seams never require duplicating geometric vertices. */
static henka_result authoring_write_ply(const henka_authoring_mesh* mesh, FILE* file)
{
    if (!mesh->active_vertices) return HENKA_ERROR_INVALID_ARGUMENT;
    uint32_t* indices = henka_calloc(mesh->desc.max_vertices, sizeof(*indices));
    if (!indices) return HENKA_ERROR_OUT_OF_MEMORY;
    bool ok = fprintf(file,
        "ply\nformat binary_little_endian 1.0\n"
        "element vertex %zu\nproperty float x\nproperty float y\nproperty float z\n"
        "element face %zu\nproperty list uint uint vertex_indices\n"
        "property list uint float texcoord\nproperty uint material_region\nproperty uchar smooth\n"
        "element edge %zu\nproperty uint vertex1\nproperty uint vertex2\n"
        "property uchar hard\nproperty uchar seam\nend_header\n",
        mesh->active_vertices, mesh->active_faces, mesh->active_edges) >= 0;
    uint32_t index = 0;
    for (size_t i = 0; ok && i < mesh->desc.max_vertices; ++i)
    {
        if (!mesh->vertices[i].active) continue;
        indices[i] = index++;
        ok = authoring_write_vec3(file, mesh->vertices[i].position);
    }
    for (size_t i = 0; ok && i < mesh->desc.max_faces; ++i)
    {
        const henka_authoring_face* face = &mesh->faces[i];
        if (!face->active) continue;
        if (face->corner_count > UINT32_MAX / 2U)
        {
            henka_free(indices);
            return HENKA_ERROR_LIMIT;
        }
        ok = authoring_write_u32(file, (uint32_t)face->corner_count);
        for (size_t j = 0; ok && j < face->corner_count; ++j)
            ok = authoring_write_u32(file, indices[authoring_vertex_slot(mesh, face->vertices[j])]);
        if (ok) ok = authoring_write_u32(file, (uint32_t)face->corner_count * 2U);
        for (size_t j = 0; ok && j < face->corner_count; ++j)
            ok = authoring_write_vec2(file, face->uvs[j]);
        if (ok) ok = authoring_write_u32(file, face->material_region) && fputc(face->smooth, file) != EOF;
    }
    for (size_t i = 0; ok && i < mesh->desc.max_edges; ++i)
    {
        const henka_authoring_edge* edge = &mesh->edges[i];
        if (!edge->active) continue;
        ok = authoring_write_u32(file, indices[authoring_vertex_slot(mesh, edge->vertices[0])]) &&
            authoring_write_u32(file, indices[authoring_vertex_slot(mesh, edge->vertices[1])]) &&
            fputc(edge->hard, file) != EOF && fputc(edge->seam, file) != EOF;
    }
    henka_free(indices);
    return ok ? HENKA_SUCCESS : HENKA_ERROR_ASSET_SOURCE;
}

static henka_result authoring_write_facet(const henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id ids[3], FILE* file)
{
    henka_vec3 p[3];
    for (size_t j = 0; j < 3; ++j)
        p[j] = mesh->vertices[authoring_vertex_slot(mesh, ids[j])].position;
    const double ax=(double)p[1].x-p[0].x, ay=(double)p[1].y-p[0].y, az=(double)p[1].z-p[0].z;
    const double bx=(double)p[2].x-p[0].x, by=(double)p[2].y-p[0].y, bz=(double)p[2].z-p[0].z;
    const double x=ay*bz-az*by, y=az*bx-ax*bz, z=ax*by-ay*bx;
    const double length=hypot(hypot(x,y),z);
    if (!isfinite(length) || length == 0) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_vec3 normal={(float)(x/length),(float)(y/length),(float)(z/length)};
    if (!authoring_write_vec3(file,normal) || !authoring_write_vec3(file,p[0]) ||
        !authoring_write_vec3(file,p[1]) || !authoring_write_vec3(file,p[2]) ||
        fputc(0,file)==EOF || fputc(0,file)==EOF) return HENKA_ERROR_ASSET_SOURCE;
    return HENKA_SUCCESS;
}

static henka_result authoring_write_stl(const henka_authoring_mesh* mesh, FILE* file)
{
    if (!mesh->active_faces) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = 0; i < mesh->desc.max_edges; ++i)
        if (mesh->edges[i].active && !mesh->edges[i].face_count) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t count = 0;
    for (size_t i = 0; i < mesh->desc.max_faces; ++i)
    {
        if (!mesh->faces[i].active) continue;
        if (!henka_checked_size_add(count, mesh->faces[i].corner_count - 2U, &count) ||
            count > UINT32_MAX) return HENKA_ERROR_LIMIT;
    }
    const unsigned char header[80] = "Henka binary STL";
    if (!fwrite(header, sizeof(header), 1, file) ||
        !authoring_write_u32(file, (uint32_t)count)) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i = 0; i < mesh->desc.max_faces; ++i)
    {
        const henka_authoring_face* face = &mesh->faces[i];
        if (!face->active) continue;
        henka_result result;
        if (face->corner_count == 3)
            result = authoring_write_facet(mesh, face->vertices, file);
        else
        {
            henka_authoring_vertex_id (*triangles)[3] = NULL;
            henka_vec2 (*uvs)[3] = NULL;
            result = henka_authoring_face_triangles_internal(mesh, face, &triangles, &uvs);
            for (size_t j = 0; result == HENKA_SUCCESS && j < face->corner_count - 2U; ++j)
                result = authoring_write_facet(mesh, triangles[j], file);
            henka_free(triangles);
            henka_free(uvs);
        }
        if (result != HENKA_SUCCESS) return result;
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_save_ply(const henka_authoring_mesh* mesh, const char* path)
{
    return authoring_publish_mesh(mesh, path, authoring_write_ply);
}

henka_result henka_authoring_mesh_save_stl(const henka_authoring_mesh* mesh, const char* path)
{
    return authoring_publish_mesh(mesh, path, authoring_write_stl);
}

static size_t authoring_obj_vertex_index(
    const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id vertex_id,
    const size_t* vertex_indices)
{
    size_t slot;
    size_t obj_index = 1U;
    if (mesh == NULL || vertex_id == HENKA_AUTHORING_INVALID_ID)
    {
        return 0U;
    }
    if (vertex_indices != NULL)
    {
        slot = authoring_vertex_slot(mesh, vertex_id);
        return slot < mesh->desc.max_vertices && mesh->vertices[slot].active
            ? vertex_indices[slot] : 0U;
    }
    for (slot = 0U; slot < mesh->desc.max_vertices; ++slot)
    {
        if (mesh->vertices[slot].active && mesh->vertices[slot].id == vertex_id)
        {
            return obj_index;
        }
        if (mesh->vertices[slot].active)
        {
            ++obj_index;
        }
    }
    return 0U;
}

static size_t* authoring_obj_optional_indices(const henka_authoring_mesh* mesh)
{
    size_t bytes;
    henka_system_resources resources = {0};
    uint64_t available;
    if ((mesh->active_faces == 0U && mesh->active_edges == 0U) ||
        !henka_checked_size_multiply(mesh->desc.max_vertices, sizeof(size_t), &bytes))
    {
        return NULL;
    }
    if (henka_system_resources_query(&resources) == HENKA_SUCCESS &&
        henka_system_resources_working_bytes(&resources, 0U, &available) &&
        (uint64_t)bytes > available)
    {
        return NULL;
    }
    return henka_malloc(bytes);
}

henka_result henka_authoring_mesh_save_obj(
    const henka_authoring_mesh* mesh,
    const char* path)
{
    FILE* file = NULL;
    char* temporary_path = NULL;
    size_t slot;
    size_t uv_index = 1U;
    size_t emitted_vertices = 0U;
    size_t* vertex_indices = NULL;
    bool ok = false;

    if (mesh == NULL || path == NULL || path[0] == '\0' ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_path_ensure_parent_directory(path) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_ASSET_SOURCE;
    }
    if (!authoring_make_temporary_path(path, &temporary_path))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    file = authoring_open_file(temporary_path, "wbx");
    if (file == NULL)
    {
        henka_free(temporary_path);
        return HENKA_ERROR_ASSET_SOURCE;
    }
    vertex_indices = authoring_obj_optional_indices(mesh);
    ok = fprintf(file, "# Henka authored OBJ export\n") >= 0;
    for (slot = 0U; ok && slot < mesh->desc.max_vertices; ++slot)
    {
        const henka_authoring_vertex* vertex = &mesh->vertices[slot];
        if (vertex->active)
        {
            if (vertex_indices != NULL)
            {
                vertex_indices[slot] = ++emitted_vertices;
            }
            ok = fprintf(
                file,
                "v %.9g %.9g %.9g\n",
                (double)vertex->position.x,
                (double)vertex->position.y,
                (double)vertex->position.z) >= 0;
        }
    }
    for (slot = 0U; ok && slot < mesh->desc.max_faces; ++slot)
    {
        const henka_authoring_face* face = &mesh->faces[slot];
        size_t corner;
        if (!face->active)
        {
            continue;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            if (uv_index == SIZE_MAX)
            {
                ok = false;
                break;
            }
            ok = fprintf(
                file,
                "vt %.9g %.9g\n",
                (double)face->uvs[corner].x,
                (double)face->uvs[corner].y) >= 0;
            ++uv_index;
        }
    }
    uv_index = 1U;
    for (slot = 0U; ok && slot < mesh->desc.max_faces; ++slot)
    {
        const henka_authoring_face* face = &mesh->faces[slot];
        size_t corner;
        if (!face->active)
        {
            continue;
        }
        ok = fprintf(file, "f") >= 0;
        for (corner = 0U; ok && corner < face->corner_count; ++corner)
        {
            const size_t vertex_index = authoring_obj_vertex_index(
                mesh, face->vertices[corner], vertex_indices);
            if (vertex_index == 0U || uv_index == SIZE_MAX)
            {
                ok = false;
                break;
            }
            ok = fprintf(file, " %zu/%zu", vertex_index, uv_index) >= 0;
            ++uv_index;
        }
        if (ok)
        {
            ok = fprintf(file, "\n") >= 0;
        }
    }
    for (slot = 0U; ok && slot < mesh->desc.max_edges; ++slot)
    {
        const henka_authoring_edge* edge = &mesh->edges[slot];
        const size_t first_index = edge->active && edge->face_count == 0U
            ? authoring_obj_vertex_index(mesh, edge->vertices[0], vertex_indices) : 0U;
        const size_t second_index = edge->active && edge->face_count == 0U
            ? authoring_obj_vertex_index(mesh, edge->vertices[1], vertex_indices) : 0U;
        if (edge->active && edge->face_count == 0U &&
            (first_index == 0U || second_index == 0U ||
             fprintf(file, "l %zu %zu\n", first_index, second_index) < 0))
        {
            ok = false;
        }
    }
    henka_free(vertex_indices);
    ok = authoring_output_finish(file, ok);
    file = NULL;
    if (ok)
    {
#ifdef _WIN32
        ok = MoveFileExA(
            temporary_path,
            path,
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
        ok = rename(temporary_path, path) == 0;
#endif
    }
    if (!ok)
    {
        remove(temporary_path);
    }
    henka_free(temporary_path);
    return ok ? HENKA_SUCCESS : HENKA_ERROR_ASSET_SOURCE;
}

/* Determine the enclosing stream's byte extent once, using large-file
 * offsets. Embedded meshes may occupy less than this extent; the parser
 * still consumes exactly its own records and validates their contents. */
static bool authoring_stream_position(FILE* file,uint64_t* out)
{
#ifdef _WIN32
    const int64_t position=_ftelli64(file);
#else
    const off_t position=ftello(file);
#endif
    if (position<0) return false;
    *out=(uint64_t)position;
    return true;
}

static bool authoring_stream_extent(FILE* file,uint64_t* out)
{
    fpos_t origin;
    if (fgetpos(file,&origin)!=0) return false;
#ifdef _WIN32
    const bool sought=_fseeki64(file,0,SEEK_END)==0;
#else
    const bool sought=fseeko(file,0,SEEK_END)==0;
#endif
    const bool measured=sought && authoring_stream_position(file,out);
    const bool restored=fsetpos(file,&origin)==0;
    return measured && restored;
}

static bool authoring_stream_has_bytes(FILE* file,uint64_t end,uint64_t bytes)
{
    uint64_t position;
    return authoring_stream_position(file,&position) && position<=end &&
        bytes<=end-position;
}

static henka_result authoring_mesh_read_stream(const henka_authoring_mesh* mesh, FILE* file,
    bool require_eof,henka_authoring_mesh** new_mesh)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc file_desc;
    uint32_t version;
    uint32_t records[3] = {0U, 0U, 0U};
    uint32_t next_ids[3] = {0U, 0U, 0U};
    uint32_t capacities[4];
    size_t index;
    henka_result result = HENKA_ERROR_ASSET_SOURCE;
    if (!file || !new_mesh || *new_mesh)
        return HENKA_ERROR_INVALID_ARGUMENT;
    {
        char magic[4];
        if (fread(magic, sizeof(magic), 1U, file) != 1U || memcmp(magic, "HAMS", 4U) != 0 ||
            !authoring_read_u32(file, &version) ||
            (version != HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION &&
             version != HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V3 &&
             version != HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V4 &&
             version != HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V5 &&
             version != HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V6 &&
             version != HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V7 &&
             version != HENKA_AUTHORING_MESH_FILE_VERSION) ||
            !authoring_read_u32(file, &capacities[0]) || !authoring_read_u32(file, &capacities[1]) ||
            !authoring_read_u32(file, &capacities[2]) || !authoring_read_u32(file, &capacities[3]) ||
            !authoring_read_u32(file, &records[0]) || !authoring_read_u32(file, &records[1]) ||
            !authoring_read_u32(file, &records[2]))
        {
            goto cleanup;
        }
        if (authoring_file_has_stable_component_ids(version) &&
            (!authoring_read_u32(file, &next_ids[0]) ||
             !authoring_read_u32(file, &next_ids[1]) ||
             !authoring_read_u32(file, &next_ids[2])))
        {
            goto cleanup;
        }
    }
    file_desc = (henka_authoring_mesh_desc){capacities[0], capacities[1], capacities[2], capacities[3]};
    if (!authoring_file_desc_valid(version, &file_desc) ||
        (mesh && !authoring_desc_equal(&file_desc, &mesh->desc)) ||
        records[0] > capacities[0] || records[1] > capacities[1] || records[2] > capacities[2])
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    /* Counts are uint32 fields. These minimum serialized lengths fit
     * uint64 even at their maximum and do not trust declared reserves. */
    const bool stable=authoring_file_has_stable_component_ids(version);
    uint64_t minimum=(uint64_t)records[0]*(stable?28U:1U)+
        (uint64_t)records[1]*(stable?(authoring_file_has_edge_seams(version)?26U:25U):1U)+
        (uint64_t)records[2]*(stable?61U:1U);
    if (authoring_file_has_material_bindings(version)) minimum+=20U;
    uint64_t stream_end = 0U;
    if (!authoring_stream_extent(file,&stream_end) ||
        !authoring_stream_has_bytes(file,stream_end,minimum))
    {
        result=HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    if (!mesh)
    {
        /* File-authored reserves are untrusted. Reject a known impossible
         * working-set request before allocating. Explicitly sized existing
         * owners remain the caller-authorized allocation route. */
        size_t bytes;
        result=henka_authoring_mesh_desc_storage_bytes(&file_desc,&bytes);
        if (result!=HENKA_SUCCESS) goto cleanup;
        henka_system_resources resources={0};
        uint64_t available;
        if (henka_system_resources_query(&resources)==HENKA_SUCCESS)
        {
            if (henka_system_resources_working_bytes(&resources,0U,&available))
            {
                if ((uint64_t)bytes>available) {result=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
            }
            else if ((resources.known_fields&HENKA_RESOURCE_PHYSICAL_TOTAL) &&
                (uint64_t)bytes>resources.physical_total_bytes)
            {
                result=HENKA_ERROR_OUT_OF_MEMORY;
                goto cleanup;
            }
        }
    }
    result = henka_authoring_mesh_create(&file_desc, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    result = HENKA_ERROR_INVALID_ARGUMENT;
    if (stable)
    {
        candidate->next_vertex_id = next_ids[0];
        candidate->next_edge_id = next_ids[1];
        candidate->next_face_id = next_ids[2];
        candidate->active_vertices = records[0];
        candidate->active_edges = records[1];
        candidate->active_faces = records[2];
        for (index = 0U; index < records[0]; ++index)
        {
            henka_authoring_vertex* vertex = &candidate->vertices[index];
            vertex->active = true;
            if (!authoring_read_u32(file, &vertex->id) ||
                !authoring_read_vec3(file, &vertex->position) ||
                !authoring_read_vec2(file, &vertex->uv) ||
                !authoring_read_u32(file, &vertex->material_region))
            {
                goto cleanup;
            }
        }
        for (index = 0U; index < records[1]; ++index)
        {
            henka_authoring_edge* edge = &candidate->edges[index];
            uint32_t face_count;
            unsigned char hard;
            unsigned char seam = 0U;
            edge->active = true;
            if (!authoring_read_u32(file, &edge->id) ||
                !authoring_read_u32(file, &edge->vertices[0]) ||
                !authoring_read_u32(file, &edge->vertices[1]) ||
                !authoring_read_u32(file, &edge->faces[0]) ||
                !authoring_read_u32(file, &edge->faces[1]) ||
                !authoring_read_u32(file, &face_count) ||
                !authoring_read_byte(file, &hard) || hard > 1U || face_count > 2U ||
                ((version < HENKA_AUTHORING_MESH_LEGACY_FILE_VERSION_V5) &&
                 face_count == 0U) ||
                (authoring_file_has_edge_seams(version) &&
                 (!authoring_read_byte(file, &seam) || seam > 1U)))
            {
                goto cleanup;
            }
            edge->face_count = face_count;
            edge->hard = hard != 0U;
            edge->seam = seam != 0U;
        }
        for (index = 0U; index < records[2]; ++index)
        {
            henka_authoring_face* face = &candidate->faces[index];
            uint32_t corner_count;
            unsigned char smooth;
            size_t corner;
            size_t corner_bytes;
            size_t uv_bytes;
            face->active = true;
            if (!authoring_read_u32(file, &face->id) ||
                !authoring_read_u32(file, &corner_count) ||
                corner_count < 3U || corner_count > candidate->desc.max_face_corners ||
                corner_count > records[0] ||
                !authoring_read_u32(file, &face->material_region) ||
                !authoring_read_byte(file, &smooth) || smooth > 1U ||
                !henka_checked_size_multiply((size_t)corner_count, sizeof(*face->vertices), &corner_bytes) ||
                !henka_checked_size_multiply((size_t)corner_count, sizeof(*face->uvs), &uv_bytes) ||
                !authoring_stream_has_bytes(file,stream_end,(uint64_t)corner_count*16U))
            {
                goto cleanup;
            }
            face->corner_count = corner_count;
            face->smooth = smooth != 0U;
            face->vertices = henka_malloc(corner_bytes);
            face->edges = henka_malloc(corner_bytes);
            face->uvs = henka_malloc(uv_bytes);
            if (face->vertices == NULL || face->edges == NULL || face->uvs == NULL)
            {
                goto cleanup;
            }
            for (corner = 0U; corner < corner_count; ++corner)
            {
                if (!authoring_read_u32(file, &face->vertices[corner])) goto cleanup;
            }
            for (corner = 0U; corner < corner_count; ++corner)
            {
                if (!authoring_read_vec2(file, &face->uvs[corner])) goto cleanup;
            }
            for (corner = 0U; corner < corner_count; ++corner)
            {
                if (!authoring_read_u32(file, &face->edges[corner])) goto cleanup;
            }
        }
        if (!authoring_mesh_rebuild_maps(candidate) ||
            candidate->active_vertices != records[0] ||
            candidate->active_edges != records[1] ||
            candidate->active_faces != records[2] ||
            !henka_authoring_mesh_validate(candidate))
        {
            goto cleanup;
        }
    }
    else
    {
        candidate->next_vertex_id = records[0] == HENKA_AUTHORING_INVALID_ID
            ? HENKA_AUTHORING_INVALID_ID : records[0] + 1U;
        candidate->next_edge_id = records[1] == HENKA_AUTHORING_INVALID_ID
            ? HENKA_AUTHORING_INVALID_ID : records[1] + 1U;
        candidate->next_face_id = records[2] == HENKA_AUTHORING_INVALID_ID
            ? HENKA_AUTHORING_INVALID_ID : records[2] + 1U;
        for (index = 0U; index < records[0]; ++index)
        {
            unsigned char active;
            henka_authoring_vertex* vertex = &candidate->vertices[index];
            if (!authoring_read_byte(file, &active) || active > 1U) goto cleanup;
            if (active != 0U)
            {
                vertex->id = (henka_authoring_vertex_id)(index + 1U);
                vertex->active = true;
                if (!authoring_read_vec3(file, &vertex->position) ||
                    !authoring_read_vec2(file, &vertex->uv) ||
                    !authoring_read_u32(file, &vertex->material_region)) goto cleanup;
            }
        }
        for (index = 0U; index < records[1]; ++index)
        {
            unsigned char active;
            henka_authoring_edge* edge = &candidate->edges[index];
            uint32_t face_count = 0U;
            if (!authoring_read_byte(file, &active) || active > 1U) goto cleanup;
            if (active != 0U)
            {
                edge->id = (henka_authoring_edge_id)(index + 1U);
                edge->active = true;
                if (!authoring_read_u32(file, &edge->vertices[0]) ||
                    !authoring_read_u32(file, &edge->vertices[1]) ||
                    !authoring_read_u32(file, &edge->faces[0]) ||
                    !authoring_read_u32(file, &edge->faces[1]) ||
                    !authoring_read_u32(file, &face_count) ||
                    !authoring_read_byte(file, &active) || active > 1U || face_count > 2U ||
                    face_count == 0U) goto cleanup;
                edge->face_count = face_count;
                edge->hard = active != 0U;
                edge->seam = false;
            }
        }
        for (index = 0U; index < records[2]; ++index)
        {
            unsigned char active;
            henka_authoring_face* face = &candidate->faces[index];
            uint32_t corner_count;
            size_t corner_bytes;
            size_t uv_bytes;
            size_t corner;
            if (!authoring_read_byte(file, &active) || active > 1U) goto cleanup;
            if (active == 0U) continue;
            face->id = (henka_authoring_face_id)(index + 1U);
            face->active = true;
            if (!authoring_read_u32(file, &corner_count) || corner_count < 3U ||
                corner_count > candidate->desc.max_face_corners || corner_count > records[0] ||
                !authoring_read_u32(file, &face->material_region) ||
                !authoring_read_byte(file, &active) || active > 1U ||
                !henka_checked_size_multiply((size_t)corner_count, sizeof(*face->vertices), &corner_bytes) ||
                !henka_checked_size_multiply((size_t)corner_count, sizeof(*face->uvs), &uv_bytes) ||
                !authoring_stream_has_bytes(file,stream_end,(uint64_t)corner_count*16U)) goto cleanup;
            face->corner_count = corner_count;
            face->smooth = active != 0U;
            face->vertices = henka_malloc(corner_bytes);
            face->edges = henka_malloc(corner_bytes);
            face->uvs = henka_malloc(uv_bytes);
            if (face->vertices == NULL || face->edges == NULL || face->uvs == NULL) goto cleanup;
            for (corner = 0U; corner < corner_count; ++corner)
            {
                if (!authoring_read_u32(file, &face->vertices[corner])) goto cleanup;
            }
            for (corner = 0U; corner < corner_count; ++corner)
            {
                if (!authoring_read_vec2(file, &face->uvs[corner])) goto cleanup;
            }
            for (corner = 0U; corner < corner_count; ++corner)
            {
                if (!authoring_read_u32(file, &face->edges[corner])) goto cleanup;
            }
        }
    }
    if (authoring_file_has_material_bindings(version))
    {
        uint32_t material_slot_count;
        uint32_t region_binding_count;
        uint32_t next_material_slot_id;

        if (!authoring_read_u32(file, &material_slot_count) ||
            !authoring_read_u32(file, &region_binding_count) ||
            !authoring_read_u32(file, &next_material_slot_id) ||
            material_slot_count == 0U ||
            (size_t)material_slot_count > henka_checked_array_maximum(
                sizeof(*candidate->material_slots), UINT32_MAX) ||
            (size_t)region_binding_count > henka_checked_array_maximum(
                sizeof(*candidate->region_material_bindings), UINT32_MAX) ||
            next_material_slot_id != material_slot_count)
        {
            goto cleanup;
        }
        candidate->material_slot_count = 0U;
        /* Never reserve from the declared table count. Each complete
         * validated record earns its own checked storage. */
        for (index = 0U; index < material_slot_count; ++index)
        {
            uint32_t slot_id;
            uint32_t path_length;
            char* asset_path = NULL;
            if (!authoring_read_u32(file, &slot_id) ||
                !authoring_read_u32(file, &path_length) ||
                slot_id != (uint32_t)index ||
                path_length >= HENKA_AUTHORING_MATERIAL_ASSET_PATH_BYTES ||
                (index == 0U && path_length != 0U) ||
                (index != 0U && path_length == 0U))
            {
                goto cleanup;
            }
            if (path_length > 0U)
            {
                asset_path = henka_malloc((size_t)path_length + 1U);
                if (asset_path == NULL)
                {
                    result = HENKA_ERROR_OUT_OF_MEMORY;
                    goto cleanup;
                }
                if (!authoring_read_bytes(file, asset_path, path_length) ||
                    memchr(asset_path, '\0', path_length) != NULL)
                {
                    henka_free(asset_path);
                    goto cleanup;
                }
                asset_path[path_length] = '\0';
                if (!authoring_material_path_valid(asset_path))
                {
                    henka_free(asset_path);
                    goto cleanup;
                }
            }
            if (!authoring_material_reserve(
                    (void**)&candidate->material_slots,
                    &candidate->material_slot_capacity,
                    candidate->material_slot_count,
                    index + 1U,
                    sizeof(*candidate->material_slots)))
            {
                henka_free(asset_path);
                result = HENKA_ERROR_OUT_OF_MEMORY;
                goto cleanup;
            }
            candidate->material_slots[index] =
                (authoring_material_slot_entry){slot_id, asset_path};
            candidate->material_slot_count += 1U;
        }
        candidate->next_material_slot_id = next_material_slot_id;
        for (index = 0U; index < region_binding_count; ++index)
        {
            uint32_t region_id;
            uint32_t slot_id;
            if (!authoring_read_u32(file, &region_id) ||
                !authoring_read_u32(file, &slot_id) ||
                region_id == HENKA_AUTHORING_INVALID_ID ||
                authoring_material_slot_index(candidate, slot_id) == SIZE_MAX ||
                (index > 0U &&
                    candidate->region_material_bindings[index - 1U].region_id >=
                        region_id))
            {
                goto cleanup;
            }
            if (!authoring_material_reserve(
                    (void**)&candidate->region_material_bindings,
                    &candidate->region_material_binding_capacity,
                    candidate->region_material_binding_count,
                    index + 1U,
                    sizeof(*candidate->region_material_bindings)))
            {
                result = HENKA_ERROR_OUT_OF_MEMORY;
                goto cleanup;
            }
            candidate->region_material_bindings[index] =
                (authoring_region_material_binding){region_id, slot_id};
            candidate->region_material_binding_count += 1U;
        }
    }
    if (!authoring_mesh_rebuild_maps(candidate) ||
        (require_eof && fgetc(file) != EOF) || ferror(file) || !henka_authoring_mesh_validate(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    if (mesh)
    {
        candidate->next_vertex_id = authoring_max_watermark(mesh->next_vertex_id, candidate->next_vertex_id);
        candidate->next_edge_id = authoring_max_watermark(mesh->next_edge_id, candidate->next_edge_id);
        candidate->next_face_id = authoring_max_watermark(mesh->next_face_id, candidate->next_face_id);
        if (!henka_authoring_mesh_validate(candidate))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    *new_mesh = candidate;
    candidate = NULL;
    result = HENKA_SUCCESS;

cleanup:
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_load_file(henka_authoring_mesh* mesh, const char* path)
{
    if (!mesh || !path || !path[0]) return HENKA_ERROR_INVALID_ARGUMENT;
    FILE* file = authoring_open_file(path, "rb");
    if (!file) return HENKA_ERROR_ASSET_SOURCE;
    henka_authoring_mesh* candidate = NULL;
    henka_result result = authoring_mesh_read_stream(mesh, file, true, &candidate);
    if (fclose(file) != 0 && result == HENKA_SUCCESS) result = HENKA_ERROR_ASSET_SOURCE;
    if (result == HENKA_SUCCESS) authoring_mesh_swap(mesh, candidate);
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_read_stream_new(FILE* file, bool require_eof, henka_authoring_mesh** out_mesh)
{
    if (!out_mesh || *out_mesh || !file) return HENKA_ERROR_INVALID_ARGUMENT;
    return authoring_mesh_read_stream(NULL,file,require_eof,out_mesh);
}

henka_result henka_authoring_mesh_load_file_new(const char* path, henka_authoring_mesh** out_mesh)
{
    if (!out_mesh || *out_mesh || !path || !path[0]) return HENKA_ERROR_INVALID_ARGUMENT;
    FILE* file = authoring_open_file(path, "rb");
    if (!file) return HENKA_ERROR_ASSET_SOURCE;
    henka_authoring_mesh* candidate = NULL;
    henka_result result = henka_authoring_mesh_read_stream_new(file, true, &candidate);
    if (fclose(file) != 0 && result == HENKA_SUCCESS) result = HENKA_ERROR_ASSET_SOURCE;
    if (result == HENKA_SUCCESS) *out_mesh = candidate;
    else henka_authoring_mesh_destroy(candidate);
    return result;
}

#include "henka_internal.h"
#include "../sprite2d_texture_contract.h"
#include "model_gltf_internal.h"

#include <henka/model.h>
#include <henka/prefab.h>

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <henka/log.h>
#include <henka/memory.h>
#include <henka/time.h>

#include <stb_image.h>

#include "../core/checked.h"
#include "../scene/scene_internal.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

#if defined(_WIN32)
static henka_result henka_assets_read_residency_source(
    const char* path,
    unsigned char** out_bytes,
    size_t* out_byte_count,
    uint64_t* out_source_failed_bytes,
    bool* out_source_size_known)
{
    FILE* file;
    long file_size;
    unsigned char* bytes;

    if (out_bytes != NULL) *out_bytes = NULL;
    if (out_byte_count != NULL) *out_byte_count = 0U;
    if (out_source_failed_bytes != NULL) *out_source_failed_bytes = 0U;
    if (out_source_size_known != NULL) *out_source_size_known = false;
    if (path == NULL || out_bytes == NULL || out_byte_count == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32)
    if (fopen_s(&file, path, "rb") != 0) return HENKA_ERROR_ASSET_SOURCE;
#else
    file = fopen(path, "rb");
#endif
    if (file == NULL) return HENKA_ERROR_ASSET_SOURCE;
    if (fseek(file, 0L, SEEK_END) != 0)
    {
        fclose(file);
        return HENKA_ERROR_ASSET_SOURCE;
    }
    file_size = ftell(file);
    if (file_size <= 0L ||
        (unsigned long long)file_size > (unsigned long long)HENKA_MAX_TEXTURE_ENCODED_BYTES ||
        (unsigned long long)file_size > (unsigned long long)SIZE_MAX)
    {
        if (file_size > 0L && out_source_failed_bytes != NULL)
            *out_source_failed_bytes = (uint64_t)file_size;
        if (out_source_size_known != NULL)
            *out_source_size_known = file_size > 0L;
        fclose(file);
        return HENKA_ERROR_ASSET_SOURCE;
    }
    if (fseek(file, 0L, SEEK_SET) != 0)
    {
        fclose(file);
        return HENKA_ERROR_ASSET_SOURCE;
    }
    bytes = henka_malloc((size_t)file_size);
    if (bytes == NULL)
    {
        fclose(file);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (fread(bytes, 1U, (size_t)file_size, file) != (size_t)file_size || ferror(file))
    {
        henka_free(bytes);
        fclose(file);
        return HENKA_ERROR_ASSET_SOURCE;
    }
    fclose(file);
    *out_bytes = bytes;
    *out_byte_count = (size_t)file_size;
    return HENKA_SUCCESS;
}

static DWORD WINAPI henka_assets_residency_worker_main(void* argument)
{
    henka_asset_manager* manager = (henka_asset_manager*)argument;

    for (;;)
    {
        henka_texture_residency_io_job job;
        henka_texture_residency_io_completion completion;
        unsigned char* bytes = NULL;
        size_t byte_count = 0U;
        uint64_t source_failed_bytes = 0U;
        bool source_size_known = false;

        EnterCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
        while (!manager->texture_residency_worker_stop &&
            !manager->texture_residency_io_job.active)
        {
            SleepConditionVariableCS(
                (CONDITION_VARIABLE*)manager->texture_residency_worker_condition,
                (CRITICAL_SECTION*)manager->texture_residency_worker_lock,
                INFINITE);
        }
        if (manager->texture_residency_worker_stop)
        {
            LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
            break;
        }
        job = manager->texture_residency_io_job;
        manager->texture_residency_io_job.active = false;
        LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);

        completion = (henka_texture_residency_io_completion){0};
        completion.result = henka_assets_read_residency_source(
            job.path,
            &bytes,
            &byte_count,
            &source_failed_bytes,
            &source_size_known);
        henka_free(job.path);
        completion.texture = job.texture;
        completion.bytes = bytes;
        completion.byte_count = byte_count;
        completion.resident_mip_count = job.resident_mip_count;
        completion.content_revision = job.content_revision;
        completion.sequence = job.sequence;
        completion.source_failed_bytes = source_failed_bytes;
        completion.source_size_known = source_size_known;

        EnterCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
        if (manager->texture_residency_worker_stop ||
            completion.sequence <= manager->texture_residency_io_cancel_before)
        {
            if (!manager->texture_residency_worker_stop &&
                manager->texture_residency_cancelled_requests < UINT64_MAX)
                ++manager->texture_residency_cancelled_requests;
            henka_free(completion.bytes);
            completion.bytes = NULL;
        }
        else
        {
            completion.active = true;
            manager->texture_residency_io_completion = completion;
        }
        WakeAllConditionVariable(
            (CONDITION_VARIABLE*)manager->texture_residency_worker_condition);
        LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
    }
    return 0U;
}

static void henka_assets_stop_residency_worker(henka_asset_manager* manager)
{
    if (manager == NULL || manager->texture_residency_worker_handle == NULL)
        return;
    EnterCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
    manager->texture_residency_worker_stop = true;
    if (manager->texture_residency_io_job.active)
    {
        henka_free(manager->texture_residency_io_job.path);
        manager->texture_residency_io_job.path = NULL;
        manager->texture_residency_io_job.active = false;
    }
    WakeAllConditionVariable(
        (CONDITION_VARIABLE*)manager->texture_residency_worker_condition);
    LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
    WaitForSingleObject((HANDLE)manager->texture_residency_worker_handle, INFINITE);
    CloseHandle((HANDLE)manager->texture_residency_worker_handle);
    if (manager->texture_residency_io_completion.active)
        henka_free(manager->texture_residency_io_completion.bytes);
    DeleteCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
    henka_free(manager->texture_residency_worker_lock);
    henka_free(manager->texture_residency_worker_condition);
    manager->texture_residency_worker_handle = NULL;
    manager->texture_residency_worker_lock = NULL;
    manager->texture_residency_worker_condition = NULL;
    manager->texture_residency_io_job = (henka_texture_residency_io_job){0};
    manager->texture_residency_io_completion = (henka_texture_residency_io_completion){0};
    manager->texture_residency_worker_stop = false;
}
#endif

static char* henka_duplicate_string(const char* value)
{
    size_t allocation_size;
    char* copy;
    size_t length;

    if (value == NULL)
    {
        return NULL;
    }

    if (!henka_checked_c_string_length(value, HENKA_MAX_ASSET_PATH_BYTES, &length) ||
        !henka_checked_size_add(length, 1U, &allocation_size))
    {
        return NULL;
    }

    copy = henka_malloc(allocation_size);
    if (copy == NULL)
    {
        return NULL;
    }

    memcpy(copy, value, allocation_size);
    return copy;
}

bool henka_asset_texture_path_is_ktx2(const char* path)
{
    size_t length;

    if (path == NULL)
        return false;
    length = strlen(path);
    return length >= 5U &&
        tolower((unsigned char)path[length - 5U]) == '.' &&
        tolower((unsigned char)path[length - 4U]) == 'k' &&
        tolower((unsigned char)path[length - 3U]) == 't' &&
        tolower((unsigned char)path[length - 2U]) == 'x' &&
        tolower((unsigned char)path[length - 1U]) == '2';
}

static void henka_assets_add_failed_texture_bytes(
    henka_asset_manager* manager,
    uint64_t bytes)
{
    if (manager == NULL)
        return;
    if (UINT64_MAX - manager->texture_failed_bytes < bytes)
        manager->texture_failed_bytes = UINT64_MAX;
    else
        manager->texture_failed_bytes += bytes;
}

static void henka_assets_add_source_failed_texture_bytes(
    henka_asset_manager* manager,
    uint64_t bytes)
{
    if (manager == NULL)
        return;
    if (UINT64_MAX - manager->texture_source_failed_bytes < bytes)
        manager->texture_source_failed_bytes = UINT64_MAX;
    else
        manager->texture_source_failed_bytes += bytes;
}

static bool henka_assets_get_file_size(
    const char* path,
    uint64_t* out_size)
{
    FILE* file;
    long size;

    if (out_size != NULL)
        *out_size = 0U;
    if (path == NULL || out_size == NULL)
        return false;
#if defined(_WIN32)
    if (fopen_s(&file, path, "rb") != 0)
        file = NULL;
#else
    file = fopen(path, "rb");
#endif
    if (file == NULL)
        return false;
    if (fseek(file, 0L, SEEK_END) != 0)
    {
        fclose(file);
        return false;
    }
    size = ftell(file);
    fclose(file);
    if (size < 0L)
        return false;
    *out_size = (uint64_t)size;
    return true;
}

static const char* henka_asset_display_name(const char* path)
{
    const char* cursor;
    const char* last_separator;

    if (path == NULL)
    {
        return "";
    }

    last_separator = path;
    for (cursor = path; *cursor != '\0'; ++cursor)
    {
        if (*cursor == '/' || *cursor == '\\')
        {
            last_separator = cursor + 1;
        }
    }

    return last_separator;
}

static void henka_asset_fold_identity_case(char* path)
{
#if defined(_WIN32)
    char* cursor;

    if (path == NULL)
    {
        return;
    }

    for (cursor = path; *cursor != '\0'; ++cursor)
    {
        if (*cursor >= 'A' && *cursor <= 'Z')
        {
            *cursor = (char)(*cursor - 'A' + 'a');
        }
    }
#else
    (void)path;
#endif
}

char* henka_asset_copy_display_name(const char* path)
{
    return henka_duplicate_string(henka_asset_display_name(path));
}

static henka_result henka_assets_normalize_source_path(
    const char* path,
    char** out_path)
{
    size_t allocation_size;
    size_t copy_index;
    size_t length;
    char* normalized;
    size_t read_index;
    henka_result result;
    size_t segment_length;
    size_t segment_start;
    size_t write_index;

    if (out_path != NULL)
    {
        *out_path = NULL;
    }

    if (path == NULL || out_path == NULL ||
        !henka_checked_c_string_length(
            path,
            HENKA_MAX_ASSET_PATH_BYTES,
            &length) ||
        !henka_checked_size_add(
            length,
            1U,
            &allocation_size))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (length == 0U || path[0] == '/' || path[0] == '\\')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    normalized = henka_malloc(allocation_size);
    if (normalized == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    read_index = 0U;
    write_index = 0U;
    while (read_index < length)
    {
        while (read_index < length &&
            (path[read_index] == '/' ||
                path[read_index] == '\\'))
        {
            read_index += 1U;
        }

        segment_start = read_index;
        while (read_index < length &&
            path[read_index] != '/' &&
            path[read_index] != '\\')
        {
            read_index += 1U;
        }

        segment_length = read_index - segment_start;
        if (segment_length == 0U)
        {
            continue;
        }

        if (segment_length == 1U &&
            path[segment_start] == '.')
        {
            continue;
        }

        if (write_index > 0U)
        {
            normalized[write_index] = '/';
            write_index += 1U;
        }

        for (copy_index = 0U;
            copy_index < segment_length;
            ++copy_index)
        {
            normalized[write_index] =
                path[segment_start + copy_index];
            write_index += 1U;
        }
    }

    if (write_index == 0U)
    {
        henka_free(normalized);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    normalized[write_index] = '\0';
    result = henka_path_resolve_confined(
        "",
        normalized,
        out_path);
    henka_free(normalized);
    return result;
}

henka_result henka_assets_make_canonical_key(
    const char* path,
    char** out_key)
{
    henka_result result;

    result = henka_assets_normalize_source_path(path, out_key);
    if (result == HENKA_SUCCESS)
    {
        henka_asset_fold_identity_case(*out_key);
    }

    return result;
}

static char* henka_asset_create_shader_source_path(
    const char* vertex_key,
    const char* fragment_key)
{
    size_t allocation_size;
    size_t fragment_length;
    char* source_path;
    size_t vertex_length;

    if (!henka_checked_c_string_length(
            vertex_key,
            HENKA_MAX_ASSET_PATH_BYTES,
            &vertex_length) ||
        !henka_checked_c_string_length(
            fragment_key,
            HENKA_MAX_ASSET_PATH_BYTES,
            &fragment_length) ||
        !henka_checked_size_add(
            vertex_length,
            fragment_length,
            &allocation_size) ||
        !henka_checked_size_add(
            allocation_size,
            4U,
            &allocation_size))
    {
        return NULL;
    }

    source_path = henka_malloc(allocation_size);
    if (source_path == NULL)
    {
        return NULL;
    }

    if (snprintf(
            source_path,
            allocation_size,
            "%s + %s",
            vertex_key,
            fragment_key) < 0)
    {
        henka_free(source_path);
        return NULL;
    }

    return source_path;
}

static void henka_asset_set_summary(henka_asset_metadata* metadata, const char* summary, const char* error_summary)
{
    metadata->summary = summary;
    metadata->error_summary = error_summary;
}

static void henka_asset_update_audio_metadata(
    henka_asset_audio_entry* entry)
{
    if (entry == NULL)
    {
        return;
    }
    entry->metadata.type = HENKA_ASSET_TYPE_AUDIO;
    entry->metadata.loaded = entry->clip != NULL || entry->stream != NULL;
    entry->metadata.fallback = false;
    entry->metadata.reload_supported = entry->clip != NULL || entry->stream != NULL;
    if (entry->clip != NULL && entry->stream != NULL)
    {
        henka_asset_set_summary(
            &entry->metadata,
            "Resident and metadata-first streamed supported audio payloads share the canonical asset path.",
            "");
    }
    else if (entry->clip != NULL)
    {
        henka_asset_set_summary(
            &entry->metadata,
            "Resident supported audio loaded from the canonical asset path.",
            "");
    }
    else
    {
        henka_asset_set_summary(
            &entry->metadata,
            "Metadata-first streamed supported audio loaded from the canonical asset path.",
            "");
    }
}

static henka_result henka_assets_make_texture_cache_key(
    const char* path,
    const henka_texture_descriptor* descriptor,
    char** out_key)
{
    henka_texture_descriptor defaults;
    char* base_key;
    henka_texture_descriptor canonical_descriptor;
    henka_result result;
    size_t allocation_size;
    size_t length;
    int written;

    if (out_key != NULL)
    {
        *out_key = NULL;
    }
    if (path == NULL || descriptor == NULL || out_key == NULL ||
        henka_texture_descriptor_validate(descriptor) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_texture_descriptor_normalize(descriptor,&canonical_descriptor)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    defaults = henka_texture_descriptor_default_color();
    base_key = NULL;
    result = henka_assets_make_canonical_key(path, &base_key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (henka_texture_descriptor_equal(&canonical_descriptor, &defaults))
    {
        *out_key = base_key;
        return HENKA_SUCCESS;
    }
    if (!henka_checked_c_string_length(base_key, HENKA_MAX_ASSET_PATH_BYTES, &length) ||
        !henka_checked_size_add(length, 128U, &allocation_size))
    {
        henka_free(base_key);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_key = henka_malloc(allocation_size);
    if (*out_key == NULL)
    {
        henka_free(base_key);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    written = snprintf(
        *out_key,
        allocation_size,
        "%s|cs=%u|min=%u|mag=%u|u=%u|v=%u|mip=%u|flip=%u|use=%u|aniso=%u",
        base_key,
        (unsigned int)canonical_descriptor.color_space,
        (unsigned int)canonical_descriptor.min_filter,
        (unsigned int)canonical_descriptor.mag_filter,
        (unsigned int)canonical_descriptor.wrap_u,
        (unsigned int)canonical_descriptor.wrap_v,
        canonical_descriptor.generate_mipmaps ? 1U : 0U,
        canonical_descriptor.vertical_flip ? 1U : 0U,
        (unsigned int)canonical_descriptor.usage,
        (unsigned int)floorf(canonical_descriptor.anisotropy * 1000.0f + 0.5f));
    henka_free(base_key);
    if (written < 0 || (size_t)written >= allocation_size)
    {
        henka_free(*out_key);
        *out_key = NULL;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

static henka_texture* henka_asset_manager_get_texture_fallback(
    henka_asset_manager* manager,
    henka_texture_usage usage)
{
    switch (usage)
    {
        case HENKA_TEXTURE_USAGE_NORMAL:
            return manager->normal_texture;
        case HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS:
            return manager->metallic_roughness_texture;
        case HENKA_TEXTURE_USAGE_OCCLUSION:
            return manager->occlusion_texture;
        case HENKA_TEXTURE_USAGE_EMISSIVE:
            return manager->emissive_texture;
        case HENKA_TEXTURE_USAGE_COLOR:
        case HENKA_TEXTURE_USAGE_UI:
        case HENKA_TEXTURE_USAGE_GENERIC_DATA:
        default:
            return manager->error_texture;
    }
}

const char* henka_assets_get_type_label(henka_asset_type type)
{
    switch (type)
    {
        case HENKA_ASSET_TYPE_SHADER:
            return "Shader";
        case HENKA_ASSET_TYPE_TEXTURE:
            return "Texture";
        case HENKA_ASSET_TYPE_MESH:
            return "Mesh";
        case HENKA_ASSET_TYPE_MATERIAL:
            return "Material";
        case HENKA_ASSET_TYPE_GLTF_SCENE:
            return "glTF Scene";
        case HENKA_ASSET_TYPE_AUDIO:
            return "Audio";
        case HENKA_ASSET_TYPE_PREFAB:
            return "Prefab";
        case HENKA_ASSET_TYPE_UNKNOWN:
        default:
            return "Unknown";
    }
}

henka_result henka_assets_resolve_path(const char* base_path, const char* asset_path, char** out_path)
{
    return henka_path_resolve_confined(base_path, asset_path, out_path);
}

static henka_result henka_asset_manager_grow_shaders(henka_asset_manager* manager)
{
    size_t allocation_size;
    henka_asset_shader_entry* entries;
    size_t new_capacity;
    size_t required;

    if (manager == NULL ||
        !henka_checked_size_add(manager->shader_count, 1U, &required) ||
        !henka_checked_array_capacity(
            manager->shader_capacity,
            required,
            8U,
            sizeof(*entries), SIZE_MAX,
            &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*entries), &allocation_size))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    entries = henka_realloc(manager->shader_entries, allocation_size);
    if (entries == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    manager->shader_entries = entries;
    manager->shader_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_asset_manager_grow_textures(henka_asset_manager* manager)
{
    size_t allocation_size;
    henka_asset_texture_entry* entries;
    size_t new_capacity;
    size_t required;

    if (manager == NULL ||
        !henka_checked_size_add(manager->texture_count, 1U, &required) ||
        !henka_checked_array_capacity(
            manager->texture_capacity,
            required,
            8U,
            sizeof(*entries), SIZE_MAX,
            &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*entries), &allocation_size))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    entries = henka_realloc(manager->texture_entries, allocation_size);
    if (entries == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    manager->texture_entries = entries;
    manager->texture_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_asset_manager_grow_meshes(henka_asset_manager* manager)
{
    size_t allocation_size;
    henka_asset_mesh_entry* entries;
    size_t new_capacity;
    size_t required;

    if (manager == NULL ||
        !henka_checked_size_add(manager->mesh_count, 1U, &required) ||
        !henka_checked_array_capacity(
            manager->mesh_capacity,
            required,
            8U,
            sizeof(*entries), SIZE_MAX,
            &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*entries), &allocation_size))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    entries = henka_realloc(manager->mesh_entries, allocation_size);
    if (entries == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    manager->mesh_entries = entries;
    manager->mesh_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_asset_manager_grow_audio(henka_asset_manager* manager)
{
    size_t allocation_size;
    henka_asset_audio_entry* entries;
    size_t new_capacity;
    size_t required;

    if (manager == NULL ||
        !henka_checked_size_add(manager->audio_count, 1U, &required) ||
        !henka_checked_array_capacity(
            manager->audio_capacity,
            required,
            8U,
            sizeof(*entries), SIZE_MAX,
            &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*entries), &allocation_size))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    entries = henka_realloc(manager->audio_entries, allocation_size);
    if (entries == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    manager->audio_entries = entries;
    manager->audio_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_asset_manager_grow_materials(henka_asset_manager* manager)
{
    size_t allocation_size;
    size_t new_capacity;
    size_t required;
    henka_material_asset** entries;

    if (manager == NULL ||
        !henka_checked_size_add(manager->material_count, 1U, &required) ||
        !henka_checked_array_capacity(manager->material_capacity, required, 8U,
            sizeof(*entries), SIZE_MAX, &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*entries), &allocation_size))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    entries = henka_realloc(manager->material_entries, allocation_size);
    if (entries == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    manager->material_entries = entries;
    manager->material_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_asset_manager_grow_gltf_scenes(henka_asset_manager* manager)
{
    size_t allocation_size;
    size_t new_capacity;
    size_t required;
    henka_gltf_scene_asset** entries;

    if (manager == NULL ||
        !henka_checked_size_add(manager->gltf_scene_count, 1U, &required) ||
        !henka_checked_array_capacity(manager->gltf_scene_capacity, required, 4U,
            sizeof(*entries), SIZE_MAX, &new_capacity) ||
        !henka_checked_size_multiply(new_capacity, sizeof(*entries), &allocation_size))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    entries = henka_realloc(manager->gltf_scene_entries, allocation_size);
    if (entries == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    manager->gltf_scene_entries = entries;
    manager->gltf_scene_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_asset_manager_grow_prefabs(
    henka_asset_manager* manager)
{
    size_t allocation_size;
    size_t new_capacity;
    size_t required;
    henka_asset_prefab_entry** entries;

    if (manager == NULL ||
        !henka_checked_size_add(manager->prefab_count, 1U, &required) ||
        !henka_checked_array_capacity(
            manager->prefab_capacity,
            required,
            4U,
            sizeof(*entries), SIZE_MAX,
            &new_capacity) ||
        !henka_checked_size_multiply(
            new_capacity, sizeof(*entries), &allocation_size))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    entries = henka_realloc(manager->prefab_entries, allocation_size);
    if (entries == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    manager->prefab_entries = entries;
    manager->prefab_capacity = new_capacity;
    return HENKA_SUCCESS;
}

static const henka_asset_shader_entry*
henka_asset_manager_find_shader_entry_const(
    const henka_asset_manager* manager,
    const char* vertex_key,
    const char* fragment_key,
    const henka_shader_contract_desc* contract)
{
    size_t index;

    if (manager == NULL ||
        vertex_key == NULL ||
        fragment_key == NULL ||
        henka_shader_contract_desc_validate(contract) != HENKA_SUCCESS)
    {
        return NULL;
    }

    for (index = 0U; index < manager->shader_count; ++index)
    {
        if (strcmp(
                manager->shader_entries[index].vertex_key,
                vertex_key) == 0 &&
            strcmp(
                manager->shader_entries[index].fragment_key,
                fragment_key) == 0 &&
            manager->shader_entries[index].contract_type == contract->type &&
            manager->shader_entries[index].contract_version == contract->version)
        {
            return &manager->shader_entries[index];
        }
    }

    return NULL;
}

static henka_asset_shader_entry*
henka_asset_manager_find_shader_entry(
    henka_asset_manager* manager,
    const char* vertex_key,
    const char* fragment_key,
    const henka_shader_contract_desc* contract)
{
    return (henka_asset_shader_entry*)
        henka_asset_manager_find_shader_entry_const(
            manager,
            vertex_key,
            fragment_key,
            contract);
}

static bool henka_assets_resolved_paths_equal(const char* left, const char* right);

/* Distinct spellings of a trusted directory (such as "." and the
 * executable's absolute directory) must not create competing texture
 * owners. Compare actual directory identities, never individual file
 * bytes or filenames; the existing descendant confinement check still
 * runs before project selection. Unknown identities remain distinct. */
static bool henka_assets_same_source_directory(const char* left, const char* right)
{
    if (!left || !right || !left[0] || !right[0]) return false;
    if (henka_assets_resolved_paths_equal(left, right)) return true;
#if defined(_WIN32)
    char* left_directory = NULL;
    char* right_directory = NULL;
    bool same = false;
    /* Append a dot component to handle roots with trailing separators. */
    if (henka_path_resolve(left, ".", &left_directory) == HENKA_SUCCESS &&
        henka_path_resolve(right, ".", &right_directory) == HENKA_SUCCESS)
    {
        HANDLE a = CreateFileA(left_directory, FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        HANDLE b = CreateFileA(right_directory, FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        BY_HANDLE_FILE_INFORMATION ai = {0}, bi = {0};
        same = a != INVALID_HANDLE_VALUE && b != INVALID_HANDLE_VALUE &&
            GetFileInformationByHandle(a, &ai) && GetFileInformationByHandle(b, &bi) &&
            (ai.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0U &&
            (bi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0U &&
            (ai.nFileIndexHigh != 0U || ai.nFileIndexLow != 0U) &&
            ai.dwVolumeSerialNumber == bi.dwVolumeSerialNumber &&
            ai.nFileIndexHigh == bi.nFileIndexHigh && ai.nFileIndexLow == bi.nFileIndexLow;
        if (a != INVALID_HANDLE_VALUE) (void)CloseHandle(a);
        if (b != INVALID_HANDLE_VALUE) (void)CloseHandle(b);
    }
    henka_free(left_directory);
    henka_free(right_directory);
    return same;
#else
    struct stat a, b;
    return stat(left, &a) == 0 && stat(right, &b) == 0 &&
        S_ISDIR(a.st_mode) && S_ISDIR(b.st_mode) &&
        a.st_ino != 0U && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
#endif
}

/* NULL denotes the original engine asset namespace. */
static bool henka_assets_texture_roots_equal(const char* left, const char* right)
{
    return left == right || henka_assets_same_source_directory(left, right);
}

static const henka_asset_texture_entry*
henka_asset_manager_find_texture_entry_in_root_const(
    const henka_asset_manager* manager,
    const char* key, const char* root)
{
    size_t index;

    if (manager == NULL || key == NULL)
    {
        return NULL;
    }

    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (strcmp(manager->texture_entries[index].key, key) == 0 &&
            henka_assets_texture_roots_equal(manager->texture_entries[index].source_root, root))
        {
            return &manager->texture_entries[index];
        }
    }

    return NULL;
}

static const henka_asset_texture_entry*
henka_asset_manager_find_texture_entry_const(const henka_asset_manager* manager, const char* key)
{
    return henka_asset_manager_find_texture_entry_in_root_const(manager, key, NULL);
}

static henka_asset_texture_entry*
henka_asset_manager_find_texture_entry(
    henka_asset_manager* manager,
    const char* key)
{
    return (henka_asset_texture_entry*)
        henka_asset_manager_find_texture_entry_const(manager, key);
}

static const henka_asset_mesh_entry*
henka_asset_manager_find_mesh_entry_const(
    const henka_asset_manager* manager,
    const char* key)
{
    size_t index;

    if (manager == NULL || key == NULL)
    {
        return NULL;
    }

    for (index = 0U; index < manager->mesh_count; ++index)
    {
        if (strcmp(manager->mesh_entries[index].key, key) == 0)
        {
            return &manager->mesh_entries[index];
        }
    }

    return NULL;
}

static henka_asset_mesh_entry*
henka_asset_manager_find_mesh_entry(
    henka_asset_manager* manager,
    const char* key)
{
    return (henka_asset_mesh_entry*)
        henka_asset_manager_find_mesh_entry_const(manager, key);
}

static const henka_asset_audio_entry*
henka_asset_manager_find_audio_entry_const(
    const henka_asset_manager* manager,
    const char* key)
{
    size_t index;

    if (manager == NULL || key == NULL)
    {
        return NULL;
    }

    for (index = 0U; index < manager->audio_count; ++index)
    {
        if (strcmp(manager->audio_entries[index].key, key) == 0)
        {
            return &manager->audio_entries[index];
        }
    }

    return NULL;
}

static henka_asset_audio_entry*
henka_asset_manager_find_audio_entry(
    henka_asset_manager* manager,
    const char* key)
{
    return (henka_asset_audio_entry*)
        henka_asset_manager_find_audio_entry_const(manager, key);
}

static const henka_material_asset* henka_asset_manager_find_material_entry_const(
    const henka_asset_manager* manager,
    const char* key)
{
    size_t index;
    if (manager == NULL || key == NULL) return NULL;
    for (index = 0U; index < manager->material_count; ++index)
    {
        if (strcmp(manager->material_entries[index]->key, key) == 0)
            return manager->material_entries[index];
    }
    return NULL;
}

static henka_material_asset* henka_asset_manager_find_material_entry(
    henka_asset_manager* manager,
    const char* key)
{
    return (henka_material_asset*)henka_asset_manager_find_material_entry_const(
        manager,
        key);
}

static bool henka_asset_manager_owns_shader_pointer(
    const henka_asset_manager* manager,
    const henka_shader* shader)
{
    size_t index;

    if (shader == NULL) return true;
    if (manager == NULL) return false;
    for (index = 0U; index < manager->shader_count; ++index)
    {
        if (manager->shader_entries[index].shader == shader) return true;
    }
    return false;
}

static bool henka_asset_manager_owns_texture_pointer(
    const henka_asset_manager* manager,
    const henka_texture* texture)
{
    size_t index;

    if (texture == NULL) return true;
    if (manager == NULL) return false;
    if (texture == manager->white_texture || texture == manager->error_texture ||
        texture == manager->normal_texture ||
        texture == manager->metallic_roughness_texture ||
        texture == manager->occlusion_texture || texture == manager->emissive_texture)
    {
        return true;
    }
    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (manager->texture_entries[index].texture == texture) return true;
    }
    return false;
}

static bool henka_asset_manager_owns_material_dependencies(
    const henka_asset_manager* manager,
    const henka_material* material)
{
    uint32_t layer_index;

    if (manager == NULL || material == NULL ||
        !henka_asset_manager_owns_shader_pointer(manager, material->shader) ||
        !henka_asset_manager_owns_texture_pointer(manager, material->base_color_texture) ||
        !henka_asset_manager_owns_texture_pointer(manager, material->normal_texture) ||
        !henka_asset_manager_owns_texture_pointer(manager, material->metallic_roughness_texture) ||
        !henka_asset_manager_owns_texture_pointer(manager, material->occlusion_texture) ||
        !henka_asset_manager_owns_texture_pointer(manager, material->emissive_texture) ||
        !henka_asset_manager_owns_texture_pointer(manager, material->transmission_texture) ||
        !henka_asset_manager_owns_texture_pointer(manager, material->thickness_texture))
    {
        return false;
    }
    for (layer_index = 0U; layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer_index)
    {
        const henka_material_layer* layer = &material->terrain_layers[layer_index];
        if (!henka_asset_manager_owns_texture_pointer(manager, layer->base_color_texture) ||
            !henka_asset_manager_owns_texture_pointer(manager, layer->normal_texture) ||
            !henka_asset_manager_owns_texture_pointer(manager, layer->metallic_roughness_texture))
        {
            return false;
        }
    }
    return true;
}

static henka_gltf_scene_asset* henka_asset_manager_find_gltf_scene_entry(
    henka_asset_manager* manager,
    const char* key)
{
    size_t index;
    if (manager == NULL || key == NULL) return NULL;
    for (index = 0U; index < manager->gltf_scene_count; ++index)
    {
        if (strcmp(manager->gltf_scene_entries[index]->key, key) == 0)
            return manager->gltf_scene_entries[index];
    }
    return NULL;
}

static henka_asset_prefab_entry*
henka_asset_manager_find_prefab_entry(
    henka_asset_manager* manager,
    const char* key)
{
    size_t index;

    if (manager == NULL || key == NULL)
    {
        return NULL;
    }

    for (index = 0U; index < manager->prefab_count; ++index)
    {
        if (strcmp(manager->prefab_entries[index]->key, key) == 0)
        {
            return manager->prefab_entries[index];
        }
    }

    return NULL;
}

static const henka_asset_prefab_entry*
henka_asset_manager_find_prefab_entry_const(
    const henka_asset_manager* manager,
    const char* key)
{
    return henka_asset_manager_find_prefab_entry(
        (henka_asset_manager*)manager, key);
}

static void henka_assets_destroy_gltf_scene_payload(henka_gltf_scene_asset* asset)
{
    size_t index;
    if (asset == NULL) return;
    if (asset->primitive_meshes != NULL)
        for (index = 0U; index < asset->data.primitive_count; ++index)
            if (asset->primitive_meshes[index] != NULL)
                henka_mesh_destroy_owned(asset->primitive_meshes[index]);
    henka_free(asset->primitive_meshes);
    asset->primitive_meshes = NULL;
    for (index = 0U; index < asset->retired_primitive_mesh_count; ++index)
    {
        if (asset->retired_primitive_meshes[index] != NULL)
            henka_mesh_destroy_owned(asset->retired_primitive_meshes[index]);
        asset->retired_primitive_meshes[index] = NULL;
    }
    henka_free(asset->retired_primitive_meshes);
    asset->retired_primitive_meshes = NULL;
    asset->retired_primitive_mesh_count = 0U;
    asset->retired_primitive_mesh_capacity = 0U;
    henka_model_scene_data_destroy(&asset->data);
    if (asset->material_assets != NULL)
        for (index = 0U; index < asset->material_slot_count; ++index)
            henka_free(asset->material_assets[index]);
    henka_free(asset->materials);
    henka_free(asset->material_assets);
    henka_free(asset->material_ready);
    asset->materials = NULL;
    asset->material_assets = NULL;
    asset->material_ready = NULL;
    asset->material_slot_count = 0U;
}

/* Mesh cache lookups use entries so fallback metadata remains path-specific. */

/* Failed asset retries replace entries only after a successful new load. */

static bool henka_asset_mesh_load_failure_uses_fallback(henka_result result)
{
    switch (result)
    {
        case HENKA_ERROR_PLATFORM:
        case HENKA_ERROR_UNKNOWN:
        case HENKA_ERROR_ASSET_SOURCE:
        case HENKA_ERROR_LIMIT:
            return true;
        default:
            return false;
    }
}

static henka_result henka_asset_manager_create_fallback_textures(
    henka_asset_manager* manager)
{
    static const unsigned char white_pixels[] =
    {
        255U, 255U, 255U, 255U
    };
    static const unsigned char error_pixels[] =
    {
        255U, 0U, 255U, 255U, 0U, 0U, 0U, 255U,
        0U, 0U, 0U, 255U, 255U, 0U, 255U, 255U
    };
    static const unsigned char normal_pixels[] = {128U, 128U, 255U, 255U};
    static const unsigned char metallic_roughness_pixels[] = {0U, 128U, 0U, 255U};
    static const unsigned char occlusion_pixels[] = {255U, 255U, 255U, 255U};
    static const unsigned char emissive_pixels[] = {0U, 0U, 0U, 255U};
    henka_texture_descriptor descriptor;
    henka_result result;

    result = henka_texture_create_from_rgba8(
        manager->engine,
        1,
        1,
        white_pixels,
        &manager->white_texture);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    manager->white_texture->asset_manager_owned = true;

    result = henka_texture_create_from_rgba8(
        manager->engine,
        2,
        2,
        error_pixels,
        &manager->error_texture);
    if (result != HENKA_SUCCESS)
    {
        henka_texture_destroy_owned(manager->white_texture);
        manager->white_texture = NULL;
        return result;
    }
    manager->error_texture->asset_manager_owned = true;

    descriptor = henka_texture_descriptor_default_normal();
    result = henka_texture_create_from_rgba8_with_descriptor(
        manager->engine, 1, 1, normal_pixels, &descriptor, &manager->normal_texture);
    if (result != HENKA_SUCCESS)
    {
        henka_texture_destroy_owned(manager->error_texture);
        henka_texture_destroy_owned(manager->white_texture);
        manager->error_texture = NULL;
        manager->white_texture = NULL;
        return result;
    }
    manager->normal_texture->asset_manager_owned = true;

    descriptor = henka_texture_descriptor_default_data();
    descriptor.usage = HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS;
    result = henka_texture_create_from_rgba8_with_descriptor(
        manager->engine, 1, 1, metallic_roughness_pixels, &descriptor, &manager->metallic_roughness_texture);
    if (result != HENKA_SUCCESS)
    {
        henka_texture_destroy_owned(manager->normal_texture);
        henka_texture_destroy_owned(manager->error_texture);
        henka_texture_destroy_owned(manager->white_texture);
        manager->normal_texture = NULL;
        manager->error_texture = NULL;
        manager->white_texture = NULL;
        return result;
    }
    manager->metallic_roughness_texture->asset_manager_owned = true;

    descriptor.usage = HENKA_TEXTURE_USAGE_OCCLUSION;
    result = henka_texture_create_from_rgba8_with_descriptor(
        manager->engine, 1, 1, occlusion_pixels, &descriptor, &manager->occlusion_texture);
    if (result != HENKA_SUCCESS)
    {
        henka_texture_destroy_owned(manager->metallic_roughness_texture);
        henka_texture_destroy_owned(manager->normal_texture);
        henka_texture_destroy_owned(manager->error_texture);
        henka_texture_destroy_owned(manager->white_texture);
        manager->metallic_roughness_texture = NULL;
        manager->normal_texture = NULL;
        manager->error_texture = NULL;
        manager->white_texture = NULL;
        return result;
    }
    manager->occlusion_texture->asset_manager_owned = true;

    descriptor = henka_texture_descriptor_default_color();
    descriptor.usage = HENKA_TEXTURE_USAGE_EMISSIVE;
    result = henka_texture_create_from_rgba8_with_descriptor(
        manager->engine, 1, 1, emissive_pixels, &descriptor, &manager->emissive_texture);
    if (result != HENKA_SUCCESS)
    {
        henka_texture_destroy_owned(manager->occlusion_texture);
        henka_texture_destroy_owned(manager->metallic_roughness_texture);
        henka_texture_destroy_owned(manager->normal_texture);
        henka_texture_destroy_owned(manager->error_texture);
        henka_texture_destroy_owned(manager->white_texture);
        manager->occlusion_texture = NULL;
        manager->metallic_roughness_texture = NULL;
        manager->normal_texture = NULL;
        manager->error_texture = NULL;
        manager->white_texture = NULL;
        return result;
    }
    manager->emissive_texture->asset_manager_owned = true;

    return HENKA_SUCCESS;
}

static henka_result henka_asset_manager_create_fallback_mesh(
    henka_asset_manager* manager)
{
    henka_result result;

    result = henka_mesh_create_cube(
        manager->engine,
        &manager->fallback_mesh);
    if (result == HENKA_SUCCESS)
    {
        manager->fallback_mesh->asset_manager_owned = true;
    }

    return result;
}

henka_result henka_asset_manager_create(
    struct henka_engine* engine,
    struct henka_asset_manager** out_manager)
{
    henka_asset_manager* manager;
    henka_result result;

    if (out_manager != NULL)
    {
        *out_manager = NULL;
    }

    if (engine == NULL || out_manager == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    manager = henka_calloc(1U, sizeof(*manager));
    if (manager == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    manager->engine = engine;

    result = henka_asset_manager_create_fallback_textures(manager);
    if (result != HENKA_SUCCESS)
    {
        henka_free(manager);
        return result;
    }

    result = henka_asset_manager_create_fallback_mesh(manager);
    if (result != HENKA_SUCCESS)
    {
        henka_texture_destroy_owned(manager->emissive_texture);
        henka_texture_destroy_owned(manager->occlusion_texture);
        henka_texture_destroy_owned(manager->metallic_roughness_texture);
        henka_texture_destroy_owned(manager->normal_texture);
        henka_texture_destroy_owned(manager->error_texture);
        henka_texture_destroy_owned(manager->white_texture);
        henka_free(manager);
        return result;
    }

    *out_manager = manager;
    return HENKA_SUCCESS;
}

void henka_asset_manager_destroy(
    struct henka_asset_manager* manager)
{
    size_t index;

    if (manager == NULL)
    {
        return;
    }

#if defined(_WIN32)
    henka_assets_stop_residency_worker(manager);
#endif
    (void)henka_assets_end_texture_residency_frame(manager);
    (void)henka_assets_cancel_texture_residency_requests(manager, NULL);

    for (index = 0U; index < manager->shader_count; ++index)
    {
        henka_shader_destroy_owned(
            manager->shader_entries[index].shader);
        henka_free(manager->shader_entries[index].vertex_key);
        henka_free(manager->shader_entries[index].fragment_key);
        henka_free(manager->shader_entries[index].source_path);
        henka_free(manager->shader_entries[index].display_name);
    }

    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (manager->texture_entries[index].owns_texture)
        {
            henka_texture_destroy_owned(
                manager->texture_entries[index].texture);
        }
        henka_free(manager->texture_entries[index].runtime_recipe);
        henka_free(manager->texture_entries[index].key);
        henka_free(manager->texture_entries[index].source_path);
        henka_free(manager->texture_entries[index].source_root);
        henka_free(manager->texture_entries[index].display_name);
    }

    for (index = 0U; index < manager->mesh_count; ++index)
    {
        if (manager->mesh_entries[index].owns_mesh)
        {
            henka_mesh_destroy_owned(
                manager->mesh_entries[index].mesh);
        }
        henka_free(manager->mesh_entries[index].key);
        henka_free(manager->mesh_entries[index].source_path);
        henka_free(manager->mesh_entries[index].display_name);
    }

    for (index = 0U; index < manager->audio_count; ++index)
    {
        henka_audio_stream_destroy(manager->audio_entries[index].stream);
        henka_audio_clip_destroy(manager->audio_entries[index].clip);
        henka_free(manager->audio_entries[index].key);
        henka_free(manager->audio_entries[index].source_path);
        henka_free(manager->audio_entries[index].display_name);
    }

    /* Prefab entries borrow manager-owned mesh/material dependencies. Destroy
     * the snapshots before those authorities so no borrowed pointer can be
     * observed after its owner has gone away. */
    for (index = 0U; index < manager->prefab_count; ++index)
    {
        henka_prefab_destroy(manager->prefab_entries[index]->prefab);
        henka_free(manager->prefab_entries[index]->key);
        henka_free(manager->prefab_entries[index]->source_path);
        henka_free(manager->prefab_entries[index]->display_name);
        henka_free(manager->prefab_entries[index]);
    }

    for (index = 0U; index < manager->material_count; ++index)
    {
        henka_free(manager->material_entries[index]->key);
        henka_free(manager->material_entries[index]->source_path);
        henka_free(manager->material_entries[index]->resolved_path);
        henka_free(manager->material_entries[index]->source_root);
        henka_free(manager->material_entries[index]->display_name);
        henka_free(manager->material_entries[index]->owned_runtime_name);
        henka_free(manager->material_entries[index]);
    }

    for (index = 0U; index < manager->gltf_scene_count; ++index)
    {
        henka_assets_destroy_gltf_scene_payload(manager->gltf_scene_entries[index]);
        henka_free(manager->gltf_scene_entries[index]->key);
        henka_free(manager->gltf_scene_entries[index]->source_path);
        henka_free(manager->gltf_scene_entries[index]->display_name);
        henka_free(manager->gltf_scene_entries[index]);
    }

    henka_free(manager->shader_entries);
    henka_free(manager->texture_entries);
    henka_free(manager->mesh_entries);
    henka_free(manager->audio_entries);
    henka_free(manager->material_entries);
    henka_free(manager->gltf_scene_entries);
    henka_free(manager->prefab_entries);
    henka_mesh_destroy_owned(manager->fallback_mesh);
    henka_texture_destroy_owned(manager->white_texture);
    henka_texture_destroy_owned(manager->error_texture);
    henka_texture_destroy_owned(manager->normal_texture);
    henka_texture_destroy_owned(manager->metallic_roughness_texture);
    henka_texture_destroy_owned(manager->occlusion_texture);
    henka_texture_destroy_owned(manager->emissive_texture);
    henka_free(manager);
}

henka_result henka_assets_load_shader(
    henka_asset_manager* manager,
    const char* vertex_path,
    const char* fragment_path,
    henka_shader** out_shader)
{
    henka_shader_contract_desc contract =
        henka_shader_contract_desc_default(HENKA_SHADER_CONTRACT_MATERIAL);

    return henka_assets_load_shader_with_contract(
        manager,
        vertex_path,
        fragment_path,
        &contract,
        out_shader);
}

henka_result henka_assets_load_shader_with_contract(
    henka_asset_manager* manager,
    const char* vertex_path,
    const char* fragment_path,
    const henka_shader_contract_desc* contract,
    henka_shader** out_shader)
{
    char* display_name;
    char* fragment_key;
    char* fragment_source_path;
    char* resolved_fragment_path;
    char* resolved_vertex_path;
    char* source_path;
    henka_asset_shader_entry* existing_entry;
    henka_shader* shader;
    henka_result result;
    char* vertex_key;
    char* vertex_source_path;

    if (manager == NULL ||
        vertex_path == NULL ||
        fragment_path == NULL ||
        henka_shader_contract_desc_validate(contract) != HENKA_SUCCESS ||
        out_shader == NULL || *out_shader != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    vertex_key = NULL;
    fragment_key = NULL;
    vertex_source_path = NULL;
    fragment_source_path = NULL;
    result = henka_assets_make_canonical_key(
        vertex_path,
        &vertex_key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_assets_normalize_source_path(
        vertex_path,
        &vertex_source_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(fragment_key);
        henka_free(vertex_key);
        return result;
    }

    result = henka_assets_normalize_source_path(
        fragment_path,
        &fragment_source_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(vertex_source_path);
        henka_free(fragment_key);
        henka_free(vertex_key);
        return result;
    }

    result = henka_assets_make_canonical_key(
        fragment_path,
        &fragment_key);
    if (result != HENKA_SUCCESS)
    {
        henka_free(fragment_source_path);
        henka_free(vertex_source_path);
        henka_free(vertex_key);
        return result;
    }

    existing_entry = henka_asset_manager_find_shader_entry(
        manager,
        vertex_key,
        fragment_key,
        contract);
    if (existing_entry != NULL)
    {
        *out_shader = existing_entry->shader;
        henka_free(fragment_source_path);
        henka_free(vertex_source_path);
        henka_free(fragment_key);
        henka_free(vertex_key);
        return HENKA_SUCCESS;
    }

    display_name = henka_asset_copy_display_name(vertex_source_path);
    source_path = henka_asset_create_shader_source_path(
        vertex_source_path,
        fragment_source_path);
    if (display_name == NULL || source_path == NULL)
    {
        henka_free(source_path);
        henka_free(display_name);
        henka_free(fragment_source_path);
        henka_free(vertex_source_path);
        henka_free(fragment_key);
        henka_free(vertex_key);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    resolved_vertex_path = NULL;
    resolved_fragment_path = NULL;
    result = henka_assets_resolve_path(
        henka_engine_get_asset_base_path(manager->engine),
        vertex_source_path,
        &resolved_vertex_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(source_path);
        henka_free(display_name);
        henka_free(fragment_source_path);
        henka_free(vertex_source_path);
        henka_free(fragment_key);
        henka_free(vertex_key);
        return result;
    }

    result = henka_assets_resolve_path(
        henka_engine_get_asset_base_path(manager->engine),
        fragment_source_path,
        &resolved_fragment_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(resolved_vertex_path);
        henka_free(source_path);
        henka_free(display_name);
        henka_free(fragment_source_path);
        henka_free(vertex_source_path);
        henka_free(fragment_key);
        henka_free(vertex_key);
        return result;
    }

    shader = NULL;
    result = henka_shader_create_from_files_with_contract(
        manager->engine,
        resolved_vertex_path,
        resolved_fragment_path,
        contract,
        &shader);
    henka_free(resolved_vertex_path);
    henka_free(resolved_fragment_path);
    henka_free(fragment_source_path);
    henka_free(vertex_source_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(source_path);
        henka_free(display_name);
        henka_free(fragment_key);
        henka_free(vertex_key);
        return result;
    }

    if (manager->shader_count == manager->shader_capacity)
    {
        result = henka_asset_manager_grow_shaders(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_shader_destroy(shader);
            henka_free(source_path);
            henka_free(display_name);
            henka_free(fragment_key);
            henka_free(vertex_key);
            return result;
        }
    }

    shader->asset_manager_owned = true;
    manager->shader_entries[manager->shader_count].vertex_key =
        vertex_key;
    manager->shader_entries[manager->shader_count].fragment_key =
        fragment_key;
    manager->shader_entries[manager->shader_count].source_path =
        source_path;
    manager->shader_entries[manager->shader_count].display_name =
        display_name;
    manager->shader_entries[manager->shader_count].shader = shader;
    manager->shader_entries[manager->shader_count].contract_type = contract->type;
    manager->shader_entries[manager->shader_count].contract_version = contract->version;
    manager->shader_entries[manager->shader_count].metadata.type =
        HENKA_ASSET_TYPE_SHADER;
    manager->shader_entries[manager->shader_count].metadata.source_path =
        source_path;
    manager->shader_entries[manager->shader_count].metadata.display_name =
        display_name;
    manager->shader_entries[manager->shader_count].metadata.loaded = true;
    manager->shader_entries[manager->shader_count].metadata.fallback = false;
    manager->shader_entries[manager->shader_count].metadata.reload_supported =
        false;
    henka_asset_set_summary(
        &manager->shader_entries[manager->shader_count].metadata,
        "Shader loaded from canonical vertex and fragment sources.",
        "");
    manager->shader_count += 1U;
    *out_shader = shader;
    return HENKA_SUCCESS;
}

henka_result henka_assets_load_texture(
    henka_asset_manager* manager,
    const char* path,
    henka_texture** out_texture)
{
    henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();
    return henka_assets_load_texture_with_descriptor(manager, path, &descriptor, out_texture);
}

henka_result henka_assets_load_audio_clip(
    henka_asset_manager* manager,
    const char* path,
    henka_audio_clip** out_clip)
{
    henka_asset_audio_entry* existing_entry;
    char* display_name;
    char* key;
    char* source_path;
    henka_audio_clip* clip;
    henka_result result;

    if (manager == NULL || manager->engine == NULL || path == NULL ||
        out_clip == NULL || *out_clip != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    source_path = NULL;
    result = henka_assets_normalize_source_path(path, &source_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        return result;
    }

    existing_entry = henka_asset_manager_find_audio_entry(manager, key);
    if (existing_entry != NULL && existing_entry->clip != NULL)
    {
        *out_clip = existing_entry->clip;
        henka_free(source_path);
        henka_free(key);
        return HENKA_SUCCESS;
    }

    clip = NULL;
    result = henka_audio_clip_load_file(
        henka_engine_get_asset_base_path(manager->engine),
        source_path,
        &clip);
    if (result != HENKA_SUCCESS)
    {
        henka_free(source_path);
        henka_free(key);
        return result;
    }

    if (existing_entry != NULL)
    {
        existing_entry->clip = clip;
        henka_asset_update_audio_metadata(existing_entry);
        henka_free(source_path);
        henka_free(key);
        *out_clip = clip;
        return HENKA_SUCCESS;
    }

    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_audio_clip_destroy(clip);
        henka_free(source_path);
        henka_free(key);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    if (manager->audio_count == manager->audio_capacity)
    {
        result = henka_asset_manager_grow_audio(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_audio_clip_destroy(clip);
            henka_free(display_name);
            henka_free(source_path);
            henka_free(key);
            return result;
        }
    }

    manager->audio_entries[manager->audio_count].key = key;
    manager->audio_entries[manager->audio_count].source_path = source_path;
    manager->audio_entries[manager->audio_count].display_name = display_name;
    manager->audio_entries[manager->audio_count].clip = clip;
    manager->audio_entries[manager->audio_count].stream = NULL;
    manager->audio_entries[manager->audio_count].metadata.source_path = source_path;
    manager->audio_entries[manager->audio_count].metadata.display_name = display_name;
    henka_asset_update_audio_metadata(
        &manager->audio_entries[manager->audio_count]);
    manager->audio_count += 1U;
    *out_clip = clip;
    return HENKA_SUCCESS;
}

henka_result henka_assets_load_audio_stream(
    henka_asset_manager* manager,
    const char* path,
    henka_audio_stream** out_stream)
{
    henka_asset_audio_entry* existing_entry;
    char* display_name;
    char* key;
    char* source_path;
    henka_audio_stream* stream;
    henka_result result;

    if (manager == NULL || manager->engine == NULL || path == NULL ||
        out_stream == NULL || *out_stream != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    source_path = NULL;
    result = henka_assets_normalize_source_path(path, &source_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        return result;
    }

    existing_entry = henka_asset_manager_find_audio_entry(manager, key);
    if (existing_entry != NULL && existing_entry->stream != NULL)
    {
        *out_stream = existing_entry->stream;
        henka_free(source_path);
        henka_free(key);
        return HENKA_SUCCESS;
    }

    stream = NULL;
    result = henka_audio_stream_load_file(
        henka_engine_get_asset_base_path(manager->engine),
        source_path,
        &stream);
    if (result != HENKA_SUCCESS)
    {
        henka_free(source_path);
        henka_free(key);
        return result;
    }

    if (existing_entry != NULL)
    {
        existing_entry->stream = stream;
        henka_asset_update_audio_metadata(existing_entry);
        henka_free(source_path);
        henka_free(key);
        *out_stream = stream;
        return HENKA_SUCCESS;
    }

    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_audio_stream_destroy(stream);
        henka_free(source_path);
        henka_free(key);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    if (manager->audio_count == manager->audio_capacity)
    {
        result = henka_asset_manager_grow_audio(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_audio_stream_destroy(stream);
            henka_free(display_name);
            henka_free(source_path);
            henka_free(key);
            return result;
        }
    }

    manager->audio_entries[manager->audio_count].key = key;
    manager->audio_entries[manager->audio_count].source_path = source_path;
    manager->audio_entries[manager->audio_count].display_name = display_name;
    manager->audio_entries[manager->audio_count].clip = NULL;
    manager->audio_entries[manager->audio_count].stream = stream;
    manager->audio_entries[manager->audio_count].metadata.source_path = source_path;
    manager->audio_entries[manager->audio_count].metadata.display_name = display_name;
    henka_asset_update_audio_metadata(
        &manager->audio_entries[manager->audio_count]);
    manager->audio_count += 1U;
    *out_stream = stream;
    return HENKA_SUCCESS;
}

henka_result henka_assets_reload_audio_clip(
    henka_asset_manager* manager,
    const char* path,
    henka_audio_clip** out_clip)
{
    char* key = NULL;
    henka_asset_audio_entry* entry;
    henka_result result;

    if (out_clip != NULL)
    {
        *out_clip = NULL;
    }
    if (manager == NULL || manager->engine == NULL || path == NULL ||
        out_clip == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    entry = henka_asset_manager_find_audio_entry(manager, key);
    henka_free(key);
    if (entry == NULL || entry->clip == NULL || entry->source_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_audio_clip_reload_file(
        entry->clip,
        henka_engine_get_asset_base_path(manager->engine),
        entry->source_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    entry->metadata.loaded = true;
    entry->metadata.fallback = false;
    entry->metadata.reload_supported = true;
    henka_asset_set_summary(
        &entry->metadata,
        "Resident supported-format audio reloaded transactionally through the canonical asset path.",
        "");
    *out_clip = entry->clip;
    return HENKA_SUCCESS;
}

henka_result henka_assets_reload_audio_stream(
    henka_asset_manager* manager,
    const char* path,
    henka_audio_stream** out_stream)
{
    char* key = NULL;
    henka_asset_audio_entry* entry;
    henka_result result;

    if (out_stream != NULL)
    {
        *out_stream = NULL;
    }
    if (manager == NULL || manager->engine == NULL || path == NULL ||
        out_stream == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    entry = henka_asset_manager_find_audio_entry(manager, key);
    henka_free(key);
    if (entry == NULL || entry->stream == NULL || entry->source_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_audio_stream_reload_file(
        entry->stream,
        henka_engine_get_asset_base_path(manager->engine),
        entry->source_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    henka_asset_update_audio_metadata(entry);
    *out_stream = entry->stream;
    return HENKA_SUCCESS;
}

static henka_result henka_assets_resolve_texture_source(
    henka_asset_manager* manager, const char* root, const char* source_path, char** out_path)
{
    return root == NULL
        ? henka_assets_resolve_path(henka_engine_get_asset_base_path(manager->engine), source_path, out_path)
        : henka_path_resolve_confined_file(root, source_path, true, out_path);
}

static henka_result henka_assets_build_texture_candidate(
    henka_asset_manager* manager,
    const char* root,
    const char* source_path,
    const henka_texture_descriptor* descriptor,
    henka_texture** out_texture)
{
    char* resolved_path = NULL;
    henka_result result;

    if (manager == NULL || source_path == NULL || descriptor == NULL ||
        out_texture == NULL || *out_texture != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_assets_resolve_texture_source(
        manager, root,
        source_path,
        &resolved_path);
    if (result != HENKA_SUCCESS)
        return result;

    result = henka_texture_create_from_file_with_descriptor(
        manager->engine,
        resolved_path,
        descriptor,
        out_texture);
    henka_free(resolved_path);
    return result;
}

henka_result henka_assets_reload_texture_in_root(
    henka_asset_manager* manager,
    const char* root,
    const char* path,
    const henka_texture_descriptor* descriptor,
    henka_texture** out_texture)
{
    henka_asset_texture_entry* entry;
    henka_texture_descriptor canonical_descriptor;
    henka_texture_info replacement_info;
    henka_texture* replacement = NULL;
    char* key = NULL;
    uint64_t resident_without_old;
    henka_result result;

    if (out_texture != NULL)
        *out_texture = NULL;
    if (manager == NULL || path == NULL || descriptor == NULL ||
        out_texture == NULL ||
        henka_texture_descriptor_validate(descriptor) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_texture_descriptor_normalize(descriptor,&canonical_descriptor)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_make_texture_cache_key(
        path,
        &canonical_descriptor,
        &key);
    if (result != HENKA_SUCCESS)
        return result;
    entry = (henka_asset_texture_entry*)henka_asset_manager_find_texture_entry_in_root_const(manager, key, root);
    henka_free(key);
    if (entry == NULL || entry->texture == NULL || !entry->owns_texture ||
        entry->metadata.fallback || !entry->metadata.reload_supported ||
        entry->source_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_assets_build_texture_candidate(
        manager, entry->source_root,
        entry->source_path,
        &entry->descriptor,
        &replacement);
    if (result != HENKA_SUCCESS)
        return result;

    memset(&replacement_info, 0, sizeof(replacement_info));
    if (henka_texture_get_info(replacement, &replacement_info) != HENKA_SUCCESS)
    {
        henka_texture_destroy(replacement);
        return HENKA_ERROR_RENDERER;
    }
    if (entry->resident_gpu_bytes == 0U ||
        manager->texture_resident_bytes < entry->resident_gpu_bytes)
    {
        henka_texture_destroy(replacement);
        return HENKA_ERROR_RENDERER;
    }
    resident_without_old =
        manager->texture_resident_bytes - entry->resident_gpu_bytes;
    if ((manager->texture_residency_budget_bytes != 0U &&
            (replacement_info.resident_gpu_bytes >
                    manager->texture_residency_budget_bytes ||
                resident_without_old >
                    manager->texture_residency_budget_bytes -
                        replacement_info.resident_gpu_bytes)) ||
        resident_without_old > UINT64_MAX - replacement_info.resident_gpu_bytes)
    {
        if (manager->texture_budget_rejection_count < UINT32_MAX)
            ++manager->texture_budget_rejection_count;
        henka_assets_add_failed_texture_bytes(
            manager,
            replacement_info.resident_gpu_bytes);
        henka_texture_destroy(replacement);
        return HENKA_ERROR_LIMIT;
    }

    result = henka_texture_replace_owned_payload(entry->texture, replacement);
    if (result != HENKA_SUCCESS)
    {
        henka_assets_add_failed_texture_bytes(
            manager,
            replacement_info.resident_gpu_bytes);
        henka_texture_destroy(replacement);
        return result;
    }
    manager->texture_resident_bytes =
        resident_without_old + replacement_info.resident_gpu_bytes;
    if (UINT64_MAX - manager->texture_uploaded_bytes >=
        replacement_info.resident_gpu_bytes)
    {
        manager->texture_uploaded_bytes += replacement_info.resident_gpu_bytes;
    }
    else
    {
        manager->texture_uploaded_bytes = UINT64_MAX;
    }
    entry->resident_gpu_bytes = replacement_info.resident_gpu_bytes;
    entry->metadata.loaded = true;
    entry->metadata.fallback = false;
    entry->metadata.reload_supported = true;
    henka_asset_set_summary(
        &entry->metadata,
        "Texture reloaded transactionally while preserving the borrowed texture identity.",
        "");
    *out_texture = entry->texture;
    return HENKA_SUCCESS;
}

henka_result henka_assets_reload_texture_with_descriptor(
    henka_asset_manager* manager, const char* path,
    const henka_texture_descriptor* descriptor, henka_texture** out_texture)
{
    return henka_assets_reload_texture_in_root(manager, NULL, path, descriptor, out_texture);
}

henka_result henka_assets_reload_texture(
    henka_asset_manager* manager,
    const char* path,
    henka_texture** out_texture)
{
    henka_texture_descriptor descriptor;

    descriptor = henka_texture_descriptor_default_color();
    return henka_assets_reload_texture_with_descriptor(
        manager,
        path,
        &descriptor,
        out_texture);
}

henka_result henka_assets_load_texture_in_root(
    henka_asset_manager* manager,
    const char* root,
    const char* path,
    const henka_texture_descriptor* descriptor,
    henka_texture** out_texture)
{
    char* display_name;
    henka_texture_descriptor canonical_descriptor;
    henka_asset_texture_entry* existing_entry;
    bool fallback_active;
    char* key;
    char* resolved_path;
    char* source_path;
    char* owned_root = NULL;
    henka_texture* texture;
    henka_texture_info texture_info;
    uint64_t source_size;
    bool source_size_known;
    size_t index;
    henka_result result;

    if (manager == NULL || (root != NULL && root[0] == '\0') ||
        path == NULL ||
        out_texture == NULL || *out_texture != NULL || descriptor == NULL ||
        henka_texture_descriptor_validate(descriptor) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_texture_descriptor_normalize(descriptor,&canonical_descriptor)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;

    key = NULL;
    source_path = NULL;
    result = henka_assets_make_texture_cache_key(path, &canonical_descriptor, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_assets_normalize_source_path(
        path,
        &source_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        return result;
    }

    for (index = 0U; index < manager->texture_count; ++index)
    {
        henka_asset_texture_entry* runtime_entry = &manager->texture_entries[index];
        if (root == NULL && !runtime_entry->metadata.reload_supported &&
            runtime_entry->source_path != NULL &&
            strcmp(runtime_entry->source_path, source_path) == 0)
        {
            *out_texture = runtime_entry->texture;
            henka_free(source_path);
            henka_free(key);
            return HENKA_SUCCESS;
        }
    }

    existing_entry =
        (henka_asset_texture_entry*)henka_asset_manager_find_texture_entry_in_root_const(manager, key, root);
    if (existing_entry != NULL)
    {
        *out_texture = existing_entry->texture;
        henka_free(source_path);
        henka_free(key);
        return HENKA_SUCCESS;
    }

    resolved_path = NULL;
    result = henka_assets_resolve_texture_source(
        manager, root,
        source_path,
        &resolved_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        henka_free(source_path);
        return result;
    }

    fallback_active = false;
    texture = NULL;
    result = henka_texture_create_from_file_with_descriptor(
        manager->engine,
        resolved_path,
        &canonical_descriptor,
        &texture);
    source_size_known = henka_assets_get_file_size(resolved_path, &source_size);
    henka_free(resolved_path);
    if (result == HENKA_ERROR_ASSET_SOURCE)
    {
        if (source_size_known)
            henka_assets_add_source_failed_texture_bytes(manager, source_size);
        else if (manager->texture_unknown_source_failure_count < UINT64_MAX)
            ++manager->texture_unknown_source_failure_count;
        HENKA_LOG_ERROR(
            "Using a path-specific error-texture alias because '%s' could not be loaded",
            source_path);
        result = henka_texture_create_borrowed_alias(
            henka_asset_manager_get_texture_fallback(manager, canonical_descriptor.usage),
            &texture);
        if (result != HENKA_SUCCESS)
        {
            henka_free(key);
            henka_free(source_path);
            return result;
        }
        fallback_active = true;
    }
    else if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        henka_free(source_path);
        return result;
    }

    memset(&texture_info, 0, sizeof(texture_info));
    if (!fallback_active &&
        henka_texture_get_info(texture, &texture_info) == HENKA_SUCCESS &&
        ((manager->texture_residency_budget_bytes != 0U &&
            (texture_info.resident_gpu_bytes > manager->texture_residency_budget_bytes ||
                manager->texture_resident_bytes >
                    manager->texture_residency_budget_bytes - texture_info.resident_gpu_bytes)) ||
            manager->texture_resident_bytes > UINT64_MAX - texture_info.resident_gpu_bytes))
    {
        if (manager->texture_budget_rejection_count < UINT32_MAX)
            ++manager->texture_budget_rejection_count;
        henka_assets_add_failed_texture_bytes(
            manager,
            texture_info.resident_gpu_bytes);
        henka_texture_destroy(texture);
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_LIMIT;
    }

    display_name =
        henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_texture_destroy(texture);
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    if (manager->texture_count ==
        manager->texture_capacity)
    {
        result =
            henka_asset_manager_grow_textures(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_texture_destroy(texture);
            henka_free(display_name);
            henka_free(key);
            henka_free(source_path);
            return result;
        }
    }

    if (root != NULL)
    {
        owned_root = henka_duplicate_string(root);
        if (owned_root == NULL)
        {
            henka_texture_destroy(texture);
            henka_free(display_name);
            henka_free(key);
            henka_free(source_path);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
    }
    manager->texture_entries[manager->texture_count] = (henka_asset_texture_entry){0};
    manager->texture_entries[manager->texture_count].source_root = owned_root;
    manager->texture_entries[manager->texture_count].metadata.source_root = owned_root;
    texture->asset_manager_owned = true;
    texture->fallback_alias = fallback_active;
    manager->texture_entries[
        manager->texture_count].descriptor = canonical_descriptor;
    manager->texture_entries[
        manager->texture_count].resident_gpu_bytes = fallback_active ? 0U : texture_info.resident_gpu_bytes;
    manager->texture_entries[
        manager->texture_count].key = key;
    manager->texture_entries[
        manager->texture_count].source_path =
        source_path;
    manager->texture_entries[
        manager->texture_count].display_name =
        display_name;
    manager->texture_entries[
        manager->texture_count].texture = texture;
    manager->texture_entries[
        manager->texture_count].owns_texture = true;
    manager->texture_entries[
        manager->texture_count].metadata.type =
        HENKA_ASSET_TYPE_TEXTURE;
    manager->texture_entries[
        manager->texture_count].metadata.source_path =
        source_path;
    manager->texture_entries[
        manager->texture_count].metadata.display_name =
        display_name;
    manager->texture_entries[
        manager->texture_count].metadata.loaded =
        !fallback_active;
    manager->texture_entries[
        manager->texture_count].metadata.fallback =
        fallback_active;
    manager->texture_entries[
        manager->texture_count].metadata.reload_supported =
        true;
    manager->texture_entries[
        manager->texture_count].metadata.has_texture_descriptor = true;
    manager->texture_entries[
        manager->texture_count].metadata.texture_descriptor = canonical_descriptor;
    henka_asset_set_summary(
        &manager->texture_entries[
            manager->texture_count].metadata,
        fallback_active ?
            "A path-specific texture fallback is active and can be retried without changing the borrowed pointer." :
            "Texture loaded from the canonical asset path.",
        fallback_active ?
            "Texture source loading failed. Retry after fixing the source asset; allocation and renderer failures are not cached as fallbacks." :
            "");
    manager->texture_count += 1U;
    if (!fallback_active)
    {
        manager->texture_resident_bytes += texture_info.resident_gpu_bytes;
        if (UINT64_MAX - manager->texture_uploaded_bytes >= texture_info.resident_gpu_bytes)
            manager->texture_uploaded_bytes += texture_info.resident_gpu_bytes;
    }
    *out_texture = texture;
    return HENKA_SUCCESS;
}

henka_result henka_assets_load_texture_with_descriptor(
    henka_asset_manager* manager, const char* path,
    const henka_texture_descriptor* descriptor, henka_texture** out_texture)
{
    return henka_assets_load_texture_in_root(manager, NULL, path, descriptor, out_texture);
}

/* Legacy engine resources remain valid when a project has no corresponding
 * file. A known project identity is never silently rebound after deletion. */
static henka_result henka_assets_select_project_texture_root(
    henka_asset_manager* manager, const char* root, const char* path,
    const char** out_root)
{
    *out_root = NULL;
    if (root == NULL) return HENKA_SUCCESS;
    if (!manager || !path || !root[0])
        return HENKA_ERROR_INVALID_ARGUMENT;
    char* source = NULL;
    char* resolved = NULL;
    henka_result result = henka_assets_normalize_source_path(path, &source);
    bool local = false;
    if (result == HENKA_SUCCESS)
        result = henka_path_probe_confined_file(root, source, &resolved, &local);
    if (result == HENKA_SUCCESS && !local)
    {
        /* Sampling and color settings distinguish GPU entries, but every
         * variant of the same file must recover from its original root. */
        for (size_t i = 0U; i < manager->texture_count; ++i)
        {
            const henka_asset_texture_entry* entry = &manager->texture_entries[i];
            if (henka_assets_resolved_paths_equal(entry->source_path, source) &&
                henka_assets_texture_roots_equal(entry->source_root, root))
            {
                local = true;
                break;
            }
        }
    }
    henka_free(resolved);
    henka_free(source);
    if (result == HENKA_SUCCESS && local &&
        !henka_assets_same_source_directory(root,henka_engine_get_asset_base_path(manager->engine)))
        *out_root = root;
    return result;
}

henka_result henka_assets_load_project_texture(
    henka_asset_manager* manager, const char* root, const char* path,
    const henka_texture_descriptor* descriptor, henka_texture** out_texture)
{
    if (!manager || !path || !descriptor || !out_texture || *out_texture)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const char* selected_root = NULL;
    const henka_result result = henka_assets_select_project_texture_root(
        manager, root, path, &selected_root);
    if (result != HENKA_SUCCESS) return result;
    return henka_assets_load_texture_in_root(manager, selected_root, path, descriptor, out_texture);
}

henka_result henka_assets_validate_project_texture_source(
    henka_asset_manager* manager, const char* root, const henka_texture* texture)
{
    henka_asset_metadata metadata = {0};
    if (!manager || !texture || henka_assets_get_texture_metadata(manager, texture, &metadata) != HENKA_SUCCESS ||
        !metadata.loaded || metadata.fallback)
        return HENKA_ERROR_ASSET_SOURCE;
    if (!metadata.reload_supported) return HENKA_SUCCESS;
    const char* selected_root = NULL;
    const henka_result result = henka_assets_select_project_texture_root(
        manager, root, metadata.source_path, &selected_root);
    if (result != HENKA_SUCCESS) return result;
    return henka_assets_texture_roots_equal(selected_root, metadata.source_root)
        ? HENKA_SUCCESS : HENKA_ERROR_ASSET_SOURCE;
}

henka_result henka_assets_validate_project_material_texture_sources(
    henka_asset_manager* manager, const char* root, const henka_material* material)
{
    if (!manager || !material) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_texture* textures[] = { material->base_color_texture, material->normal_texture,
        material->metallic_roughness_texture, material->occlusion_texture, material->emissive_texture,
        material->transmission_texture, material->thickness_texture };
    for (size_t i = 0U; i < sizeof(textures)/sizeof(textures[0]); ++i)
    {
        if (!textures[i]) continue;
        const henka_result result = henka_assets_validate_project_texture_source(manager, root, textures[i]);
        if (result != HENKA_SUCCESS) return result;
    }
    if (material->terrain_layers_enabled)
    {
        for (size_t layer = 0U; layer < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer)
        {
            const henka_material_layer* value = &material->terrain_layers[layer];
            const henka_texture* layer_textures[] = { value->base_color_texture,
                value->normal_texture, value->metallic_roughness_texture };
            for (size_t slot = 0U; slot < sizeof(layer_textures)/sizeof(layer_textures[0]); ++slot)
            {
                if (layer_textures[slot] == NULL) continue;
                const henka_result result = henka_assets_validate_project_texture_source(
                    manager, root, layer_textures[slot]);
                if (result != HENKA_SUCCESS) return result;
            }
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_assets_resolve_sprite2d_atlas(henka_asset_manager* manager,
    const char* path,const henka_texture_descriptor* descriptor,
    const henka_sprite2d_region* region,uint64_t texture_key,
    henka_sprite2d_texture_binding* out_binding)
{
    henka_texture* texture=NULL;
    henka_sprite2d_quad quad;
    henka_asset_metadata metadata;
    henka_texture_info info;
    if (!manager || !manager->engine || !manager->engine->renderer || !path || !path[0] ||
        !descriptor || !region || !texture_key || !out_binding ||
        henka_texture_descriptor_validate(descriptor)!=HENKA_SUCCESS ||
        descriptor->vertical_flip!=region->texture_vertically_flipped ||
        henka_sprite2d_build_quad(region,&quad)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=henka_assets_load_texture_with_descriptor(manager,path,descriptor,&texture);
    if (result!=HENKA_SUCCESS) return result;
    if (!henka_sprite2d_texture_ready(manager->engine->renderer,texture) || !texture->asset_manager_owned ||
        henka_assets_get_texture_metadata(manager,texture,&metadata)!=HENKA_SUCCESS ||
        !metadata.loaded || metadata.fallback || !metadata.reload_supported || !metadata.has_texture_descriptor)
        return HENKA_ERROR_ASSET_SOURCE;
    henka_texture_descriptor canonical;
    if (henka_texture_descriptor_normalize(descriptor,&canonical)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!henka_texture_descriptor_equal(&canonical,&metadata.texture_descriptor)) return HENKA_ERROR_ASSET_SOURCE;
    result=henka_texture_get_info(texture,&info);
    if (result!=HENKA_SUCCESS) return result;
    if (!info.backend_ready || info.width<=0 || info.height<=0 ||
        (uint32_t)info.width!=region->texture_width || (uint32_t)info.height!=region->texture_height ||
        info.descriptor.vertical_flip!=region->texture_vertically_flipped)
        return HENKA_ERROR_ASSET_SOURCE;
    *out_binding=(henka_sprite2d_texture_binding){texture_key,texture};
    return HENKA_SUCCESS;
}

henka_result henka_assets_apply_sprite2d_atlas(henka_asset_manager* manager,
    henka_scene* scene,henka_entity entity,const char* path,const henka_texture_descriptor* descriptor,
    const henka_scene_sprite2d* sprite,henka_sprite2d_texture_binding* out_binding)
{
    henka_sprite2d_item item={0};
    henka_sprite2d_texture_binding binding;
    if (!manager || !scene || !sprite || !out_binding || sprite->material_key!=0U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=henka_scene_get_entity_transform(scene,entity,&item.world);
    if (result!=HENKA_SUCCESS) return result;
    item.entity_id=entity;
    item.region=sprite->region;
    item.tint=sprite->tint;
    item.texture_key=sprite->texture_key;
    item.material_key=sprite->material_key;
    item.layer=sprite->layer;
    item.order=sprite->order;
    item.visible=true;
    result=henka_sprite2d_validate_item(&item);
    if (result!=HENKA_SUCCESS) return result;
    result=henka_assets_resolve_sprite2d_atlas(manager,path,descriptor,&sprite->region,sprite->texture_key,&binding);
    if (result!=HENKA_SUCCESS) return result;
    result=henka_scene_set_entity_sprite2d(scene,entity,sprite);
    if (result!=HENKA_SUCCESS) return result;
    *out_binding=binding;
    return HENKA_SUCCESS;
}

henka_result henka_assets_adopt_runtime_texture(
    henka_asset_manager* manager,
    const char* identity,
    henka_texture* texture,
    henka_texture** out_texture)
{
    char* display_name;
    char* key;
    char* source_path;
    henka_asset_texture_entry* existing_entry;
    henka_texture_info texture_info;
    henka_result result;

    if (out_texture != NULL)
    {
        *out_texture = NULL;
    }
    if (manager == NULL || identity == NULL || texture == NULL ||
        out_texture == NULL || texture->asset_manager_owned ||
        texture->fallback_alias || texture->backend_data == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    source_path = NULL;
    memset(&texture_info, 0, sizeof(texture_info));
    result = henka_texture_get_info(texture, &texture_info);
    if (result != HENKA_SUCCESS || !texture_info.backend_ready ||
        texture_info.fallback_alias || texture_info.resident_gpu_bytes == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_assets_make_canonical_key(identity, &source_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_assets_make_texture_cache_key(
        source_path,
        &texture_info.descriptor,
        &key);
    if (result != HENKA_SUCCESS)
    {
        henka_free(source_path);
        return result;
    }
    existing_entry = henka_asset_manager_find_texture_entry(manager, key);
    if (existing_entry != NULL)
    {
        henka_free(source_path);
        henka_free(key);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if ((manager->texture_residency_budget_bytes != 0U &&
            (texture_info.resident_gpu_bytes > manager->texture_residency_budget_bytes ||
             manager->texture_resident_bytes >
                manager->texture_residency_budget_bytes - texture_info.resident_gpu_bytes)) ||
        manager->texture_resident_bytes > UINT64_MAX - texture_info.resident_gpu_bytes)
    {
        if (manager->texture_budget_rejection_count < UINT32_MAX)
        {
            ++manager->texture_budget_rejection_count;
        }
        henka_assets_add_failed_texture_bytes(manager, texture_info.resident_gpu_bytes);
        henka_free(source_path);
        henka_free(key);
        return HENKA_ERROR_LIMIT;
    }

    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_free(source_path);
        henka_free(key);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (manager->texture_count == manager->texture_capacity)
    {
        result = henka_asset_manager_grow_textures(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_free(source_path);
            henka_free(display_name);
            henka_free(key);
            return result;
        }
    }

    manager->texture_entries[manager->texture_count] = (henka_asset_texture_entry){0};
    texture->asset_manager_owned = true;
    texture->fallback_alias = false;
    manager->texture_entries[manager->texture_count].key = key;
    manager->texture_entries[manager->texture_count].source_path = source_path;
    manager->texture_entries[manager->texture_count].display_name = display_name;
    manager->texture_entries[manager->texture_count].texture = texture;
    manager->texture_entries[manager->texture_count].owns_texture = true;
    manager->texture_entries[manager->texture_count].descriptor = texture_info.descriptor;
    manager->texture_entries[manager->texture_count].resident_gpu_bytes = texture_info.resident_gpu_bytes;
    manager->texture_entries[manager->texture_count].metadata.type = HENKA_ASSET_TYPE_TEXTURE;
    manager->texture_entries[manager->texture_count].metadata.source_path =
        manager->texture_entries[manager->texture_count].source_path;
    manager->texture_entries[manager->texture_count].metadata.display_name = display_name;
    manager->texture_entries[manager->texture_count].metadata.loaded = true;
    manager->texture_entries[manager->texture_count].metadata.fallback = false;
    manager->texture_entries[manager->texture_count].metadata.reload_supported = false;
    manager->texture_entries[manager->texture_count].metadata.has_texture_descriptor = true;
    manager->texture_entries[manager->texture_count].metadata.texture_descriptor = texture_info.descriptor;
    henka_asset_set_summary(
        &manager->texture_entries[manager->texture_count].metadata,
        "Runtime texture adopted by the asset manager under a stable identity.",
        "Runtime textures have no source-file reload path.");
    manager->texture_count += 1U;
    manager->texture_resident_bytes += texture_info.resident_gpu_bytes;
    if (UINT64_MAX - manager->texture_uploaded_bytes >= texture_info.resident_gpu_bytes)
    {
        manager->texture_uploaded_bytes += texture_info.resident_gpu_bytes;
    }
    *out_texture = texture;
    return HENKA_SUCCESS;
}

henka_result henka_assets_adopt_runtime_texture_with_recipe(
    henka_asset_manager* manager, const char* identity, henka_texture* texture,
    const void* recipe, size_t bytes, henka_texture** out_texture)
{
    if (out_texture) *out_texture = NULL;
    if (!manager || !identity || !texture || !recipe || !bytes || !out_texture)
        return HENKA_ERROR_INVALID_ARGUMENT;
    void* owned = henka_malloc(bytes);
    if (!owned) return HENKA_ERROR_OUT_OF_MEMORY;
    memcpy(owned,recipe,bytes);
    const size_t index = manager->texture_count;
    const henka_result result = henka_assets_adopt_runtime_texture(manager,identity,texture,out_texture);
    if (result != HENKA_SUCCESS)
    {
        henka_free(owned);
        return result;
    }
    manager->texture_entries[index].runtime_recipe = owned;
    manager->texture_entries[index].runtime_recipe_size = bytes;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_runtime_texture_recipe(
    const henka_asset_manager* manager, const henka_texture* texture,
    const void** recipe, size_t* bytes)
{
    if (recipe) *recipe = NULL;
    if (bytes) *bytes = 0;
    if (!manager || !texture || !recipe || !bytes) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = 0; i < manager->texture_count; ++i)
    {
        const henka_asset_texture_entry* entry = &manager->texture_entries[i];
        if (entry->texture != texture) continue;
        if (!entry->runtime_recipe) return HENKA_ERROR_INVALID_STATE;
        *recipe = entry->runtime_recipe;
        *bytes = entry->runtime_recipe_size;
        return HENKA_SUCCESS;
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_assets_set_texture_residency_budget(
    henka_asset_manager* manager,
    uint64_t budget_bytes)
{
    if (manager == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (budget_bytes != 0U && manager->texture_resident_bytes > budget_bytes)
        return HENKA_ERROR_LIMIT;
    manager->texture_residency_budget_bytes = budget_bytes;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_texture_residency_diagnostics(
    const henka_asset_manager* manager,
    henka_texture_residency_diagnostics* out_diagnostics)
{
    size_t index;
    size_t pinned_texture_count = 0U;

    if (out_diagnostics != NULL)
        memset(out_diagnostics, 0, sizeof(*out_diagnostics));
    if (manager == NULL || out_diagnostics == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    out_diagnostics->budget_bytes = manager->texture_residency_budget_bytes;
    out_diagnostics->resident_bytes = manager->texture_resident_bytes;
    out_diagnostics->uploaded_bytes = manager->texture_uploaded_bytes;
    out_diagnostics->evicted_bytes = manager->texture_evicted_bytes;
    out_diagnostics->trimmed_bytes = manager->texture_trimmed_bytes;
    out_diagnostics->demoted_bytes = manager->texture_demoted_bytes;
    out_diagnostics->failed_bytes = manager->texture_failed_bytes;
    out_diagnostics->source_failed_bytes = manager->texture_source_failed_bytes;
    out_diagnostics->budget_rejection_count = manager->texture_budget_rejection_count;
    out_diagnostics->unknown_failed_request_count = manager->texture_unknown_failed_request_count;
    out_diagnostics->unknown_source_failure_count = manager->texture_unknown_source_failure_count;
    out_diagnostics->managed_texture_count = manager->texture_count;
    out_diagnostics->queued_request_count = manager->texture_residency_request_count;
    out_diagnostics->completed_request_count = manager->texture_residency_completed_requests;
    out_diagnostics->failed_request_count = manager->texture_residency_failed_requests;
    out_diagnostics->cancelled_request_count = manager->texture_residency_cancelled_requests;
    out_diagnostics->eviction_count = manager->texture_residency_eviction_count;
    out_diagnostics->eviction_failure_count = manager->texture_residency_eviction_failure_count;
    out_diagnostics->trim_count = manager->texture_residency_trim_count;
    out_diagnostics->trim_failure_count = manager->texture_residency_trim_failure_count;
    out_diagnostics->progression_mode = manager->texture_residency_progression_mode;
    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (manager->texture_entries[index].metadata.fallback)
            ++out_diagnostics->fallback_texture_count;
        if (manager->texture_residency_frame_active &&
            manager->texture_entries[index].residency_pinned)
        {
            ++pinned_texture_count;
            if (UINT64_MAX - out_diagnostics->pinned_bytes >=
                manager->texture_entries[index].resident_gpu_bytes)
                out_diagnostics->pinned_bytes +=
                    manager->texture_entries[index].resident_gpu_bytes;
            else
                out_diagnostics->pinned_bytes = UINT64_MAX;
        }
    }
    out_diagnostics->pinned_texture_count = pinned_texture_count;
    out_diagnostics->budget_exceeded =
        manager->texture_residency_budget_bytes != 0U &&
        manager->texture_resident_bytes > manager->texture_residency_budget_bytes;
    return HENKA_SUCCESS;
}

henka_result henka_assets_set_texture_residency_progression_mode(
    henka_asset_manager* manager,
    henka_texture_residency_progression_mode mode)
{
    if (manager == NULL || (mode != HENKA_TEXTURE_RESIDENCY_PROGRESS_SYNCHRONOUS_MAIN_THREAD &&
        mode != HENKA_TEXTURE_RESIDENCY_PROGRESS_ASYNCHRONOUS_IO))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (manager->texture_residency_progression_mode == mode)
        return HENKA_SUCCESS;
    if (manager->texture_residency_request_count != 0U)
        return HENKA_ERROR_LIMIT;
#if !defined(_WIN32)
    if (mode == HENKA_TEXTURE_RESIDENCY_PROGRESS_ASYNCHRONOUS_IO)
        return HENKA_ERROR_PLATFORM;
    manager->texture_residency_progression_mode=mode;
    return HENKA_SUCCESS;
#else
    if (manager->texture_residency_worker_lock != NULL)
    {
        bool worker_busy;
        EnterCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
        worker_busy = manager->texture_residency_io_job.active ||
            manager->texture_residency_io_completion.active;
        LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
        if (worker_busy)
            return HENKA_ERROR_LIMIT;
    }
    if (mode == HENKA_TEXTURE_RESIDENCY_PROGRESS_SYNCHRONOUS_MAIN_THREAD)
    {
        henka_assets_stop_residency_worker(manager);
        manager->texture_residency_progression_mode = mode;
        return HENKA_SUCCESS;
    }
    {
        CRITICAL_SECTION* lock = (CRITICAL_SECTION*)henka_calloc(1U, sizeof(*lock));
        CONDITION_VARIABLE* condition =
            (CONDITION_VARIABLE*)henka_calloc(1U, sizeof(*condition));
        HANDLE worker;
        if (lock == NULL || condition == NULL)
        {
            henka_free(lock);
            henka_free(condition);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        InitializeCriticalSection(lock);
        InitializeConditionVariable(condition);
        manager->texture_residency_worker_lock = lock;
        manager->texture_residency_worker_condition = condition;
        manager->texture_residency_worker_stop = false;
        worker = CreateThread(NULL, 0U, henka_assets_residency_worker_main, manager, 0U, NULL);
        if (worker == NULL)
        {
            DeleteCriticalSection(lock);
            henka_free(lock);
            henka_free(condition);
            manager->texture_residency_worker_lock = NULL;
            manager->texture_residency_worker_condition = NULL;
            return HENKA_ERROR_PLATFORM;
        }
        manager->texture_residency_worker_handle = worker;
        manager->texture_residency_progression_mode = mode;
    }
    return HENKA_SUCCESS;
#endif
}

henka_result henka_assets_begin_texture_residency_frame(
    henka_asset_manager* manager,
    uint64_t frame_index)
{
    if (manager == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    manager->texture_residency_frame_index = frame_index;
    manager->texture_residency_frame_active = true;
    for (size_t index = 0U; index < manager->texture_count; ++index)
        manager->texture_entries[index].residency_pinned = false;
    return HENKA_SUCCESS;
}

henka_result henka_assets_end_texture_residency_frame(
    henka_asset_manager* manager)
{
    if (manager == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    manager->texture_residency_frame_active = false;
    for (size_t index = 0U; index < manager->texture_count; ++index)
        manager->texture_entries[index].residency_pinned = false;
    return HENKA_SUCCESS;
}

henka_result henka_assets_pin_texture_for_residency_frame(
    henka_asset_manager* manager,
    henka_texture* texture)
{
    size_t index;

    if (manager == NULL || texture == NULL || !manager->texture_residency_frame_active)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (manager->texture_entries[index].texture == texture)
        {
            manager->texture_entries[index].residency_pinned = true;
            manager->texture_entries[index].residency_last_used_frame =
                manager->texture_residency_frame_index;
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_ASSET_SOURCE;
}

henka_result henka_assets_queue_texture_residency_request(
    henka_asset_manager* manager,
    henka_texture* texture,
    uint32_t resident_mip_count)
{
    return henka_assets_queue_texture_residency_request_with_priority(
        manager, texture, resident_mip_count, 0U);
}

henka_result henka_assets_queue_texture_residency_request_with_priority(
    henka_asset_manager* manager,
    henka_texture* texture,
    uint32_t resident_mip_count,
    uint32_t priority)
{
    size_t index;
    size_t required;
    size_t capacity;

    if (manager == NULL || texture == NULL || resident_mip_count == 0U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (manager->texture_entries[index].texture == texture)
        {
            if (manager->texture_entries[index].metadata.fallback ||
                !manager->texture_entries[index].owns_texture)
                return HENKA_ERROR_ASSET_SOURCE;
            break;
        }
    }
    if (index == manager->texture_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (index = 0U; index < manager->texture_residency_request_count; ++index)
    {
        henka_texture_residency_request* request = &manager->texture_residency_requests[index];
        if (request->texture == texture)
        {
            if (request->revision != texture->content_revision)
            {
                *request = (henka_texture_residency_request){
                    texture, resident_mip_count, priority, texture->content_revision};
                if (manager->texture_residency_cancelled_requests < UINT64_MAX)
                    ++manager->texture_residency_cancelled_requests;
                return HENKA_SUCCESS;
            }
            /* Several visible materials may share this texture. Coalesce the
             * strongest demand without displacing any other pending texture. */
            if (request->mips < resident_mip_count) request->mips = resident_mip_count;
            if (request->priority < priority) request->priority = priority;
            return HENKA_SUCCESS;
        }
    }
    if (!henka_checked_size_add(manager->texture_residency_request_count, 1U, &required) ||
        !henka_checked_capacity(manager->texture_residency_request_capacity, required, 16U,
            SIZE_MAX / sizeof(*manager->texture_residency_requests), &capacity))
        return HENKA_ERROR_LIMIT;
    if (capacity != manager->texture_residency_request_capacity)
    {
        henka_texture_residency_request* resized = henka_realloc(manager->texture_residency_requests,
            capacity * sizeof(*resized));
        if (resized == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
        manager->texture_residency_requests = resized;
        manager->texture_residency_request_capacity = capacity;
    }
    index = manager->texture_residency_request_count++;
    manager->texture_residency_requests[index] = (henka_texture_residency_request){
        texture, resident_mip_count, priority, texture->content_revision};
    return HENKA_SUCCESS;
}

/* Preserve FIFO ties while selecting the strongest pending record. */
static size_t henka_assets_best_residency_request(const henka_asset_manager* manager)
{
    size_t best = 0U;
    size_t index;
    for (index = 1U; index < manager->texture_residency_request_count; ++index)
    {
        const henka_texture_residency_request* candidate = &manager->texture_residency_requests[index];
        const henka_texture_residency_request* current = &manager->texture_residency_requests[best];
        if (candidate->priority > current->priority ||
            (candidate->priority == current->priority && candidate->mips > current->mips))
            best = index;
    }
    return best;
}

static henka_texture_residency_request henka_assets_take_residency_request(
    henka_asset_manager* manager, size_t index)
{
    const henka_texture_residency_request request = manager->texture_residency_requests[index];
    const size_t trailing = manager->texture_residency_request_count - index - 1U;
    if (trailing != 0U)
        memmove(&manager->texture_residency_requests[index],
            &manager->texture_residency_requests[index + 1U],
            trailing * sizeof(*manager->texture_residency_requests));
    --manager->texture_residency_request_count;
    return request;
}

#if defined(_WIN32)
static henka_result henka_assets_commit_texture_residency_candidate(
    henka_asset_manager* manager,
    henka_texture* texture,
    henka_texture* replacement,
    henka_texture_info* out_info);

static henka_result henka_assets_process_texture_residency_requests_async(
    henka_asset_manager* manager,
    size_t max_requests,
    size_t* out_processed_requests)
{
    size_t processed = 0U;

    while (max_requests == 0U || processed < max_requests)
    {
        henka_texture_residency_io_completion completion = {0};
        bool have_completion = false;

        EnterCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
        if (manager->texture_residency_io_completion.active)
        {
            completion = manager->texture_residency_io_completion;
            manager->texture_residency_io_completion =
                (henka_texture_residency_io_completion){0};
            have_completion = true;
        }
        LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);

        if (have_completion)
        {
            henka_texture* replacement = NULL;
            henka_result result = completion.result;
            bool stale = completion.texture == NULL ||
                completion.sequence <= manager->texture_residency_io_cancel_before ||
                completion.texture->content_revision != completion.content_revision;

            if (stale)
            {
                if (completion.sequence > manager->texture_residency_io_cancel_before &&
                    manager->texture_residency_cancelled_requests < UINT64_MAX)
                    ++manager->texture_residency_cancelled_requests;
                henka_free(completion.bytes);
                ++processed;
                continue;
            }
            if (result == HENKA_SUCCESS)
            {
                henka_asset_texture_entry* entry = NULL;
                size_t index;
                for (index = 0U; index < manager->texture_count; ++index)
                {
                    if (manager->texture_entries[index].texture == completion.texture)
                    {
                        entry = &manager->texture_entries[index];
                        break;
                    }
                }
                if (entry == NULL)
                    result = HENKA_ERROR_ASSET_SOURCE;
                else
                {
                    result = henka_texture_create_from_ktx2_memory_with_mip_limit(
                        manager->engine,
                        completion.bytes,
                        completion.byte_count,
                        &entry->descriptor,
                        completion.resident_mip_count,
                        &replacement);
                }
            }
            henka_free(completion.bytes);
            if (result == HENKA_SUCCESS)
            {
                result = henka_assets_commit_texture_residency_candidate(
                    manager, completion.texture, replacement, NULL);
            }
            else
            {
                henka_texture_destroy(replacement);
                if (result == HENKA_ERROR_ASSET_SOURCE &&
                    (completion.byte_count != 0U || completion.source_size_known))
                    henka_assets_add_source_failed_texture_bytes(
                        manager,
                        completion.byte_count != 0U ?
                            (uint64_t)completion.byte_count :
                            completion.source_failed_bytes);
                else if (manager->texture_unknown_failed_request_count < UINT64_MAX)
                    ++manager->texture_unknown_failed_request_count;
            }
            if (result == HENKA_SUCCESS)
            {
                if (manager->texture_residency_completed_requests < UINT64_MAX)
                    ++manager->texture_residency_completed_requests;
            }
            else if (manager->texture_residency_failed_requests < UINT64_MAX)
            {
                ++manager->texture_residency_failed_requests;
            }
            ++processed;
            continue;
        }

        if (manager->texture_residency_request_count == 0U)
            break;
        EnterCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
        if (manager->texture_residency_io_job.active)
        {
            LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
            break;
        }
        {
            const henka_texture_residency_request request = henka_assets_take_residency_request(
                manager, henka_assets_best_residency_request(manager));
            size_t index;
            henka_texture* texture = request.texture;
            uint32_t resident_mip_count = request.mips;
            henka_asset_texture_entry* entry = NULL;
            char* resolved_path = NULL;
            henka_result result;

            if (texture == NULL || texture->content_revision != request.revision)
            {
                if (manager->texture_residency_cancelled_requests < UINT64_MAX)
                    ++manager->texture_residency_cancelled_requests;
                LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
                ++processed;
                continue;
            }
            for (index = 0U; index < manager->texture_count; ++index)
            {
                if (manager->texture_entries[index].texture == texture)
                {
                    entry = &manager->texture_entries[index];
                    break;
                }
            }
            if (entry == NULL || texture == NULL || texture->content_revision == 0U)
                result = HENKA_ERROR_ASSET_SOURCE;
            else
                result = henka_assets_resolve_texture_source(
                    manager, entry->source_root,
                    entry->source_path,
                    &resolved_path);
            if (result != HENKA_SUCCESS)
            {
                if (manager->texture_residency_failed_requests < UINT64_MAX)
                    ++manager->texture_residency_failed_requests;
                if (manager->texture_unknown_failed_request_count < UINT64_MAX)
                    ++manager->texture_unknown_failed_request_count;
                LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
                ++processed;
                continue;
            }
            manager->texture_residency_io_job = (henka_texture_residency_io_job){
                true,
                texture,
                resolved_path,
                entry->descriptor,
                resident_mip_count,
                texture->content_revision,
                ++manager->texture_residency_io_sequence};
            WakeConditionVariable(
                (CONDITION_VARIABLE*)manager->texture_residency_worker_condition);
        }
        LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
        break;
    }
    if (out_processed_requests != NULL)
        *out_processed_requests = processed;
    return HENKA_SUCCESS;
}
#endif

henka_result henka_assets_process_texture_residency_requests(
    henka_asset_manager* manager,
    size_t max_requests,
    size_t* out_processed_requests)
{
    size_t processed = 0U;

    if (out_processed_requests != NULL) *out_processed_requests = 0U;
    if (manager == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32)
    if (manager->texture_residency_progression_mode ==
        HENKA_TEXTURE_RESIDENCY_PROGRESS_ASYNCHRONOUS_IO)
        return henka_assets_process_texture_residency_requests_async(
            manager, max_requests, out_processed_requests);
#endif
    while (manager->texture_residency_request_count > 0U &&
        (max_requests == 0U || processed < max_requests))
    {
        const henka_texture_residency_request request = henka_assets_take_residency_request(
            manager, henka_assets_best_residency_request(manager));
        henka_texture* texture = request.texture;
        const uint32_t resident_mips = request.mips;
        const uint64_t request_revision = request.revision;
        uint64_t failed_bytes_before;
        henka_texture_info info;
        henka_result result;

        if (texture == NULL || texture->content_revision != request_revision)
        {
            if (manager->texture_residency_cancelled_requests < UINT64_MAX)
                ++manager->texture_residency_cancelled_requests;
            ++processed;
            continue;
        }
        memset(&info, 0, sizeof(info));
        failed_bytes_before = manager->texture_failed_bytes;
        result = henka_assets_set_texture_resident_mips(manager, texture, resident_mips, &info);
        if (result == HENKA_SUCCESS)
        {
            if (manager->texture_residency_completed_requests < UINT64_MAX)
                ++manager->texture_residency_completed_requests;
        }
        else if (manager->texture_residency_failed_requests < UINT64_MAX)
        {
            ++manager->texture_residency_failed_requests;
            if (manager->texture_failed_bytes == failed_bytes_before &&
                manager->texture_unknown_failed_request_count < UINT64_MAX)
                ++manager->texture_unknown_failed_request_count;
        }
        ++processed;
    }
    if (out_processed_requests != NULL) *out_processed_requests = processed;
    return HENKA_SUCCESS;
}

henka_result henka_assets_cancel_texture_residency_requests(
    henka_asset_manager* manager,
    size_t* out_cancelled_requests)
{
    size_t cancelled;

    if (out_cancelled_requests != NULL)
        *out_cancelled_requests = 0U;
    if (manager == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32)
    if (manager->texture_residency_progression_mode ==
            HENKA_TEXTURE_RESIDENCY_PROGRESS_ASYNCHRONOUS_IO &&
        manager->texture_residency_worker_lock != NULL)
    {
        EnterCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
        manager->texture_residency_io_cancel_before = manager->texture_residency_io_sequence;
        if (manager->texture_residency_io_job.active)
        {
            if (manager->texture_residency_cancelled_requests < UINT64_MAX)
                ++manager->texture_residency_cancelled_requests;
            henka_free(manager->texture_residency_io_job.path);
            manager->texture_residency_io_job.path = NULL;
            manager->texture_residency_io_job.active = false;
        }
        WakeAllConditionVariable(
            (CONDITION_VARIABLE*)manager->texture_residency_worker_condition);
        LeaveCriticalSection((CRITICAL_SECTION*)manager->texture_residency_worker_lock);
    }
#endif
    cancelled = manager->texture_residency_request_count;
    if (UINT64_MAX - manager->texture_residency_cancelled_requests <
        (uint64_t)cancelled)
        manager->texture_residency_cancelled_requests = UINT64_MAX;
    else
        manager->texture_residency_cancelled_requests += (uint64_t)cancelled;
    manager->texture_residency_request_count = 0U;
    henka_free(manager->texture_residency_requests);
    manager->texture_residency_requests = NULL;
    manager->texture_residency_request_capacity = 0U;
    if (out_cancelled_requests != NULL)
        *out_cancelled_requests = cancelled;
    return HENKA_SUCCESS;
}

#if defined(_WIN32)
static henka_result henka_assets_commit_texture_residency_candidate(
    henka_asset_manager* manager,
    henka_texture* texture,
    henka_texture* replacement,
    henka_texture_info* out_info)
{
    henka_asset_texture_entry* entry = NULL;
    henka_texture_info replacement_info;
    uint64_t resident_without_old;
    size_t index;
    henka_result result;

    if (out_info != NULL)
        memset(out_info, 0, sizeof(*out_info));
    if (manager == NULL || texture == NULL || replacement == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (manager->texture_entries[index].texture == texture)
        {
            entry = &manager->texture_entries[index];
            break;
        }
    }
    if (entry == NULL || !entry->owns_texture || entry->metadata.fallback)
    {
        henka_texture_destroy(replacement);
        return HENKA_ERROR_ASSET_SOURCE;
    }
    if (henka_texture_get_info(replacement, &replacement_info) != HENKA_SUCCESS)
    {
        henka_texture_destroy(replacement);
        return HENKA_ERROR_RENDERER;
    }
    if (entry->resident_gpu_bytes == 0U ||
        manager->texture_resident_bytes < entry->resident_gpu_bytes)
    {
        henka_texture_destroy(replacement);
        return HENKA_ERROR_RENDERER;
    }
    resident_without_old = manager->texture_resident_bytes - entry->resident_gpu_bytes;
    if ((manager->texture_residency_budget_bytes != 0U &&
            (replacement_info.resident_gpu_bytes > manager->texture_residency_budget_bytes ||
                resident_without_old >
                    manager->texture_residency_budget_bytes - replacement_info.resident_gpu_bytes)) ||
        resident_without_old > UINT64_MAX - replacement_info.resident_gpu_bytes)
    {
        if (manager->texture_budget_rejection_count < UINT32_MAX)
            ++manager->texture_budget_rejection_count;
        henka_assets_add_failed_texture_bytes(manager, replacement_info.resident_gpu_bytes);
        henka_texture_destroy(replacement);
        return HENKA_ERROR_LIMIT;
    }
    result = henka_texture_replace_owned_payload(entry->texture, replacement);
    if (result != HENKA_SUCCESS)
    {
        henka_assets_add_failed_texture_bytes(manager, replacement_info.resident_gpu_bytes);
        henka_texture_destroy(replacement);
        return result;
    }
    manager->texture_resident_bytes = resident_without_old + replacement_info.resident_gpu_bytes;
    if (UINT64_MAX - manager->texture_uploaded_bytes >= replacement_info.resident_gpu_bytes)
        manager->texture_uploaded_bytes += replacement_info.resident_gpu_bytes;
    entry->resident_gpu_bytes = replacement_info.resident_gpu_bytes;
    henka_asset_set_summary(
        &entry->metadata,
        "KTX2 texture residency changed transactionally by bounded top-mip upload.",
        "Automatic policy eviction remains bounded and background I/O is optional.");
    if (out_info != NULL)
        *out_info = replacement_info;
    return HENKA_SUCCESS;
}

#endif

henka_result henka_assets_set_texture_resident_mips(
    henka_asset_manager* manager,
    henka_texture* texture,
    uint32_t resident_mip_count,
    henka_texture_info* out_info)
{
    henka_asset_texture_entry* entry = NULL;
    henka_texture* replacement = NULL;
    henka_texture_info replacement_info;
    char* resolved_path = NULL;
    uint64_t resident_without_old;
    size_t index;
    henka_result result;

    if (out_info != NULL)
        memset(out_info, 0, sizeof(*out_info));
    if (manager == NULL || texture == NULL || resident_mip_count == 0U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (manager->texture_entries[index].texture == texture)
        {
            entry = &manager->texture_entries[index];
            break;
        }
    }
    if (entry == NULL || !entry->owns_texture || entry->metadata.fallback)
        return HENKA_ERROR_ASSET_SOURCE;
    if (entry->resident_gpu_bytes == 0U ||
        manager->texture_resident_bytes < entry->resident_gpu_bytes)
        return HENKA_ERROR_RENDERER;

    result = henka_assets_resolve_texture_source(
        manager, entry->source_root,
        entry->source_path,
        &resolved_path);
    if (result != HENKA_SUCCESS)
        return result;
    result = henka_texture_create_from_file_with_descriptor_and_mip_limit(
        manager->engine,
        resolved_path,
        &entry->descriptor,
        resident_mip_count,
        &replacement);
    henka_free(resolved_path);
    if (result != HENKA_SUCCESS)
        return result;

    memset(&replacement_info, 0, sizeof(replacement_info));
    if (henka_texture_get_info(replacement, &replacement_info) != HENKA_SUCCESS)
    {
        henka_texture_destroy(replacement);
        return HENKA_ERROR_RENDERER;
    }
    resident_without_old = manager->texture_resident_bytes - entry->resident_gpu_bytes;
    if ((manager->texture_residency_budget_bytes != 0U &&
            (replacement_info.resident_gpu_bytes > manager->texture_residency_budget_bytes ||
                resident_without_old >
                    manager->texture_residency_budget_bytes - replacement_info.resident_gpu_bytes)) ||
        resident_without_old > UINT64_MAX - replacement_info.resident_gpu_bytes)
    {
        if (manager->texture_budget_rejection_count < UINT32_MAX)
            ++manager->texture_budget_rejection_count;
        henka_assets_add_failed_texture_bytes(
            manager,
            replacement_info.resident_gpu_bytes);
        henka_texture_destroy(replacement);
        return HENKA_ERROR_LIMIT;
    }
    result = henka_texture_replace_owned_payload(entry->texture, replacement);
    if (result != HENKA_SUCCESS)
    {
        henka_assets_add_failed_texture_bytes(
            manager,
            replacement_info.resident_gpu_bytes);
        henka_texture_destroy(replacement);
        return result;
    }
    manager->texture_resident_bytes = resident_without_old + replacement_info.resident_gpu_bytes;
    if (UINT64_MAX - manager->texture_uploaded_bytes >= replacement_info.resident_gpu_bytes)
        manager->texture_uploaded_bytes += replacement_info.resident_gpu_bytes;
    entry->resident_gpu_bytes = replacement_info.resident_gpu_bytes;
    henka_asset_set_summary(
        &entry->metadata,
        "KTX2 texture residency changed transactionally by bounded top-mip upload.",
        "Background streaming and automatic policy eviction are not enabled.");
    if (out_info != NULL)
        *out_info = replacement_info;
    return HENKA_SUCCESS;
}

henka_result henka_assets_trim_texture_residency(
    henka_asset_manager* manager,
    uint64_t target_bytes,
    size_t max_evictions,
    size_t* out_evicted_textures)
{
    size_t evicted = 0U;

    if (out_evicted_textures != NULL)
        *out_evicted_textures = 0U;
    if (manager == NULL || target_bytes == 0U)
        return HENKA_ERROR_INVALID_ARGUMENT;

    while (manager->texture_resident_bytes > target_bytes &&
        (max_evictions == 0U || evicted < max_evictions))
    {
        size_t candidate = SIZE_MAX;
        uint64_t candidate_bytes = 0U;
        uint64_t candidate_last_used_frame = UINT64_MAX;
        size_t index;
        henka_texture_info candidate_info;
        henka_texture_info resident_info;
        henka_result result;

        for (index = 0U; index < manager->texture_count; ++index)
        {
            henka_asset_texture_entry* entry = &manager->texture_entries[index];
            henka_texture_info info;

            if (!entry->owns_texture || entry->metadata.fallback ||
                !henka_asset_texture_path_is_ktx2(entry->source_path) ||
                henka_texture_get_info(entry->texture, &info) != HENKA_SUCCESS ||
                info.resident_mip_count <= 1U ||
                (manager->texture_residency_frame_active && entry->residency_pinned))
            {
                continue;
            }
            if (candidate == SIZE_MAX ||
                entry->residency_last_used_frame < candidate_last_used_frame ||
                (entry->residency_last_used_frame == candidate_last_used_frame &&
                    entry->resident_gpu_bytes > candidate_bytes))
            {
                candidate = index;
                candidate_bytes = entry->resident_gpu_bytes;
                candidate_last_used_frame = entry->residency_last_used_frame;
            }
        }
        if (candidate == SIZE_MAX)
            break;

        memset(&candidate_info, 0, sizeof(candidate_info));
        result = henka_texture_get_info(
            manager->texture_entries[candidate].texture,
            &candidate_info);
        if (result == HENKA_SUCCESS)
        {
            result = henka_assets_set_texture_resident_mips(
                manager,
                manager->texture_entries[candidate].texture,
                1U,
                NULL);
        }
        if (result != HENKA_SUCCESS)
        {
            if (manager->texture_residency_trim_failure_count < UINT64_MAX)
                ++manager->texture_residency_trim_failure_count;
            break;
        }
        memset(&resident_info, 0, sizeof(resident_info));
        if (henka_texture_get_info(
                manager->texture_entries[candidate].texture,
                &resident_info) == HENKA_SUCCESS &&
            candidate_info.resident_gpu_bytes > resident_info.resident_gpu_bytes)
        {
            const uint64_t demoted_bytes =
                candidate_info.resident_gpu_bytes - resident_info.resident_gpu_bytes;
            if (UINT64_MAX - manager->texture_trimmed_bytes >= demoted_bytes)
                manager->texture_trimmed_bytes +=
                    demoted_bytes;
            else
                manager->texture_trimmed_bytes = UINT64_MAX;
            if (UINT64_MAX - manager->texture_demoted_bytes >= demoted_bytes)
                manager->texture_demoted_bytes +=
                    demoted_bytes;
            else
                manager->texture_demoted_bytes = UINT64_MAX;
        }
        if (manager->texture_residency_trim_count < UINT64_MAX)
            ++manager->texture_residency_trim_count;
        ++evicted;
    }

    if (out_evicted_textures != NULL)
        *out_evicted_textures = evicted;
    return manager->texture_resident_bytes <= target_bytes ? HENKA_SUCCESS : HENKA_ERROR_LIMIT;
}

henka_result henka_assets_enforce_texture_residency_budget(
    henka_asset_manager* manager,
    size_t max_evictions,
    size_t* out_evicted_textures)
{
    if (out_evicted_textures != NULL)
        *out_evicted_textures = 0U;
    if (manager == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (manager->texture_residency_budget_bytes == 0U)
        return HENKA_SUCCESS;
    return henka_assets_trim_texture_residency(
        manager,
        manager->texture_residency_budget_bytes,
        max_evictions,
        out_evicted_textures);
}

henka_result henka_assets_service_texture_residency(
    henka_asset_manager* manager,
    double work_budget_milliseconds,
    size_t* out_processed_requests,
    size_t* out_evicted_textures)
{
    henka_time_state timer;
    size_t processed_total = 0U;
    size_t evicted_total = 0U;
    henka_result result = HENKA_SUCCESS;
    bool requests_ready = true;
    bool trims_ready = true;

    if (out_processed_requests != NULL) *out_processed_requests = 0U;
    if (out_evicted_textures != NULL) *out_evicted_textures = 0U;
    if (manager == NULL || !isfinite(work_budget_milliseconds) ||
        work_budget_milliseconds <= 0.0)
        return HENKA_ERROR_INVALID_ARGUMENT;

    henka_time_reset(&timer);
    while (requests_ready || trims_ready)
    {
        size_t processed = 0U;
        size_t evicted = 0U;

        if (requests_ready)
        {
            result = henka_assets_process_texture_residency_requests(
                manager, 1U, &processed);
            if (result != HENKA_SUCCESS) break;
            processed_total += processed;
            requests_ready = processed != 0U;
        }
        if (trims_ready)
        {
            result = henka_assets_enforce_texture_residency_budget(
                manager, 1U, &evicted);
            evicted_total += evicted;
            if (result != HENKA_SUCCESS && result != HENKA_ERROR_LIMIT) break;
            trims_ready = evicted != 0U && result == HENKA_ERROR_LIMIT;
            result = HENKA_SUCCESS;
        }

        /* No busy waiting for an asynchronous completion or an unavailable
         * clock. A coarse or stalled timer conservatively yields this frame. */
        henka_time_tick(&timer);
        if ((processed == 0U && evicted == 0U) ||
            !isfinite(timer.total_seconds) || timer.delta_seconds <= 0.0 ||
            timer.total_seconds * 1000.0 >= work_budget_milliseconds)
            break;
    }

    if (out_processed_requests != NULL) *out_processed_requests = processed_total;
    if (out_evicted_textures != NULL) *out_evicted_textures = evicted_total;
    return result;
}

static henka_result henka_assets_build_mesh_candidate(
    henka_asset_manager* manager,
    const char* source_path,
    bool gltf,
    henka_mesh** out_mesh)
{
    char* resolved_path = NULL;
    henka_result result;

    if (manager == NULL || source_path == NULL || out_mesh == NULL || *out_mesh != NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;

    result = henka_assets_resolve_path(
        henka_engine_get_asset_base_path(manager->engine),
        source_path,
        &resolved_path);
    if (result != HENKA_SUCCESS)
        return result;

    result = gltf ?
        henka_mesh_create_from_gltf(manager->engine, resolved_path, out_mesh) :
        henka_mesh_create_from_obj(manager->engine, resolved_path, out_mesh);
    henka_free(resolved_path);
    return result;
}

static void henka_assets_replace_mesh_payload(
    henka_mesh* target,
    henka_mesh* replacement)
{
    henka_mesh previous;

    previous = *target;
    *target = *replacement;
    target->asset_manager_owned = true;
    *replacement = previous;
    replacement->asset_manager_owned = false;
    henka_mesh_destroy_owned(replacement);
}

static henka_result henka_assets_reload_mesh(
    henka_asset_manager* manager,
    const char* path,
    bool gltf,
    henka_mesh** out_mesh)
{
    char* key = NULL;
    henka_asset_mesh_entry* entry;
    henka_mesh* replacement = NULL;
    henka_result result;

    if (out_mesh != NULL)
        *out_mesh = NULL;
    if (manager == NULL || path == NULL || out_mesh == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;

    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
        return result;
    entry = henka_asset_manager_find_mesh_entry(manager, key);
    henka_free(key);
    if (entry == NULL || entry->mesh == NULL || entry->metadata.fallback ||
        !entry->owns_mesh || entry->source_path == NULL ||
        entry->source_is_gltf != gltf)
        return HENKA_ERROR_INVALID_ARGUMENT;

    result = henka_assets_build_mesh_candidate(
        manager, entry->source_path, gltf, &replacement);
    if (result != HENKA_SUCCESS)
        return result;

    henka_assets_replace_mesh_payload(entry->mesh, replacement);
    entry->metadata.loaded = true;
    entry->metadata.fallback = false;
    entry->metadata.reload_supported = true;
    henka_asset_set_summary(
        &entry->metadata,
        gltf ?
            "glTF mesh reloaded transactionally while preserving the borrowed mesh identity." :
            "OBJ mesh reloaded transactionally while preserving the borrowed mesh identity.",
        "");
    *out_mesh = entry->mesh;
    return HENKA_SUCCESS;
}

henka_result henka_assets_reload_obj_mesh(
    henka_asset_manager* manager,
    const char* path,
    henka_mesh** out_mesh)
{
    return henka_assets_reload_mesh(manager, path, false, out_mesh);
}

henka_result henka_assets_reload_gltf_mesh(
    henka_asset_manager* manager,
    const char* path,
    henka_mesh** out_mesh)
{
    return henka_assets_reload_mesh(manager, path, true, out_mesh);
}

henka_result henka_assets_load_obj_mesh(
    henka_asset_manager* manager,
    const char* path,
    henka_mesh** out_mesh)
{
    char* display_name;
    henka_asset_mesh_entry* existing_entry;
    char* key;
    char* resolved_path;
    char* source_path;
    henka_mesh* mesh;
    henka_result result;
    bool fallback_active = false;

    if (manager == NULL || path == NULL || out_mesh == NULL || *out_mesh != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    source_path = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_assets_normalize_source_path(path, &source_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        return result;
    }

    existing_entry = henka_asset_manager_find_mesh_entry(
        manager,
        key);
    if (existing_entry != NULL)
    {
        if (existing_entry->source_is_gltf)
        {
            henka_free(source_path);
            henka_free(key);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        *out_mesh = existing_entry->mesh;
        henka_free(source_path);
        henka_free(key);
        return HENKA_SUCCESS;
    }

    resolved_path = NULL;
    result = henka_assets_resolve_path(
        henka_engine_get_asset_base_path(manager->engine),
        source_path,
        &resolved_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        henka_free(source_path);
        return result;
    }

    mesh = NULL;
    result = henka_mesh_create_from_obj(
        manager->engine,
        resolved_path,
        &mesh);
    henka_free(resolved_path);
    if (result != HENKA_SUCCESS)
    {
        if (!henka_asset_mesh_load_failure_uses_fallback(result))
        {
            henka_free(key);
            henka_free(source_path);
            return result;
        }
        if (manager->fallback_mesh == NULL)
        {
            henka_free(key);
            henka_free(source_path);
            return result;
        }
        HENKA_LOG_ERROR(
            "Using path-specific fallback geometry because '%s' could not be loaded",
            source_path);
        result = henka_mesh_create_cube(manager->engine, &mesh);
        if (result != HENKA_SUCCESS)
        {
            henka_free(key);
            henka_free(source_path);
            return result;
        }
        fallback_active = true;
    }

    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_mesh_destroy(mesh);
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    if (manager->mesh_count == manager->mesh_capacity)
    {
        result = henka_asset_manager_grow_meshes(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_mesh_destroy(mesh);
            henka_free(display_name);
            henka_free(key);
            henka_free(source_path);
            return result;
        }
    }

    mesh->asset_manager_owned = true;

    manager->mesh_entries[manager->mesh_count].key = key;
    manager->mesh_entries[manager->mesh_count].source_path =
        source_path;
    manager->mesh_entries[manager->mesh_count].display_name =
        display_name;
    manager->mesh_entries[manager->mesh_count].mesh = mesh;
    manager->mesh_entries[manager->mesh_count].owns_mesh = true;
    manager->mesh_entries[manager->mesh_count].source_is_gltf = false;
    manager->mesh_entries[manager->mesh_count].metadata.type =
        HENKA_ASSET_TYPE_MESH;
    manager->mesh_entries[manager->mesh_count].metadata.source_path =
        source_path;
    manager->mesh_entries[manager->mesh_count].metadata.display_name =
        display_name;
    manager->mesh_entries[manager->mesh_count].metadata.loaded =
        !fallback_active;
    manager->mesh_entries[manager->mesh_count].metadata.fallback =
        fallback_active;
    manager->mesh_entries[manager->mesh_count].metadata.reload_supported = true;
    henka_asset_set_summary(
        &manager->mesh_entries[manager->mesh_count].metadata,
        fallback_active ?
            "Path-specific mesh fallback is active and can be retried without changing borrowed identity." :
            "Mesh loaded from the canonical asset path.",
        fallback_active ?
            "Mesh load failed and path-specific fallback geometry was used. Retry after fixing the source asset." :
            "");
    manager->mesh_count += 1U;
    *out_mesh = mesh;
    return HENKA_SUCCESS;
}

henka_result henka_assets_load_gltf_mesh(
    henka_asset_manager* manager,
    const char* path,
    henka_mesh** out_mesh)
{
    char* display_name;
    henka_asset_mesh_entry* existing_entry;
    char* key = NULL;
    char* resolved_path = NULL;
    char* source_path = NULL;
    henka_mesh* mesh = NULL;
    henka_result result;
    bool fallback_active = false;

    if (manager == NULL || path == NULL || out_mesh == NULL || *out_mesh != NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS) return result;
    result = henka_assets_normalize_source_path(path, &source_path);
    if (result != HENKA_SUCCESS) { henka_free(key); return result; }
    existing_entry = henka_asset_manager_find_mesh_entry(manager, key);
    if (existing_entry != NULL)
    {
        if (!existing_entry->source_is_gltf)
        {
            henka_free(source_path); henka_free(key);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        *out_mesh = existing_entry->mesh;
        henka_free(source_path); henka_free(key);
        return HENKA_SUCCESS;
    }
    result = henka_assets_resolve_path(henka_engine_get_asset_base_path(manager->engine), source_path, &resolved_path);
    if (result == HENKA_SUCCESS) result = henka_mesh_create_from_gltf(manager->engine, resolved_path, &mesh);
    henka_free(resolved_path);
    if (result != HENKA_SUCCESS)
    {
        if (!henka_asset_mesh_load_failure_uses_fallback(result))
        {
            henka_free(key);
            henka_free(source_path);
            return result;
        }
        if (manager->fallback_mesh == NULL)
        {
            henka_free(key);
            henka_free(source_path);
            return result;
        }
        HENKA_LOG_ERROR("Using path-specific fallback geometry because glTF '%s' could not be loaded", source_path);
        result = henka_mesh_create_cube(manager->engine, &mesh);
        if (result != HENKA_SUCCESS)
        {
            henka_free(key);
            henka_free(source_path);
            return result;
        }
        fallback_active = true;
    }
    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_mesh_destroy(mesh);
        henka_free(source_path); henka_free(key);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (manager->mesh_count == manager->mesh_capacity)
    {
        result = henka_asset_manager_grow_meshes(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_mesh_destroy(mesh);
            henka_free(display_name); henka_free(source_path); henka_free(key);
            return result;
        }
    }
    mesh->asset_manager_owned = true;
    manager->mesh_entries[manager->mesh_count].key = key;
    manager->mesh_entries[manager->mesh_count].source_path = source_path;
    manager->mesh_entries[manager->mesh_count].display_name = display_name;
    manager->mesh_entries[manager->mesh_count].mesh = mesh;
    manager->mesh_entries[manager->mesh_count].owns_mesh = true;
    manager->mesh_entries[manager->mesh_count].source_is_gltf = true;
    manager->mesh_entries[manager->mesh_count].metadata.type = HENKA_ASSET_TYPE_MESH;
    manager->mesh_entries[manager->mesh_count].metadata.source_path = source_path;
    manager->mesh_entries[manager->mesh_count].metadata.display_name = display_name;
    manager->mesh_entries[manager->mesh_count].metadata.loaded = !fallback_active;
    manager->mesh_entries[manager->mesh_count].metadata.fallback = fallback_active;
    manager->mesh_entries[manager->mesh_count].metadata.reload_supported = true;
    henka_asset_set_summary(&manager->mesh_entries[manager->mesh_count].metadata,
        fallback_active ? "Path-specific glTF mesh fallback is active and can be retried without changing borrowed identity." : "glTF mesh loaded from the canonical asset path.",
        fallback_active ? "glTF mesh load failed and path-specific fallback geometry was used. Retry after fixing the source asset." : "");
    manager->mesh_count += 1U;
    *out_mesh = mesh;
    return HENKA_SUCCESS;
}

static henka_result henka_assets_resolve_material_uri(
    const char* material_path,
    const char* uri,
    char** out_path)
{
    const char* separator;
    size_t directory_length;
    char* directory;
    henka_result result;

    if (out_path != NULL) *out_path = NULL;
    if (material_path == NULL || uri == NULL || out_path == NULL || uri[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    separator = strrchr(material_path, '/');
    directory_length = separator == NULL ? 0U : (size_t)(separator - material_path);
    directory = henka_malloc(directory_length + 1U);
    if (directory == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    if (directory_length > 0U) memcpy(directory, material_path, directory_length);
    directory[directory_length] = '\0';
    result = henka_assets_resolve_path(directory, uri, out_path);
    henka_free(directory);
    return result;
}

static henka_result henka_assets_resolve_gltf_material_texture(
    henka_asset_manager* manager,
    const char* material_path,
    const char* uri,
    henka_texture_descriptor descriptor,
    henka_texture** out_texture)
{
    char* resolved_path = NULL;
    henka_result result;

    if (out_texture != NULL) *out_texture = NULL;
    if (uri == NULL) return HENKA_SUCCESS;
    result = henka_assets_resolve_material_uri(material_path, uri, &resolved_path);
    if (result == HENKA_SUCCESS)
    {
        result = henka_assets_load_texture_with_descriptor(manager, resolved_path, &descriptor, out_texture);
    }
    henka_free(resolved_path);
    return result;
}

static henka_result henka_assets_create_embedded_texture(
    henka_engine* engine,
    const unsigned char* data,
    size_t data_size,
    const henka_texture_descriptor* descriptor,
    henka_texture** out_texture)
{
    static const unsigned char ktx2_identifier[12] =
        {0xABU, 0x4BU, 0x54U, 0x58U, 0x20U, 0x32U, 0x30U, 0xBBU, 0x0DU, 0x0AU, 0x1AU, 0x0AU};
    int width;
    int height;
    int source_channels;
    int channels;
    size_t decoded_bytes;
    float* hdr_pixels;
    stbi_uc* pixels;
    henka_texture_descriptor hdr_descriptor;
    henka_result result;

    if (out_texture != NULL) *out_texture = NULL;
    if (engine == NULL || data == NULL || data_size == 0U || data_size > HENKA_MAX_TEXTURE_ENCODED_BYTES ||
        data_size > (size_t)INT_MAX || descriptor == NULL || out_texture == NULL ||
        henka_texture_descriptor_validate(descriptor) != HENKA_SUCCESS) return HENKA_ERROR_ASSET_SOURCE;
    if (data_size >= sizeof(ktx2_identifier) && memcmp(data, ktx2_identifier, sizeof(ktx2_identifier)) == 0)
        return henka_texture_create_from_ktx2_memory(engine, data, data_size, descriptor, out_texture);
    if (!stbi_info_from_memory(data, (int)data_size, &width, &height, &source_channels) || width <= 0 || height <= 0)
        return HENKA_ERROR_ASSET_SOURCE;
    if (stbi_is_hdr_from_memory(data, (int)data_size))
    {
        if (!henka_checked_size_multiply((size_t)width, (size_t)height, &decoded_bytes) ||
            !henka_checked_size_multiply(decoded_bytes, 4U * sizeof(float), &decoded_bytes)) return HENKA_ERROR_ASSET_SOURCE;
        hdr_pixels = stbi_loadf_from_memory(data, (int)data_size, &width, &height, &channels, STBI_rgb_alpha);
        if (hdr_pixels == NULL || channels != source_channels ||
            !henka_checked_size_multiply((size_t)width, (size_t)height, &decoded_bytes) ||
            !henka_checked_size_multiply(decoded_bytes, 4U * sizeof(float), &decoded_bytes))
        {
            stbi_image_free(hdr_pixels);
            return HENKA_ERROR_ASSET_SOURCE;
        }
        for (size_t index = 0U; index < decoded_bytes / sizeof(float); ++index)
            if (!isfinite(hdr_pixels[index]) || hdr_pixels[index] < 0.0f)
            {
                stbi_image_free(hdr_pixels);
                return HENKA_ERROR_ASSET_SOURCE;
            }
        hdr_descriptor = *descriptor;
        hdr_descriptor.color_space = HENKA_TEXTURE_COLOR_SPACE_LINEAR;
        result = henka_texture_create_from_rgba32f_with_descriptor(
            engine, width, height, hdr_pixels, &hdr_descriptor, out_texture);
        stbi_image_free(hdr_pixels);
        if (result == HENKA_SUCCESS)
        {
            (*out_texture)->source_byte_size = data_size;
            (*out_texture)->original_channel_count = source_channels;
            (*out_texture)->source_class = HENKA_TEXTURE_SOURCE_CLASS_HDR;
            (*out_texture)->descriptor = hdr_descriptor;
            (*out_texture)->content_revision = 1U;
        }
        return result;
    }
    if (stbi_is_16_bit_from_memory(data, (int)data_size) || !henka_checked_rgba8_size(width, height, &decoded_bytes))
        return HENKA_ERROR_ASSET_SOURCE;
    pixels = stbi_load_from_memory(data, (int)data_size, &width, &height, &channels, STBI_rgb_alpha);
    if (pixels == NULL || channels != source_channels || !henka_checked_rgba8_size(width, height, &decoded_bytes))
    {
        stbi_image_free(pixels);
        return HENKA_ERROR_ASSET_SOURCE;
    }
    result = henka_texture_create_from_rgba8_with_descriptor(
        engine, width, height, pixels, descriptor, out_texture);
    stbi_image_free(pixels);
    if (result == HENKA_SUCCESS)
    {
        (*out_texture)->source_byte_size = data_size;
        (*out_texture)->original_channel_count = source_channels;
    }
    return result;
}

static uint32_t henka_assets_embedded_texture_hash(
    const unsigned char* data,
    size_t data_size)
{
    uint32_t hash = 2166136261U;
    size_t index;
    for (index = 0U; index < data_size; ++index)
    {
        hash ^= data[index];
        hash *= 16777619U;
    }
    return hash;
}

static henka_result henka_assets_load_embedded_texture(
    henka_asset_manager* manager,
    const char* source_path,
    const unsigned char* data,
    size_t data_size,
    const henka_texture_descriptor* descriptor,
    henka_texture** out_texture)
{
    char identity[HENKA_MAX_ASSET_PATH_BYTES];
    char* key = NULL;
    char* normalized_source = NULL;
    char* display_name = NULL;
    henka_asset_texture_entry* existing;
    henka_texture* texture = NULL;
    bool fallback = false;
    int written;
    henka_result result;

    if (out_texture != NULL) *out_texture = NULL;
    if (manager == NULL || source_path == NULL || data == NULL || data_size == 0U || descriptor == NULL || out_texture == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    written = snprintf(identity, sizeof(identity), "%s#embedded-%08x", source_path,
        (unsigned int)henka_assets_embedded_texture_hash(data, data_size));
    if (written < 0 || (size_t)written >= sizeof(identity)) return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_make_texture_cache_key(identity, descriptor, &key);
    if (result != HENKA_SUCCESS) return result;
    existing = henka_asset_manager_find_texture_entry(manager, key);
    if (existing != NULL)
    {
        *out_texture = existing->texture;
        henka_free(key);
        return HENKA_SUCCESS;
    }
    result = henka_assets_normalize_source_path(identity, &normalized_source);
    if (result != HENKA_SUCCESS) { henka_free(key); return result; }
    result = henka_assets_create_embedded_texture(manager->engine, data, data_size, descriptor, &texture);
    if (result == HENKA_ERROR_ASSET_SOURCE)
    {
        result = henka_texture_create_borrowed_alias(
            henka_asset_manager_get_texture_fallback(manager, descriptor->usage), &texture);
        fallback = true;
    }
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        henka_free(normalized_source);
        return result;
    }
    display_name = henka_asset_copy_display_name(normalized_source);
    if (display_name == NULL)
    {
        henka_texture_destroy(texture);
        henka_free(key);
        henka_free(normalized_source);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (manager->texture_count == manager->texture_capacity)
    {
        result = henka_asset_manager_grow_textures(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_texture_destroy(texture);
            henka_free(display_name);
            henka_free(key);
            henka_free(normalized_source);
            return result;
        }
    }
    manager->texture_entries[manager->texture_count] = (henka_asset_texture_entry){0};
    texture->asset_manager_owned = true;
    texture->fallback_alias = fallback;
    manager->texture_entries[manager->texture_count].key = key;
    manager->texture_entries[manager->texture_count].source_path = normalized_source;
    manager->texture_entries[manager->texture_count].display_name = display_name;
    manager->texture_entries[manager->texture_count].texture = texture;
    manager->texture_entries[manager->texture_count].owns_texture = true;
    manager->texture_entries[manager->texture_count].descriptor = *descriptor;
    manager->texture_entries[manager->texture_count].metadata.type = HENKA_ASSET_TYPE_TEXTURE;
    manager->texture_entries[manager->texture_count].metadata.source_path = normalized_source;
    manager->texture_entries[manager->texture_count].metadata.display_name = display_name;
    manager->texture_entries[manager->texture_count].metadata.loaded = !fallback;
    manager->texture_entries[manager->texture_count].metadata.fallback = fallback;
    /* Embedded bytes have no independently addressable file source. The
     * manager's texture retry API accepts filesystem-backed source paths, so
     * advertising this synthetic identity as reloadable would expose a Retry
     * action that cannot recover the embedded payload. */
    manager->texture_entries[manager->texture_count].metadata.reload_supported = false;
    manager->texture_entries[manager->texture_count].metadata.has_texture_descriptor = true;
    manager->texture_entries[manager->texture_count].metadata.texture_descriptor = *descriptor;
    henka_asset_set_summary(&manager->texture_entries[manager->texture_count].metadata,
        fallback ? "Embedded image fallback is active." : "Embedded glTF image is manager-owned and cached by content identity.",
        fallback ? "Embedded image decode failed; the semantic fallback remains active." : "");
    manager->texture_count += 1U;
    *out_texture = texture;
    return HENKA_SUCCESS;
}

static henka_result henka_assets_resolve_gltf_material_texture_source(
    henka_asset_manager* manager,
    const char* source_path,
    const char* uri,
    const unsigned char* embedded_data,
    size_t embedded_size,
    henka_texture_descriptor descriptor,
    henka_texture** out_texture)
{
    if (embedded_data != NULL && embedded_size > 0U)
        return henka_assets_load_embedded_texture(
            manager, source_path, embedded_data, embedded_size, &descriptor, out_texture);
    return henka_assets_resolve_gltf_material_texture(
        manager, source_path, uri, descriptor, out_texture);
}

static void henka_assets_rollback_texture_transaction(
    henka_asset_manager* manager,
    size_t initial_texture_count,
    uint64_t initial_resident_bytes,
    uint64_t initial_uploaded_bytes)
{
    size_t index;

    if (manager == NULL || manager->texture_entries == NULL ||
        initial_texture_count > manager->texture_count)
    {
        return;
    }
    for (index = initial_texture_count; index < manager->texture_count; ++index)
    {
        henka_asset_texture_entry* entry = &manager->texture_entries[index];
        if (entry->owns_texture)
        {
            henka_texture_destroy_owned(entry->texture);
        }
        henka_free(entry->key);
        henka_free(entry->source_path);
        henka_free(entry->source_root);
        henka_free(entry->display_name);
        memset(entry, 0, sizeof(*entry));
    }
    manager->texture_count = initial_texture_count;
    manager->texture_resident_bytes = initial_resident_bytes;
    manager->texture_uploaded_bytes = initial_uploaded_bytes;
}

static henka_result henka_assets_resolve_gltf_material_source(
    henka_asset_manager* manager,
    const char* source_path,
    henka_shader* shader,
    const henka_model_material_source* source,
    henka_material* out_material)
{
    henka_material candidate;
    henka_texture_descriptor descriptor;
    henka_result result;
    size_t initial_texture_count;
    uint64_t initial_resident_bytes;
    uint64_t initial_uploaded_bytes;

    if (out_material != NULL) *out_material = henka_material_default();
    if (manager == NULL || source_path == NULL || shader == NULL || source == NULL || out_material == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    initial_texture_count = manager->texture_count;
    initial_resident_bytes = manager->texture_resident_bytes;
    initial_uploaded_bytes = manager->texture_uploaded_bytes;
    candidate = source->material;
    candidate.shader = shader;
    candidate.name = "glTF Material";
    candidate.base_color_texture = NULL;
    candidate.normal_texture = NULL;
    candidate.metallic_roughness_texture = NULL;
    candidate.occlusion_texture = NULL;
    candidate.emissive_texture = NULL;
    candidate.transmission_texture = NULL;
    candidate.thickness_texture = NULL;
    candidate.use_texture = false;

    descriptor = henka_texture_descriptor_default_color();
    result = henka_assets_resolve_gltf_material_texture_source(
        manager, source_path, source->base_color_uri, source->base_color_embedded_data,
        source->base_color_embedded_size, descriptor, &candidate.base_color_texture);
    if (result == HENKA_SUCCESS && candidate.base_color_texture != NULL) candidate.use_texture = true;
    descriptor = henka_texture_descriptor_default_normal();
    if (result == HENKA_SUCCESS) result = henka_assets_resolve_gltf_material_texture_source(
        manager, source_path, source->normal_uri, source->normal_embedded_data,
        source->normal_embedded_size, descriptor, &candidate.normal_texture);
    descriptor = henka_texture_descriptor_default_data();
    descriptor.usage = HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS;
    if (result == HENKA_SUCCESS) result = henka_assets_resolve_gltf_material_texture_source(
        manager, source_path, source->metallic_roughness_uri, source->metallic_roughness_embedded_data,
        source->metallic_roughness_embedded_size, descriptor, &candidate.metallic_roughness_texture);
    descriptor = henka_texture_descriptor_default_data();
    descriptor.usage = HENKA_TEXTURE_USAGE_OCCLUSION;
    if (result == HENKA_SUCCESS) result = henka_assets_resolve_gltf_material_texture_source(
        manager, source_path, source->occlusion_uri, source->occlusion_embedded_data,
        source->occlusion_embedded_size, descriptor, &candidate.occlusion_texture);
    descriptor = henka_texture_descriptor_default_color();
    descriptor.usage = HENKA_TEXTURE_USAGE_EMISSIVE;
    if (result == HENKA_SUCCESS) result = henka_assets_resolve_gltf_material_texture_source(
        manager, source_path, source->emissive_uri, source->emissive_embedded_data,
        source->emissive_embedded_size, descriptor, &candidate.emissive_texture);
    descriptor = henka_texture_descriptor_default_data();
    if (result == HENKA_SUCCESS) result = henka_assets_resolve_gltf_material_texture_source(
        manager, source_path, source->transmission_uri, source->transmission_embedded_data,
        source->transmission_embedded_size, descriptor, &candidate.transmission_texture);
    descriptor = henka_texture_descriptor_default_data();
    if (result == HENKA_SUCCESS) result = henka_assets_resolve_gltf_material_texture_source(
        manager, source_path, source->thickness_uri, source->thickness_embedded_data,
        source->thickness_embedded_size, descriptor, &candidate.thickness_texture);
    if (result == HENKA_SUCCESS) result = henka_material_validate(&candidate);
    if (result == HENKA_SUCCESS) *out_material = candidate;
    else henka_assets_rollback_texture_transaction(
        manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
    return result;
}

static henka_result henka_assets_build_gltf_material_instance(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* shader,
    henka_material* out_material)
{
    char* source_path = NULL;
    char* resolved_path = NULL;
    henka_model_data model;
    henka_material candidate;
    henka_result result;

    if (out_material != NULL) *out_material = henka_material_default();
    if (manager == NULL || path == NULL || shader == NULL || out_material == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(&model, 0, sizeof(model));
    result = henka_assets_normalize_source_path(path, &source_path);
    if (result != HENKA_SUCCESS) return result;
    result = henka_assets_resolve_path(
        henka_engine_get_asset_base_path(manager->engine), source_path, &resolved_path);
    if (result == HENKA_SUCCESS) result = henka_model_data_load_gltf(resolved_path, &model);
    henka_free(resolved_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(source_path);
        return result;
    }

    if (model.has_material) result = henka_assets_resolve_gltf_material_source(
        manager, source_path, shader, &model.material_source, &candidate);
    else
    {
        candidate = henka_gltf_material_default();
        candidate.shader = shader;
        result = henka_material_validate(&candidate);
    }
    if (result == HENKA_SUCCESS) *out_material = candidate;
    henka_model_data_destroy(&model);
    henka_free(source_path);
    return result;
}

henka_result henka_assets_load_gltf_material_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* shader,
    henka_material_asset** out_asset)
{
    char* key = NULL;
    char* source_path = NULL;
    char* display_name = NULL;
    henka_material_asset* asset = NULL;
    henka_material candidate;
    henka_result result;

    if (manager == NULL || path == NULL || shader == NULL || out_asset == NULL || *out_asset != NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS) return result;
    result = henka_assets_normalize_source_path(path, &source_path);
    if (result != HENKA_SUCCESS) { henka_free(key); return result; }
    asset = henka_asset_manager_find_material_entry(manager, key);
    if (asset != NULL)
    {
        if (asset->source_kind != HENKA_MATERIAL_ASSET_SOURCE_GLTF ||
            asset->material.shader != shader)
        {
            henka_free(key);
            henka_free(source_path);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        *out_asset = asset;
        henka_free(key);
        henka_free(source_path);
        return HENKA_SUCCESS;
    }

    result = henka_assets_build_gltf_material_instance(manager, source_path, shader, &candidate);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        henka_free(source_path);
        return result;
    }
    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    asset = henka_calloc(1U, sizeof(*asset));
    if (asset == NULL)
    {
        henka_free(display_name);
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (manager->material_count == manager->material_capacity)
    {
        result = henka_asset_manager_grow_materials(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_free(asset);
            henka_free(display_name);
            henka_free(key);
            henka_free(source_path);
            return result;
        }
    }
    asset->key = key;
    asset->source_path = source_path;
    asset->display_name = display_name;
    asset->material = candidate;
    asset->source_kind = HENKA_MATERIAL_ASSET_SOURCE_GLTF;
    asset->revision = 1U;
    asset->metadata.type = HENKA_ASSET_TYPE_MATERIAL;
    asset->metadata.source_path = asset->source_path;
    asset->metadata.display_name = asset->display_name;
    asset->metadata.loaded = true;
    asset->metadata.fallback = false;
    asset->metadata.reload_supported = true;
    henka_asset_set_summary(&asset->metadata,
        "glTF material asset loaded through the shared material and texture dependency path.",
        "");
    manager->material_entries[manager->material_count++] = asset;
    *out_asset = asset;
    return HENKA_SUCCESS;
}

static bool henka_assets_material_path_has_extension(const char* path)
{
    size_t path_length;
    static const char extension[] = ".material";
    size_t index;

    if (path == NULL)
    {
        return false;
    }
    path_length = strlen(path);
    if (path_length < sizeof(extension) - 1U)
    {
        return false;
    }
    for (index = 0U; index < sizeof(extension) - 1U; ++index)
    {
        const unsigned char actual = (unsigned char)path[
            path_length - (sizeof(extension) - 1U) + index];
        const unsigned char expected = (unsigned char)extension[index];
        if (tolower(actual) != expected)
        {
            return false;
        }
    }
    return true;
}

static bool henka_assets_resolved_paths_equal(
    const char* left,
    const char* right)
{
    if (left == NULL || right == NULL)
    {
        return false;
    }
#if defined(_WIN32)
    return _stricmp(left, right) == 0;
#else
    return strcmp(left, right) == 0;
#endif
}

bool henka_assets_is_builtin_neutral_thin_glass_shader(
    const henka_asset_manager* manager, const henka_shader* shader)
{
    if (!manager || !shader) return false;
    for (size_t i=0U;i<manager->shader_count;++i)
    {
        const henka_asset_shader_entry* entry=&manager->shader_entries[i];
        if (entry->shader==shader && entry->contract_type==HENKA_SHADER_CONTRACT_MATERIAL &&
            entry->contract_version==3U && entry->metadata.loaded && !entry->metadata.fallback &&
            entry->source_path && !strcmp(entry->source_path,
                "assets/shaders/basic_lit.vert + assets/shaders/basic_lit.frag"))
            return true;
    }
    return false;
}

henka_result henka_assets_load_builtin_native_material_template(
    henka_asset_manager* manager, henka_material_type type, henka_material* out_material)
{
    if (!manager || !out_material) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_material candidate=type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS
        ? henka_material_neutral_thin_glass_default() : henka_material_default();
    henka_shader_contract_desc contract=henka_shader_contract_desc_default(HENKA_SHADER_CONTRACT_MATERIAL);
    if (type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS) contract.version=3U;
    henka_result r=henka_assets_load_shader_with_contract(manager,
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&contract,&candidate.shader);
    if (r==HENKA_SUCCESS) *out_material=candidate;
    return r;
}

henka_result henka_assets_decode_native_material_settings_in_root(
    henka_asset_manager* manager,const char* root,const henka_settings* settings,
    const henka_material* material_template,henka_material* out_material)
{
    if (!manager || !settings || !material_template || !out_material) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t initial_count=manager->texture_count;
    const uint64_t initial_resident=manager->texture_resident_bytes;
    const uint64_t initial_uploaded=manager->texture_uploaded_bytes;
    henka_material candidate={0};
    henka_result result=henka_material_asset_settings_decode(manager,root,settings,material_template,&candidate);
    henka_settings* canonical=NULL;
    if (result==HENKA_SUCCESS) result=henka_assets_encode_native_material_settings(manager,&candidate,&canonical);
    if (result==HENKA_SUCCESS && !henka_settings_equal(settings,canonical)) result=HENKA_ERROR_ASSET_SOURCE;
    henka_settings_destroy(canonical);
    if (result!=HENKA_SUCCESS) henka_assets_rollback_texture_transaction(manager,initial_count,initial_resident,initial_uploaded);
    else *out_material=candidate;
    return result;
}

henka_result henka_assets_decode_native_material_settings(
    henka_asset_manager* manager,const henka_settings* settings,
    const henka_material* material_template,henka_material* out_material)
{
    return henka_assets_decode_native_material_settings_in_root(manager,NULL,settings,material_template,out_material);
}

henka_result henka_assets_save_native_material_file(
    henka_asset_manager* manager,
    const char* root_path,
    const char* path,
    const henka_material* material)
{
    char* source_path = NULL;
    char* resolved_path = NULL;
    henka_result result;

    if (manager == NULL || manager->engine == NULL || root_path == NULL ||
        path == NULL || material == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_assets_validate_project_material_texture_sources(manager, root_path, material);
    if (result == HENKA_SUCCESS)
        result = henka_assets_normalize_source_path(path, &source_path);
    if (result == HENKA_SUCCESS &&
        !henka_assets_material_path_has_extension(source_path))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_path_resolve_confined(root_path, source_path, &resolved_path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_material_asset_file_save(manager, resolved_path, material);
    }
    henka_free(resolved_path);
    henka_free(source_path);
    return result;
}

static henka_result henka_assets_load_native_material_asset_internal(
    henka_asset_manager* manager,
    const char* root_path,
    const char* path,
    const henka_material* material_template,
    henka_material_asset** out_asset)
{
    char* key = NULL;
    char* source_path = NULL;
    char* resolved_path = NULL;
    char* display_name = NULL;
    henka_material_asset* asset;
    henka_material candidate;
    henka_result result;
    size_t initial_texture_count;
    uint64_t initial_resident_bytes;
    uint64_t initial_uploaded_bytes;

    if (manager == NULL || manager->engine == NULL || root_path == NULL ||
        path == NULL || (material_template != NULL &&
        material_template->shader == NULL) || out_asset == NULL || *out_asset != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_assets_make_canonical_key(path, &key);
    if (result == HENKA_SUCCESS)
    {
        result = henka_assets_normalize_source_path(path, &source_path);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        henka_free(source_path);
        return result;
    }
    if (!henka_assets_material_path_has_extension(source_path))
    {
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_path_resolve_confined(root_path, source_path, &resolved_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        henka_free(source_path);
        henka_free(resolved_path);
        return result;
    }

    asset = henka_asset_manager_find_material_entry(manager, key);
    if (asset != NULL)
    {
        henka_material builtin_template;
        henka_result template_result = HENKA_SUCCESS;
        if (material_template == NULL)
        {
            template_result = henka_assets_load_builtin_native_material_template(
                manager, asset->material.type, &builtin_template);
            material_template = &builtin_template;
        }
        const bool same_native_source =
            template_result == HENKA_SUCCESS &&
            asset->source_kind == HENKA_MATERIAL_ASSET_SOURCE_NATIVE &&
            asset->material.shader == material_template->shader &&
            (henka_assets_resolved_paths_equal(asset->resolved_path, resolved_path) ||
             henka_assets_same_source_directory(asset->source_root, root_path));
        henka_free(key);
        henka_free(source_path);
        henka_free(resolved_path);
        if (!same_native_source)
        {
            return template_result==HENKA_SUCCESS ? HENKA_ERROR_INVALID_ARGUMENT : template_result;
        }
        *out_asset = asset;
        return HENKA_SUCCESS;
    }

    initial_texture_count = manager->texture_count;
    initial_resident_bytes = manager->texture_resident_bytes;
    initial_uploaded_bytes = manager->texture_uploaded_bytes;
    result = henka_material_asset_file_load(
        manager, root_path, resolved_path, material_template, &candidate);
    if (result != HENKA_SUCCESS)
    {
        henka_assets_rollback_texture_transaction(
            manager,
            initial_texture_count,
            initial_resident_bytes,
            initial_uploaded_bytes);
        henka_free(key);
        henka_free(source_path);
        henka_free(resolved_path);
        return result;
    }
    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_assets_rollback_texture_transaction(
            manager,
            initial_texture_count,
            initial_resident_bytes,
            initial_uploaded_bytes);
        henka_free(key);
        henka_free(source_path);
        henka_free(resolved_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    asset = henka_calloc(1U, sizeof(*asset));
    if (asset == NULL)
    {
        henka_assets_rollback_texture_transaction(
            manager,
            initial_texture_count,
            initial_resident_bytes,
            initial_uploaded_bytes);
        henka_free(display_name);
        henka_free(key);
        henka_free(source_path);
        henka_free(resolved_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (manager->material_count == manager->material_capacity)
    {
        result = henka_asset_manager_grow_materials(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_assets_rollback_texture_transaction(
                manager,
                initial_texture_count,
                initial_resident_bytes,
                initial_uploaded_bytes);
            henka_free(asset);
            henka_free(display_name);
            henka_free(key);
            henka_free(source_path);
            henka_free(resolved_path);
            return result;
        }
    }
    asset->source_root = henka_duplicate_string(root_path);
    if (asset->source_root == NULL)
    {
        henka_assets_rollback_texture_transaction(manager, initial_texture_count,
            initial_resident_bytes, initial_uploaded_bytes);
        henka_free(asset);
        henka_free(display_name);
        henka_free(key);
        henka_free(source_path);
        henka_free(resolved_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    asset->key = key;
    asset->source_path = source_path;
    asset->resolved_path = resolved_path;
    asset->display_name = display_name;
    asset->material = candidate;
    asset->source_kind = HENKA_MATERIAL_ASSET_SOURCE_NATIVE;
    asset->revision = 1U;
    asset->metadata.type = HENKA_ASSET_TYPE_MATERIAL;
    asset->metadata.source_path = asset->source_path;
    asset->metadata.display_name = asset->display_name;
    asset->metadata.loaded = true;
    asset->metadata.fallback = false;
    asset->metadata.reload_supported = true;
    henka_asset_set_summary(
        &asset->metadata,
        "Native material file loaded through the shared manager and texture dependency path.",
        "");
    manager->material_entries[manager->material_count++] = asset;
    *out_asset = asset;
    return HENKA_SUCCESS;
}

henka_result henka_assets_load_native_material_asset(
    henka_asset_manager* manager, const char* root_path, const char* path,
    const henka_material* material_template, henka_material_asset** out_asset)
{
    if (!material_template) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_assets_load_native_material_asset_internal(
        manager,root_path,path,material_template,out_asset);
}

henka_result henka_assets_load_native_material_asset_builtin(
    henka_asset_manager* manager, const char* root_path, const char* path,
    henka_material_asset** out_asset)
{
    return henka_assets_load_native_material_asset_internal(
        manager,root_path,path,NULL,out_asset);
}

henka_result henka_assets_adopt_runtime_material(
    henka_asset_manager* manager,
    const char* identity,
    const henka_material* material,
    henka_material_asset** out_asset)
{
    char* key = NULL;
    char* source_path = NULL;
    char* display_name = NULL;
    henka_material_asset* asset = NULL;
    henka_result result;

    if (manager == NULL || identity == NULL || material == NULL || out_asset == NULL || *out_asset != NULL ||
        henka_material_validate(material) != HENKA_SUCCESS ||
        !henka_asset_manager_owns_material_dependencies(manager, material))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_assets_make_canonical_key(identity, &key);
    if (result != HENKA_SUCCESS) return result;
    result = henka_assets_normalize_source_path(identity, &source_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        return result;
    }
    if (henka_asset_manager_find_material_entry(manager, key) != NULL)
    {
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    asset = henka_calloc(1U, sizeof(*asset));
    if (asset == NULL)
    {
        henka_free(display_name);
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    /* Scene material names are borrowed by the input and may be freed when
     * that entity changes material. A runtime definition outlives the entity. */
    if (material->name)
    {
        asset->owned_runtime_name=henka_duplicate_string(material->name);
        if (!asset->owned_runtime_name)
        {
            henka_free(asset);henka_free(display_name);henka_free(key);henka_free(source_path);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
    }
    if (manager->material_count == manager->material_capacity)
    {
        result = henka_asset_manager_grow_materials(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_free(asset->owned_runtime_name);
            henka_free(asset);
            henka_free(display_name);
            henka_free(key);
            henka_free(source_path);
            return result;
        }
    }
    asset->key = key;
    asset->source_path = source_path;
    asset->display_name = display_name;
    asset->material = *material;
    asset->material.name=asset->owned_runtime_name;
    asset->source_kind = HENKA_MATERIAL_ASSET_SOURCE_RUNTIME;
    asset->revision = 1U;
    asset->metadata.type = HENKA_ASSET_TYPE_MATERIAL;
    asset->metadata.source_path = asset->source_path;
    asset->metadata.display_name = asset->display_name;
    asset->metadata.loaded = true;
    asset->metadata.fallback = false;
    asset->metadata.reload_supported = false;
    henka_asset_set_summary(
        &asset->metadata,
        "Runtime material definition adopted under a stable manager-owned identity.",
        "Runtime material definitions have no source-file reload path.");
    manager->material_entries[manager->material_count++] = asset;
    *out_asset = asset;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_material_asset_material(
    const henka_material_asset* asset,
    henka_material* out_material)
{
    if (out_material != NULL) *out_material = henka_material_default();
    if (asset == NULL || out_material == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_material = asset->material;
    return HENKA_SUCCESS;
}

#define HENKA_MATERIAL_OVERRIDE_METALLIC (UINT32_C(1) << 0)
#define HENKA_MATERIAL_OVERRIDE_ROUGHNESS (UINT32_C(1) << 1)
#define HENKA_MATERIAL_OVERRIDE_SPECULAR_FACTOR (UINT32_C(1) << 2)
#define HENKA_MATERIAL_OVERRIDE_IOR (UINT32_C(1) << 3)
#define HENKA_MATERIAL_OVERRIDE_TRANSMISSION (UINT32_C(1) << 4)
#define HENKA_MATERIAL_OVERRIDE_NORMAL_SCALE (UINT32_C(1) << 5)
#define HENKA_MATERIAL_OVERRIDE_OCCLUSION_STRENGTH (UINT32_C(1) << 6)
#define HENKA_MATERIAL_OVERRIDE_EMISSIVE_STRENGTH (UINT32_C(1) << 7)
#define HENKA_MATERIAL_OVERRIDE_CLEARCOAT (UINT32_C(1) << 8)
#define HENKA_MATERIAL_OVERRIDE_CLEARCOAT_ROUGHNESS (UINT32_C(1) << 9)
#define HENKA_MATERIAL_OVERRIDE_ALPHA_CUTOFF (UINT32_C(1) << 10)
#define HENKA_MATERIAL_OVERRIDE_SHEEN_ROUGHNESS (UINT32_C(1) << 11)
#define HENKA_MATERIAL_OVERRIDE_BASE_COLOR (UINT32_C(1) << 12)
#define HENKA_MATERIAL_OVERRIDE_EMISSIVE_COLOR (UINT32_C(1) << 13)
#define HENKA_MATERIAL_OVERRIDE_SPECULAR_COLOR (UINT32_C(1) << 14)
#define HENKA_MATERIAL_OVERRIDE_SHEEN_COLOR (UINT32_C(1) << 15)
#define HENKA_MATERIAL_OVERRIDE_USE_LIGHTING (UINT32_C(1) << 16)
#define HENKA_MATERIAL_OVERRIDE_DEPTH_TEST (UINT32_C(1) << 17)
#define HENKA_MATERIAL_OVERRIDE_DOUBLE_SIDED (UINT32_C(1) << 18)
#define HENKA_MATERIAL_OVERRIDE_CAST_SHADOWS (UINT32_C(1) << 19)
#define HENKA_MATERIAL_OVERRIDE_RECEIVE_SHADOWS (UINT32_C(1) << 20)
#define HENKA_MATERIAL_OVERRIDE_ALPHA_MODE (UINT32_C(1) << 21)
#define HENKA_MATERIAL_OVERRIDE_THICKNESS (UINT32_C(1) << 22)
#define HENKA_MATERIAL_OVERRIDE_ATTENUATION_DISTANCE (UINT32_C(1) << 23)
#define HENKA_MATERIAL_OVERRIDE_ATTENUATION_COLOR (UINT32_C(1) << 24)
#define HENKA_MATERIAL_OVERRIDE_BASE_COLOR_TEXTURE (UINT32_C(1) << 25)
#define HENKA_MATERIAL_OVERRIDE_NORMAL_TEXTURE (UINT32_C(1) << 26)
#define HENKA_MATERIAL_OVERRIDE_METALLIC_ROUGHNESS_TEXTURE (UINT32_C(1) << 27)
#define HENKA_MATERIAL_OVERRIDE_OCCLUSION_TEXTURE (UINT32_C(1) << 28)
#define HENKA_MATERIAL_OVERRIDE_EMISSIVE_TEXTURE (UINT32_C(1) << 29)
#define HENKA_MATERIAL_OVERRIDE_SUBSURFACE (UINT32_C(1) << 30)
#define HENKA_MATERIAL_OVERRIDE_SUBSURFACE_COLOR (UINT32_C(1) << 31)

#define HENKA_MATERIAL_TEXTURE_OVERRIDE_TRANSMISSION UINT32_C(1)
#define HENKA_MATERIAL_TEXTURE_OVERRIDE_THICKNESS UINT32_C(2)

static uint32_t henka_material_instance_texture_override_bit(
    henka_material_instance_parameter parameter)
{
    if (parameter == HENKA_MATERIAL_INSTANCE_TRANSMISSION_TEXTURE)
        return HENKA_MATERIAL_TEXTURE_OVERRIDE_TRANSMISSION;
    if (parameter == HENKA_MATERIAL_INSTANCE_THICKNESS_TEXTURE)
        return HENKA_MATERIAL_TEXTURE_OVERRIDE_THICKNESS;
    return 0U;
}

static uint32_t henka_material_instance_override_bit(
    henka_material_instance_parameter parameter)
{
    static const uint32_t bits[] =
    {
        HENKA_MATERIAL_OVERRIDE_METALLIC,
        HENKA_MATERIAL_OVERRIDE_ROUGHNESS,
        HENKA_MATERIAL_OVERRIDE_SPECULAR_FACTOR,
        HENKA_MATERIAL_OVERRIDE_IOR,
        HENKA_MATERIAL_OVERRIDE_TRANSMISSION,
        HENKA_MATERIAL_OVERRIDE_NORMAL_SCALE,
        HENKA_MATERIAL_OVERRIDE_OCCLUSION_STRENGTH,
        HENKA_MATERIAL_OVERRIDE_EMISSIVE_STRENGTH,
        HENKA_MATERIAL_OVERRIDE_CLEARCOAT,
        HENKA_MATERIAL_OVERRIDE_CLEARCOAT_ROUGHNESS,
        HENKA_MATERIAL_OVERRIDE_ALPHA_CUTOFF,
        HENKA_MATERIAL_OVERRIDE_SHEEN_ROUGHNESS,
        HENKA_MATERIAL_OVERRIDE_BASE_COLOR,
        HENKA_MATERIAL_OVERRIDE_EMISSIVE_COLOR,
        HENKA_MATERIAL_OVERRIDE_SPECULAR_COLOR,
        HENKA_MATERIAL_OVERRIDE_SHEEN_COLOR,
        HENKA_MATERIAL_OVERRIDE_USE_LIGHTING,
        HENKA_MATERIAL_OVERRIDE_DEPTH_TEST,
        HENKA_MATERIAL_OVERRIDE_DOUBLE_SIDED,
        HENKA_MATERIAL_OVERRIDE_CAST_SHADOWS,
        HENKA_MATERIAL_OVERRIDE_RECEIVE_SHADOWS,
        HENKA_MATERIAL_OVERRIDE_ALPHA_MODE,
        HENKA_MATERIAL_OVERRIDE_THICKNESS,
        HENKA_MATERIAL_OVERRIDE_ATTENUATION_DISTANCE,
        HENKA_MATERIAL_OVERRIDE_ATTENUATION_COLOR,
        HENKA_MATERIAL_OVERRIDE_BASE_COLOR_TEXTURE,
        HENKA_MATERIAL_OVERRIDE_NORMAL_TEXTURE,
        HENKA_MATERIAL_OVERRIDE_METALLIC_ROUGHNESS_TEXTURE,
        HENKA_MATERIAL_OVERRIDE_OCCLUSION_TEXTURE,
        HENKA_MATERIAL_OVERRIDE_EMISSIVE_TEXTURE,
        HENKA_MATERIAL_OVERRIDE_SUBSURFACE,
        HENKA_MATERIAL_OVERRIDE_SUBSURFACE_COLOR
    };
    return parameter >= 0 &&
        (size_t)parameter < sizeof(bits) / sizeof(bits[0]) ? bits[parameter] : 0U;
}

static bool henka_material_instance_is_texture_override(
    henka_material_instance_parameter parameter)
{
    return henka_material_instance_texture_override_bit(parameter) != 0U;
}

henka_result henka_assets_get_material_asset_revision(
    const henka_material_asset* asset,
    uint64_t* out_revision)
{
    if (out_revision != NULL) *out_revision = 0U;
    if (asset == NULL || out_revision == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_revision = asset->revision;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_material_asset_dependencies(
    const henka_material_asset* asset,
    henka_material_dependency_info* out_dependencies)
{
    const henka_material* material;

    if (out_dependencies != NULL) memset(out_dependencies, 0, sizeof(*out_dependencies));
    if (asset == NULL || out_dependencies == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    material = &asset->material;
    out_dependencies->definition_revision = asset->revision;
#define HENKA_ADD_MATERIAL_DEPENDENCY(slot_value, usage_value, texture_value) \
    do { \
        if ((texture_value) != NULL && out_dependencies->dependency_count < HENKA_MATERIAL_MAX_TEXTURE_DEPENDENCIES) { \
            henka_material_dependency* dependency = &out_dependencies->dependencies[out_dependencies->dependency_count++]; \
            dependency->slot = (slot_value); \
            dependency->usage = (usage_value); \
            dependency->texture = (texture_value); \
        } \
    } while (0)
    HENKA_ADD_MATERIAL_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR, HENKA_TEXTURE_USAGE_COLOR, material->base_color_texture);
    HENKA_ADD_MATERIAL_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_NORMAL, HENKA_TEXTURE_USAGE_NORMAL, material->normal_texture);
    HENKA_ADD_MATERIAL_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_METALLIC_ROUGHNESS, HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS, material->metallic_roughness_texture);
    HENKA_ADD_MATERIAL_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_OCCLUSION, HENKA_TEXTURE_USAGE_OCCLUSION, material->occlusion_texture);
    HENKA_ADD_MATERIAL_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_EMISSIVE, HENKA_TEXTURE_USAGE_EMISSIVE, material->emissive_texture);
    HENKA_ADD_MATERIAL_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_TRANSMISSION, HENKA_TEXTURE_USAGE_GENERIC_DATA, material->transmission_texture);
    HENKA_ADD_MATERIAL_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_THICKNESS, HENKA_TEXTURE_USAGE_GENERIC_DATA, material->thickness_texture);
    {
        static const henka_material_texture_slot base_color_slots[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_BASE_COLOR,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_BASE_COLOR,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_BASE_COLOR,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER3_BASE_COLOR};
        static const henka_material_texture_slot normal_slots[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_NORMAL,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_NORMAL,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_NORMAL,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER3_NORMAL};
        static const henka_material_texture_slot metallic_roughness_slots[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_METALLIC_ROUGHNESS,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_METALLIC_ROUGHNESS,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_METALLIC_ROUGHNESS,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER3_METALLIC_ROUGHNESS};
        size_t layer_index;
        for (layer_index = 0U; layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer_index)
        {
            const henka_material_layer* layer = &material->terrain_layers[layer_index];
            HENKA_ADD_MATERIAL_DEPENDENCY(
                base_color_slots[layer_index], HENKA_TEXTURE_USAGE_COLOR, layer->base_color_texture);
            HENKA_ADD_MATERIAL_DEPENDENCY(
                normal_slots[layer_index], HENKA_TEXTURE_USAGE_NORMAL, layer->normal_texture);
            HENKA_ADD_MATERIAL_DEPENDENCY(
                metallic_roughness_slots[layer_index],
                HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS,
                layer->metallic_roughness_texture);
        }
    }
#undef HENKA_ADD_MATERIAL_DEPENDENCY
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_material_instance_dependencies(
    const henka_material_instance* instance,
    henka_material_dependency_info* out_dependencies)
{
    const henka_material* material;

    if (out_dependencies != NULL) memset(out_dependencies, 0, sizeof(*out_dependencies));
    if (instance == NULL || instance->definition == NULL || out_dependencies == NULL ||
        henka_material_validate(&instance->material) != HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    material = &instance->material;
    out_dependencies->definition_revision = instance->definition_revision;
#define HENKA_ADD_INSTANCE_DEPENDENCY(slot_value, usage_value, texture_value) \
    do { \
        if ((texture_value) != NULL && out_dependencies->dependency_count < HENKA_MATERIAL_MAX_TEXTURE_DEPENDENCIES) { \
            henka_material_dependency* dependency = &out_dependencies->dependencies[out_dependencies->dependency_count++]; \
            dependency->slot = (slot_value); \
            dependency->usage = (usage_value); \
            dependency->texture = (texture_value); \
        } \
    } while (0)
    HENKA_ADD_INSTANCE_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR, HENKA_TEXTURE_USAGE_COLOR, material->base_color_texture);
    HENKA_ADD_INSTANCE_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_NORMAL, HENKA_TEXTURE_USAGE_NORMAL, material->normal_texture);
    HENKA_ADD_INSTANCE_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_METALLIC_ROUGHNESS, HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS, material->metallic_roughness_texture);
    HENKA_ADD_INSTANCE_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_OCCLUSION, HENKA_TEXTURE_USAGE_OCCLUSION, material->occlusion_texture);
    HENKA_ADD_INSTANCE_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_EMISSIVE, HENKA_TEXTURE_USAGE_EMISSIVE, material->emissive_texture);
    HENKA_ADD_INSTANCE_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_TRANSMISSION, HENKA_TEXTURE_USAGE_GENERIC_DATA, material->transmission_texture);
    HENKA_ADD_INSTANCE_DEPENDENCY(HENKA_MATERIAL_TEXTURE_SLOT_THICKNESS, HENKA_TEXTURE_USAGE_GENERIC_DATA, material->thickness_texture);
    {
        static const henka_material_texture_slot base_color_slots[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_BASE_COLOR,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_BASE_COLOR,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_BASE_COLOR,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER3_BASE_COLOR};
        static const henka_material_texture_slot normal_slots[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_NORMAL,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_NORMAL,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_NORMAL,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER3_NORMAL};
        static const henka_material_texture_slot metallic_roughness_slots[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER0_METALLIC_ROUGHNESS,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER1_METALLIC_ROUGHNESS,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER2_METALLIC_ROUGHNESS,
            HENKA_MATERIAL_TEXTURE_SLOT_TERRAIN_LAYER3_METALLIC_ROUGHNESS};
        size_t layer_index;
        for (layer_index = 0U; layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer_index)
        {
            const henka_material_layer* layer = &material->terrain_layers[layer_index];
            HENKA_ADD_INSTANCE_DEPENDENCY(
                base_color_slots[layer_index], HENKA_TEXTURE_USAGE_COLOR, layer->base_color_texture);
            HENKA_ADD_INSTANCE_DEPENDENCY(
                normal_slots[layer_index], HENKA_TEXTURE_USAGE_NORMAL, layer->normal_texture);
            HENKA_ADD_INSTANCE_DEPENDENCY(
                metallic_roughness_slots[layer_index],
                HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS,
                layer->metallic_roughness_texture);
        }
    }
#undef HENKA_ADD_INSTANCE_DEPENDENCY
    return HENKA_SUCCESS;
}

henka_result henka_assets_create_material_instance(
    const henka_material_asset* asset,
    henka_material_instance* out_instance)
{
    if (out_instance != NULL) memset(out_instance, 0, sizeof(*out_instance));
    if (asset == NULL || out_instance == NULL ||
        henka_material_validate(&asset->material) != HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    out_instance->definition = asset;
    out_instance->material = asset->material;
    out_instance->definition_revision = asset->revision;
    return HENKA_SUCCESS;
}

henka_result henka_assets_material_instance_from_effective(
    const henka_material_asset* asset, const henka_material* effective,
    henka_material_instance* out_instance)
{
    if (!asset || !effective || !out_instance) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_material current=*effective;
    henka_material_instance candidate;
    henka_result r=henka_assets_create_material_instance(asset,&candidate);
    if (r!=HENKA_SUCCESS) return r;
    const henka_material* base=&asset->material;
    /* These fields do not have an instance override bit. Never silently
     * substitute the base for a scene that uses a distinct authority. */
    if (strcmp(current.name && current.name[0]?current.name:"Material",
            base->name && base->name[0]?base->name:"Material") ||
        current.shader!=base->shader || current.type!=base->type ||
        current.base_color_uv_set!=base->base_color_uv_set ||
        current.normal_uv_set!=base->normal_uv_set ||
        current.metallic_roughness_uv_set!=base->metallic_roughness_uv_set ||
        current.occlusion_uv_set!=base->occlusion_uv_set || current.emissive_uv_set!=base->emissive_uv_set ||
        current.transmission_uv_set!=base->transmission_uv_set || current.thickness_uv_set!=base->thickness_uv_set ||
        !henka_material_terrain_layers_equal(&current,base)) return HENKA_ERROR_INVALID_STATE;
#define HENKA_CAPTURE_OVERRIDE(bit,field) do { if (current.field!=base->field) { \
    candidate.override_mask|=(bit);candidate.material.field=current.field; } } while(0)
#define HENKA_CAPTURE_VECTOR(bit,field,neq) do { if (neq) { \
    candidate.override_mask|=(bit);candidate.material.field=current.field; } } while(0)
#define HENKA_CAPTURE_VEC3(bit,field) HENKA_CAPTURE_VECTOR(bit,field, \
    current.field.x!=base->field.x || current.field.y!=base->field.y || current.field.z!=base->field.z)
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_METALLIC,metallic);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_ROUGHNESS,roughness);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_SPECULAR_FACTOR,specular_factor);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_IOR,ior);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_TRANSMISSION,transmission);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_NORMAL_SCALE,normal_scale);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_OCCLUSION_STRENGTH,occlusion_strength);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_EMISSIVE_STRENGTH,emissive_strength);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_CLEARCOAT,clearcoat);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_CLEARCOAT_ROUGHNESS,clearcoat_roughness);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_ALPHA_CUTOFF,alpha_cutoff);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_SHEEN_ROUGHNESS,sheen_roughness);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_USE_LIGHTING,use_lighting);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_DEPTH_TEST,depth_test);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_DOUBLE_SIDED,double_sided);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_CAST_SHADOWS,cast_shadows);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_RECEIVE_SHADOWS,receive_shadows);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_ALPHA_MODE,alpha_mode);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_THICKNESS,thickness);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_ATTENUATION_DISTANCE,attenuation_distance);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_NORMAL_TEXTURE,normal_texture);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_METALLIC_ROUGHNESS_TEXTURE,metallic_roughness_texture);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_OCCLUSION_TEXTURE,occlusion_texture);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_EMISSIVE_TEXTURE,emissive_texture);
    HENKA_CAPTURE_OVERRIDE(HENKA_MATERIAL_OVERRIDE_SUBSURFACE,subsurface);
    HENKA_CAPTURE_VEC3(HENKA_MATERIAL_OVERRIDE_EMISSIVE_COLOR,emissive_color);
    HENKA_CAPTURE_VEC3(HENKA_MATERIAL_OVERRIDE_SPECULAR_COLOR,specular_color);
    HENKA_CAPTURE_VEC3(HENKA_MATERIAL_OVERRIDE_SHEEN_COLOR,sheen_color);
    HENKA_CAPTURE_VEC3(HENKA_MATERIAL_OVERRIDE_ATTENUATION_COLOR,attenuation_color);
    HENKA_CAPTURE_VEC3(HENKA_MATERIAL_OVERRIDE_SUBSURFACE_COLOR,subsurface_color);
    HENKA_CAPTURE_VECTOR(HENKA_MATERIAL_OVERRIDE_BASE_COLOR,base_color,
        current.base_color.x!=base->base_color.x || current.base_color.y!=base->base_color.y ||
        current.base_color.z!=base->base_color.z || current.base_color.w!=base->base_color.w);
#undef HENKA_CAPTURE_VEC3
#undef HENKA_CAPTURE_VECTOR
#undef HENKA_CAPTURE_OVERRIDE
    if (current.base_color_texture!=base->base_color_texture || current.use_texture!=base->use_texture)
    {
        candidate.override_mask|=HENKA_MATERIAL_OVERRIDE_BASE_COLOR_TEXTURE;
        candidate.material.base_color_texture=current.base_color_texture;
        candidate.material.use_texture=current.use_texture;
    }
    if (current.transmission_texture!=base->transmission_texture)
    {
        candidate.texture_override_mask|=HENKA_MATERIAL_TEXTURE_OVERRIDE_TRANSMISSION;
        candidate.material.transmission_texture=current.transmission_texture;
    }
    if (current.thickness_texture!=base->thickness_texture)
    {
        candidate.texture_override_mask|=HENKA_MATERIAL_TEXTURE_OVERRIDE_THICKNESS;
        candidate.material.thickness_texture=current.thickness_texture;
    }
    if (henka_material_validate(&candidate.material)!=HENKA_SUCCESS) return HENKA_ERROR_ASSET_SOURCE;
    *out_instance=candidate;
    return HENKA_SUCCESS;
}

henka_result henka_assets_capture_material_instance(
    const henka_scene* scene,henka_entity entity,henka_material_instance* out_instance)
{
    const henka_material_asset* asset=NULL;
    henka_material current;
    uint64_t revision=0U;
    bool overridden=false;
    henka_material_instance candidate;
    if (!scene || !out_instance ||
        henka_scene_get_entity_material_asset(scene,entity,&asset)!=HENKA_SUCCESS || !asset ||
        henka_scene_get_entity_material_asset_state(scene,entity,&revision,&overridden)!=HENKA_SUCCESS ||
        henka_scene_get_entity_material(scene,entity,&current)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_assets_create_material_instance(asset,&candidate);
    if (r!=HENKA_SUCCESS) return r;
    if (!overridden) { *out_instance=candidate; return HENKA_SUCCESS; }
    return henka_assets_material_instance_from_effective(asset,&current,out_instance);
}

henka_result henka_assets_refresh_material_instance(
    henka_material_instance* instance)
{
    henka_material candidate;
    const henka_material* previous;

    if (instance == NULL || instance->definition == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    candidate = instance->definition->material;
    previous = &instance->material;
#define HENKA_PRESERVE_MATERIAL_OVERRIDE(bit, field) \
    do { if ((instance->override_mask & (bit)) != 0U) candidate.field = previous->field; } while (0)
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_METALLIC, metallic);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_ROUGHNESS, roughness);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_SPECULAR_FACTOR, specular_factor);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_IOR, ior);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_TRANSMISSION, transmission);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_SUBSURFACE, subsurface);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_NORMAL_SCALE, normal_scale);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_OCCLUSION_STRENGTH, occlusion_strength);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_EMISSIVE_STRENGTH, emissive_strength);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_CLEARCOAT, clearcoat);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_CLEARCOAT_ROUGHNESS, clearcoat_roughness);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_ALPHA_CUTOFF, alpha_cutoff);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_SHEEN_ROUGHNESS, sheen_roughness);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_BASE_COLOR, base_color);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_EMISSIVE_COLOR, emissive_color);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_SPECULAR_COLOR, specular_color);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_SHEEN_COLOR, sheen_color);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_USE_LIGHTING, use_lighting);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_DEPTH_TEST, depth_test);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_DOUBLE_SIDED, double_sided);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_CAST_SHADOWS, cast_shadows);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_RECEIVE_SHADOWS, receive_shadows);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_ALPHA_MODE, alpha_mode);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_THICKNESS, thickness);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_ATTENUATION_DISTANCE, attenuation_distance);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_ATTENUATION_COLOR, attenuation_color);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_SUBSURFACE_COLOR, subsurface_color);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_NORMAL_TEXTURE, normal_texture);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_METALLIC_ROUGHNESS_TEXTURE, metallic_roughness_texture);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_OCCLUSION_TEXTURE, occlusion_texture);
    HENKA_PRESERVE_MATERIAL_OVERRIDE(HENKA_MATERIAL_OVERRIDE_EMISSIVE_TEXTURE, emissive_texture);
    if ((instance->texture_override_mask & HENKA_MATERIAL_TEXTURE_OVERRIDE_TRANSMISSION) != 0U)
        candidate.transmission_texture = previous->transmission_texture;
    if ((instance->texture_override_mask & HENKA_MATERIAL_TEXTURE_OVERRIDE_THICKNESS) != 0U)
        candidate.thickness_texture = previous->thickness_texture;
    if ((instance->override_mask & HENKA_MATERIAL_OVERRIDE_BASE_COLOR_TEXTURE) != 0U)
    {
        candidate.base_color_texture = previous->base_color_texture;
        candidate.use_texture = previous->use_texture;
    }
#undef HENKA_PRESERVE_MATERIAL_OVERRIDE
    if (henka_material_validate(&candidate) != HENKA_SUCCESS) return HENKA_ERROR_ASSET_SOURCE;
    instance->material = candidate;
    instance->definition_revision = instance->definition->revision;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_material_instance_material(
    const henka_material_instance* instance,
    henka_material* out_material)
{
    if (out_material != NULL) *out_material = henka_material_default();
    if (instance == NULL || out_material == NULL ||
        henka_material_validate(&instance->material) != HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_material = instance->material;
    return HENKA_SUCCESS;
}

henka_result henka_assets_apply_material_instance_to_entity(
    const henka_material_instance* instance,
    henka_scene* scene,
    henka_entity entity)
{
    henka_material material;

    if (instance == NULL || scene == NULL || entity == HENKA_INVALID_ENTITY ||
        henka_assets_get_material_instance_material(instance, &material) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_scene_apply_material_asset_override(
        scene, entity, instance->definition, material);
}

static bool henka_assets_find_material_asset_state(
    const henka_asset_manager* manager,
    const henka_material_asset* target,
    henka_material* out_material,
    uint64_t* out_revision)
{
    size_t index;
    size_t material_index;

    if (manager == NULL || target == NULL || out_material == NULL || out_revision == NULL)
    {
        return false;
    }
    for (index = 0U; index < manager->material_count; ++index)
    {
        const henka_material_asset* asset = manager->material_entries[index];
        if (asset == target)
        {
            *out_material = asset->material;
            *out_revision = asset->revision;
            return true;
        }
    }
    for (index = 0U; index < manager->gltf_scene_count; ++index)
    {
        const henka_gltf_scene_asset* scene = manager->gltf_scene_entries[index];
        for (material_index = 0U; material_index < scene->data.material_count; ++material_index)
        {
            if (scene->material_ready[material_index] &&
                scene->material_assets[material_index] == target)
            {
                *out_material = scene->material_assets[material_index]->material;
                *out_revision = scene->material_assets[material_index]->revision;
                return true;
            }
        }
    }
    return false;
}

henka_result henka_assets_refresh_scene_material_bindings(
    const henka_asset_manager* manager,
    henka_scene* scene,
    size_t* out_refreshed_count)
{
    size_t entity_index;
    size_t refreshed_count = 0U;

    if (out_refreshed_count != NULL) *out_refreshed_count = 0U;
    if (manager == NULL || scene == NULL || out_refreshed_count == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (entity_index = 0U; entity_index < henka_scene_get_entity_count(scene); ++entity_index)
    {
        henka_entity entity = henka_scene_get_entity_at_index(scene, entity_index);
        const henka_material_asset* asset = NULL;
        henka_material material;
        uint64_t applied_revision = 0U;
        uint64_t current_revision = 0U;
        bool overridden = false;

        if (entity == HENKA_INVALID_ENTITY ||
            henka_scene_get_entity_material_asset(scene, entity, &asset) != HENKA_SUCCESS ||
            asset == NULL ||
            henka_scene_get_material_asset_state(
                scene, entity, &applied_revision, &overridden) != HENKA_SUCCESS ||
            overridden ||
            !henka_assets_find_material_asset_state(
                manager, asset, &material, &current_revision) ||
            current_revision == 0U || applied_revision == current_revision)
        {
            continue;
        }
        if (henka_scene_apply_material_asset(
                scene, entity, asset, material, current_revision) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        ++refreshed_count;
    }
    *out_refreshed_count = refreshed_count;
    return HENKA_SUCCESS;
}

static henka_result henka_material_instance_commit(
    henka_material_instance* instance,
    henka_material candidate,
    henka_material_instance_parameter parameter)
{
    uint32_t bit;

    if (instance == NULL || instance->definition == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (henka_material_validate(&candidate) != HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    bit = henka_material_instance_override_bit(parameter);
    if (bit == 0U && !henka_material_instance_is_texture_override(parameter))
        return HENKA_ERROR_INVALID_ARGUMENT;
    instance->material = candidate;
    if (henka_material_instance_is_texture_override(parameter))
        instance->texture_override_mask |=
            henka_material_instance_texture_override_bit(parameter);
    else
        instance->override_mask |= bit;
    instance->definition_revision = instance->definition->revision;
    return HENKA_SUCCESS;
}

static bool henka_material_instance_restore_definition_field(
    henka_material* candidate,
    const henka_material* definition,
    henka_material_instance_parameter parameter)
{
    if (candidate == NULL || definition == NULL)
        return false;
#define HENKA_RESTORE_MATERIAL_FIELD(parameter_value, field_value) \
    case parameter_value: candidate->field_value = definition->field_value; break
    switch (parameter)
    {
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_METALLIC, metallic);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_ROUGHNESS, roughness);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_SPECULAR_FACTOR, specular_factor);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_IOR, ior);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_TRANSMISSION, transmission);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_SUBSURFACE, subsurface);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_NORMAL_SCALE, normal_scale);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_OCCLUSION_STRENGTH, occlusion_strength);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_EMISSIVE_STRENGTH, emissive_strength);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_CLEARCOAT, clearcoat);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_CLEARCOAT_ROUGHNESS, clearcoat_roughness);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_ALPHA_CUTOFF, alpha_cutoff);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_SHEEN_ROUGHNESS, sheen_roughness);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_BASE_COLOR, base_color);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_EMISSIVE_COLOR, emissive_color);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_SPECULAR_COLOR, specular_color);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_SHEEN_COLOR, sheen_color);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_USE_LIGHTING, use_lighting);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_DEPTH_TEST, depth_test);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_DOUBLE_SIDED, double_sided);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_CAST_SHADOWS, cast_shadows);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_RECEIVE_SHADOWS, receive_shadows);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_ALPHA_MODE, alpha_mode);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_THICKNESS, thickness);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_ATTENUATION_DISTANCE, attenuation_distance);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_ATTENUATION_COLOR, attenuation_color);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_SUBSURFACE_COLOR, subsurface_color);
        case HENKA_MATERIAL_INSTANCE_BASE_COLOR_TEXTURE:
            candidate->base_color_texture = definition->base_color_texture;
            candidate->use_texture = definition->use_texture;
            break;
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_NORMAL_TEXTURE, normal_texture);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_METALLIC_ROUGHNESS_TEXTURE, metallic_roughness_texture);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_OCCLUSION_TEXTURE, occlusion_texture);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_EMISSIVE_TEXTURE, emissive_texture);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_TRANSMISSION_TEXTURE, transmission_texture);
        HENKA_RESTORE_MATERIAL_FIELD(HENKA_MATERIAL_INSTANCE_THICKNESS_TEXTURE, thickness_texture);
        default:
            return false;
    }
#undef HENKA_RESTORE_MATERIAL_FIELD
    return true;
}

henka_result henka_assets_material_instance_reset_override(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter)
{
    henka_material candidate;
    uint32_t bit;

    if (instance == NULL || instance->definition == NULL ||
        parameter < 0 || parameter >= HENKA_MATERIAL_INSTANCE_PARAMETER_COUNT)
        return HENKA_ERROR_INVALID_ARGUMENT;
    bit = henka_material_instance_override_bit(parameter);
    if (henka_material_instance_is_texture_override(parameter))
    {
        if ((instance->texture_override_mask &
                henka_material_instance_texture_override_bit(parameter)) == 0U)
            return HENKA_SUCCESS;
    }
    else if (bit == 0U || (instance->override_mask & bit) == 0U)
        return HENKA_SUCCESS;
    candidate = instance->material;
    if (!henka_material_instance_restore_definition_field(
            &candidate, &instance->definition->material, parameter) ||
        henka_material_validate(&candidate) != HENKA_SUCCESS)
        return HENKA_ERROR_ASSET_SOURCE;
    instance->material = candidate;
    if (henka_material_instance_is_texture_override(parameter))
        instance->texture_override_mask &=
            ~henka_material_instance_texture_override_bit(parameter);
    else
        instance->override_mask &= ~bit;
    instance->definition_revision = instance->definition->revision;
    return HENKA_SUCCESS;
}

henka_result henka_assets_material_instance_reset_overrides(
    henka_material_instance* instance)
{
    henka_material candidate;

    if (instance == NULL || instance->definition == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    candidate = instance->definition->material;
    if (henka_material_validate(&candidate) != HENKA_SUCCESS)
        return HENKA_ERROR_ASSET_SOURCE;
    instance->material = candidate;
    instance->override_mask = 0U;
    instance->texture_override_mask = 0U;
    instance->definition_revision = instance->definition->revision;
    return HENKA_SUCCESS;
}

henka_result henka_assets_material_instance_set_float(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter,
    float value)
{
    henka_material candidate;
    if (instance == NULL || instance->definition == NULL || !isfinite(value)) return HENKA_ERROR_INVALID_ARGUMENT;
    candidate = instance->material;
    switch (parameter)
    {
        case HENKA_MATERIAL_INSTANCE_METALLIC: candidate.metallic = value; break;
        case HENKA_MATERIAL_INSTANCE_ROUGHNESS: candidate.roughness = value; break;
        case HENKA_MATERIAL_INSTANCE_SPECULAR_FACTOR: candidate.specular_factor = value; break;
        case HENKA_MATERIAL_INSTANCE_IOR: candidate.ior = value; break;
        case HENKA_MATERIAL_INSTANCE_TRANSMISSION: candidate.transmission = value; break;
        case HENKA_MATERIAL_INSTANCE_SUBSURFACE: candidate.subsurface = value; break;
        case HENKA_MATERIAL_INSTANCE_NORMAL_SCALE: candidate.normal_scale = value; break;
        case HENKA_MATERIAL_INSTANCE_OCCLUSION_STRENGTH: candidate.occlusion_strength = value; break;
        case HENKA_MATERIAL_INSTANCE_EMISSIVE_STRENGTH: candidate.emissive_strength = value; break;
        case HENKA_MATERIAL_INSTANCE_CLEARCOAT: candidate.clearcoat = value; break;
        case HENKA_MATERIAL_INSTANCE_CLEARCOAT_ROUGHNESS: candidate.clearcoat_roughness = value; break;
        case HENKA_MATERIAL_INSTANCE_ALPHA_CUTOFF: candidate.alpha_cutoff = value; break;
        case HENKA_MATERIAL_INSTANCE_SHEEN_ROUGHNESS: candidate.sheen_roughness = value; break;
        case HENKA_MATERIAL_INSTANCE_THICKNESS: candidate.thickness = value; break;
        case HENKA_MATERIAL_INSTANCE_ATTENUATION_DISTANCE: candidate.attenuation_distance = value; break;
        default: return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_material_instance_commit(instance, candidate, parameter);
}

henka_result henka_assets_material_instance_set_vec3(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter,
    henka_vec3 value)
{
    henka_material candidate;
    if (instance == NULL || instance->definition == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    candidate = instance->material;
    switch (parameter)
    {
        case HENKA_MATERIAL_INSTANCE_EMISSIVE_COLOR: candidate.emissive_color = value; break;
        case HENKA_MATERIAL_INSTANCE_SPECULAR_COLOR: candidate.specular_color = value; break;
        case HENKA_MATERIAL_INSTANCE_SHEEN_COLOR: candidate.sheen_color = value; break;
        case HENKA_MATERIAL_INSTANCE_ATTENUATION_COLOR: candidate.attenuation_color = value; break;
        case HENKA_MATERIAL_INSTANCE_SUBSURFACE_COLOR: candidate.subsurface_color = value; break;
        default: return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_material_instance_commit(instance, candidate, parameter);
}

henka_result henka_assets_material_instance_set_vec4(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter,
    henka_vec4 value)
{
    henka_material candidate;
    if (instance == NULL || instance->definition == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    candidate = instance->material;
    if (parameter != HENKA_MATERIAL_INSTANCE_BASE_COLOR) return HENKA_ERROR_INVALID_ARGUMENT;
    candidate.base_color = value;
    return henka_material_instance_commit(instance, candidate, parameter);
}

henka_result henka_assets_material_instance_set_bool(
    henka_material_instance* instance,
    henka_material_instance_parameter parameter,
    bool value)
{
    henka_material candidate;
    if (instance == NULL || instance->definition == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    candidate = instance->material;
    switch (parameter)
    {
        case HENKA_MATERIAL_INSTANCE_USE_LIGHTING: candidate.use_lighting = value; break;
        case HENKA_MATERIAL_INSTANCE_DEPTH_TEST: candidate.depth_test = value; break;
        case HENKA_MATERIAL_INSTANCE_DOUBLE_SIDED: candidate.double_sided = value; break;
        case HENKA_MATERIAL_INSTANCE_CAST_SHADOWS: candidate.cast_shadows = value; break;
        case HENKA_MATERIAL_INSTANCE_RECEIVE_SHADOWS: candidate.receive_shadows = value; break;
        default: return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_material_instance_commit(instance, candidate, parameter);
}

henka_result henka_assets_material_instance_set_alpha_mode(
    henka_material_instance* instance,
    henka_material_alpha_mode mode)
{
    henka_material candidate;
    if (instance == NULL || instance->definition == NULL || mode > HENKA_MATERIAL_ALPHA_BLENDED)
        return HENKA_ERROR_INVALID_ARGUMENT;
    candidate = instance->material;
    candidate.alpha_mode = mode;
    return henka_material_instance_commit(instance, candidate, HENKA_MATERIAL_INSTANCE_ALPHA_MODE);
}

henka_result henka_assets_material_instance_set_texture(
    henka_material_instance* instance,
    henka_material_texture_slot slot,
    henka_texture* texture)
{
    henka_material candidate;
    henka_material_instance_parameter parameter;

    if (instance == NULL || instance->definition == NULL ||
        slot > HENKA_MATERIAL_TEXTURE_SLOT_TRANSMISSION)
        return HENKA_ERROR_INVALID_ARGUMENT;
    candidate = instance->material;
    switch (slot)
    {
        case HENKA_MATERIAL_TEXTURE_SLOT_BASE_COLOR:
            candidate.base_color_texture = texture;
            candidate.use_texture = texture != NULL;
            parameter = HENKA_MATERIAL_INSTANCE_BASE_COLOR_TEXTURE;
            break;
        case HENKA_MATERIAL_TEXTURE_SLOT_NORMAL:
            candidate.normal_texture = texture;
            parameter = HENKA_MATERIAL_INSTANCE_NORMAL_TEXTURE;
            break;
        case HENKA_MATERIAL_TEXTURE_SLOT_METALLIC_ROUGHNESS:
            candidate.metallic_roughness_texture = texture;
            parameter = HENKA_MATERIAL_INSTANCE_METALLIC_ROUGHNESS_TEXTURE;
            break;
        case HENKA_MATERIAL_TEXTURE_SLOT_OCCLUSION:
            candidate.occlusion_texture = texture;
            parameter = HENKA_MATERIAL_INSTANCE_OCCLUSION_TEXTURE;
            break;
        case HENKA_MATERIAL_TEXTURE_SLOT_EMISSIVE:
            candidate.emissive_texture = texture;
            parameter = HENKA_MATERIAL_INSTANCE_EMISSIVE_TEXTURE;
            break;
        case HENKA_MATERIAL_TEXTURE_SLOT_TRANSMISSION:
            candidate.transmission_texture = texture;
            parameter = HENKA_MATERIAL_INSTANCE_TRANSMISSION_TEXTURE;
            break;
        case HENKA_MATERIAL_TEXTURE_SLOT_THICKNESS:
            candidate.thickness_texture = texture;
            parameter = HENKA_MATERIAL_INSTANCE_THICKNESS_TEXTURE;
            break;
        default:
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_material_instance_commit(instance, candidate, parameter);
}

static henka_result henka_assets_advance_revision(
    uint64_t current_revision,
    uint64_t* out_revision)
{
    if (out_revision == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_revision = 0U;
    if (current_revision == UINT64_MAX)
    {
        return HENKA_ERROR_LIMIT;
    }
    *out_revision = current_revision + 1U;
    return HENKA_SUCCESS;
}

henka_result henka_assets_reload_gltf_material_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_material_asset** out_asset)
{
    char* key = NULL;
    henka_material_asset* asset;
    henka_material candidate;
    uint64_t next_revision;
    henka_result result;

    if (out_asset != NULL) *out_asset = NULL;
    if (manager == NULL || path == NULL || out_asset == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS) return result;
    asset = henka_asset_manager_find_material_entry(manager, key);
    henka_free(key);
    if (asset == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (asset->source_kind != HENKA_MATERIAL_ASSET_SOURCE_GLTF)
        return HENKA_ERROR_ASSET_SOURCE;
    result = henka_assets_advance_revision(asset->revision, &next_revision);
    if (result != HENKA_SUCCESS) return result;

    result = henka_assets_build_gltf_material_instance(
        manager, asset->source_path, asset->material.shader, &candidate);
    if (result != HENKA_SUCCESS) return result;
    asset->material = candidate;
    asset->revision = next_revision;
    asset->metadata.loaded = true;
    asset->metadata.fallback = false;
    henka_asset_set_summary(&asset->metadata,
        "glTF material asset reloaded transactionally while preserving the stable asset identity.",
        "");
    *out_asset = asset;
    return HENKA_SUCCESS;
}

henka_result henka_assets_reload_native_material_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_material_asset** out_asset)
{
    char* key = NULL;
    henka_material_asset* asset;
    henka_material candidate;
    uint64_t next_revision;
    size_t initial_texture_count;
    uint64_t initial_resident_bytes;
    uint64_t initial_uploaded_bytes;
    henka_result result;

    if (out_asset != NULL) *out_asset = NULL;
    if (manager == NULL || path == NULL || out_asset == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    asset = henka_asset_manager_find_material_entry(manager, key);
    henka_free(key);
    if (asset == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (asset->source_kind != HENKA_MATERIAL_ASSET_SOURCE_NATIVE ||
        asset->resolved_path == NULL)
    {
        return HENKA_ERROR_ASSET_SOURCE;
    }
    result = henka_assets_advance_revision(asset->revision, &next_revision);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    initial_texture_count = manager->texture_count;
    initial_resident_bytes = manager->texture_resident_bytes;
    initial_uploaded_bytes = manager->texture_uploaded_bytes;
    result = henka_material_asset_file_load(
        manager, asset->source_root, asset->resolved_path, &asset->material, &candidate);
    if (result != HENKA_SUCCESS)
    {
        henka_assets_rollback_texture_transaction(
            manager,
            initial_texture_count,
            initial_resident_bytes,
            initial_uploaded_bytes);
        return result;
    }
    asset->material = candidate;
    asset->revision = next_revision;
    asset->metadata.loaded = true;
    asset->metadata.fallback = false;
    henka_asset_set_summary(
        &asset->metadata,
        "Native material file reloaded transactionally while preserving the stable asset identity.",
        "");
    *out_asset = asset;
    return HENKA_SUCCESS;
}

henka_result henka_assets_reload_material_asset(
    henka_asset_manager* manager,
    const henka_material_asset* asset,
    henka_material_asset** out_asset)
{
    size_t index;
    size_t material_index;

    if (out_asset != NULL)
    {
        *out_asset = NULL;
    }
    if (manager == NULL || asset == NULL || out_asset == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < manager->material_count; ++index)
    {
        henka_material_asset* entry = manager->material_entries[index];

        if (entry != asset)
        {
            continue;
        }
        if (entry->source_path == NULL || entry->source_path[0] == '\0')
        {
            return HENKA_ERROR_ASSET_SOURCE;
        }
        switch (entry->source_kind)
        {
            case HENKA_MATERIAL_ASSET_SOURCE_GLTF:
                return henka_assets_reload_gltf_material_asset(
                    manager, entry->source_path, out_asset);
            case HENKA_MATERIAL_ASSET_SOURCE_NATIVE:
                return henka_assets_reload_native_material_asset(
                    manager, entry->source_path, out_asset);
            case HENKA_MATERIAL_ASSET_SOURCE_RUNTIME:
            default:
                return HENKA_ERROR_ASSET_SOURCE;
        }
    }

    for (index = 0U; index < manager->gltf_scene_count; ++index)
    {
        henka_gltf_scene_asset* scene = manager->gltf_scene_entries[index];

        for (material_index = 0U;
             material_index < scene->data.material_count;
             ++material_index)
        {
            if (!scene->material_ready[material_index] || scene->material_assets[material_index] != asset)
            {
                continue;
            }
            if (scene->source_path == NULL || scene->source_path[0] == '\0')
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            {
                henka_result result = henka_assets_reload_gltf_scene_asset(
                    manager, scene->source_path, &scene);
                if (result == HENKA_SUCCESS)
                {
                    if (material_index >= scene->data.material_count ||
                        !scene->material_ready[material_index]) return HENKA_ERROR_ASSET_SOURCE;
                    *out_asset = scene->material_assets[material_index];
                }
                return result;
            }
        }
    }

    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_assets_load_gltf_mesh_with_material(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* shader,
    henka_mesh** out_mesh,
    henka_material* out_material)
{
    henka_material_asset* asset = NULL;
    henka_result result;

    if (manager == NULL || path == NULL || shader == NULL || out_mesh == NULL || *out_mesh != NULL || out_material == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_load_gltf_material_asset(manager, path, shader, &asset);
    if (result != HENKA_SUCCESS) return result;
    result = henka_assets_load_gltf_mesh(manager, path, out_mesh);
    if (result == HENKA_SUCCESS) result = henka_assets_get_material_asset_material(asset, out_material);
    if (result != HENKA_SUCCESS) *out_mesh = NULL;
    return result;
}

static henka_result henka_assets_build_gltf_scene_payload(
    henka_asset_manager* manager,
    const char* source_path,
    henka_shader* shader,
    henka_gltf_scene_asset* out_asset)
{
    char* resolved_path = NULL;
    henka_model_data primitive_model;
    henka_result result;
    size_t initial_texture_count;
    uint64_t initial_resident_bytes;
    uint64_t initial_uploaded_bytes;
    size_t index;

    if (manager == NULL || source_path == NULL || shader == NULL || out_asset == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    initial_texture_count = manager->texture_count;
    initial_resident_bytes = manager->texture_resident_bytes;
    initial_uploaded_bytes = manager->texture_uploaded_bytes;
    result = henka_assets_resolve_path(
        henka_engine_get_asset_base_path(manager->engine), source_path, &resolved_path);
    if (result == HENKA_SUCCESS) result = henka_model_scene_data_load_gltf(resolved_path, &out_asset->data);
    henka_free(resolved_path);
    if (result != HENKA_SUCCESS)
    {
        henka_assets_rollback_texture_transaction(
            manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
        return result;
    }
    out_asset->shader = shader;
    if (out_asset->data.primitive_count != 0U)
    {
        if (out_asset->data.primitive_count > SIZE_MAX / sizeof(*out_asset->primitive_meshes))
            result = HENKA_ERROR_LIMIT;
        else
        {
            out_asset->primitive_meshes = henka_calloc(out_asset->data.primitive_count,
                sizeof(*out_asset->primitive_meshes));
            if (out_asset->primitive_meshes == NULL) result = HENKA_ERROR_OUT_OF_MEMORY;
        }
        if (result != HENKA_SUCCESS)
        {
            henka_assets_destroy_gltf_scene_payload(out_asset);
            henka_assets_rollback_texture_transaction(
                manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
            return result;
        }
    }

    if (out_asset->data.material_count != 0U)
    {
        const size_t count = out_asset->data.material_count;
        if (count > SIZE_MAX / sizeof(*out_asset->materials) ||
            count > SIZE_MAX / sizeof(*out_asset->material_assets) ||
            count > SIZE_MAX / sizeof(*out_asset->material_ready))
            result = HENKA_ERROR_LIMIT;
        else
        {
            out_asset->materials = henka_calloc(count, sizeof(*out_asset->materials));
            out_asset->material_assets = henka_calloc(count, sizeof(*out_asset->material_assets));
            out_asset->material_ready = henka_calloc(count, sizeof(*out_asset->material_ready));
            out_asset->material_slot_count = count;
            if (out_asset->materials == NULL || out_asset->material_assets == NULL ||
                out_asset->material_ready == NULL) result = HENKA_ERROR_OUT_OF_MEMORY;
        }
        if (result != HENKA_SUCCESS)
        {
            henka_assets_destroy_gltf_scene_payload(out_asset);
            henka_assets_rollback_texture_transaction(
                manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
            return result;
        }
    }
    for (index = 0U; index < out_asset->data.material_count; ++index)
    {
        if (!out_asset->data.material_present[index]) continue;
        out_asset->material_assets[index] = henka_calloc(1U, sizeof(*out_asset->material_assets[index]));
        if (out_asset->material_assets[index] == NULL)
        {
            henka_assets_destroy_gltf_scene_payload(out_asset);
            henka_assets_rollback_texture_transaction(
                manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        result = henka_assets_resolve_gltf_material_source(
            manager, source_path, shader, &out_asset->data.materials[index], &out_asset->materials[index]);
        if (result != HENKA_SUCCESS)
        {
            henka_assets_destroy_gltf_scene_payload(out_asset);
            henka_assets_rollback_texture_transaction(
                manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
            return result;
        }
        out_asset->material_assets[index]->material = out_asset->materials[index];
        out_asset->material_assets[index]->revision = 1U;
        out_asset->material_ready[index] = true;
    }
    for (index = 0U; index < out_asset->data.primitive_count; ++index)
    {
        memset(&primitive_model, 0, sizeof(primitive_model));
        primitive_model.vertices = out_asset->data.primitives[index].vertices;
        primitive_model.vertex_count = out_asset->data.primitives[index].vertex_count;
        primitive_model.indices = out_asset->data.primitives[index].indices;
        primitive_model.index_count = out_asset->data.primitives[index].index_count;
        primitive_model.has_vertex_colors = out_asset->data.primitives[index].has_vertex_colors;
        result = henka_mesh_create_from_model_data(manager->engine, &primitive_model, &out_asset->primitive_meshes[index]);
        if (result != HENKA_SUCCESS)
        {
            henka_assets_destroy_gltf_scene_payload(out_asset);
            henka_assets_rollback_texture_transaction(
                manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
            return result;
        }
        out_asset->primitive_meshes[index]->asset_manager_owned = true;
    }
    return HENKA_SUCCESS;
}

henka_result henka_assets_load_gltf_scene_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* shader,
    henka_gltf_scene_asset** out_asset)
{
    char* key = NULL;
    char* source_path = NULL;
    char* display_name = NULL;
    henka_gltf_scene_asset* asset = NULL;
    henka_result result;
    size_t initial_texture_count;
    uint64_t initial_resident_bytes;
    uint64_t initial_uploaded_bytes;

    if (manager == NULL || path == NULL || shader == NULL || out_asset == NULL || *out_asset != NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    initial_texture_count = manager->texture_count;
    initial_resident_bytes = manager->texture_resident_bytes;
    initial_uploaded_bytes = manager->texture_uploaded_bytes;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS) return result;
    result = henka_assets_normalize_source_path(path, &source_path);
    if (result != HENKA_SUCCESS) { henka_free(key); return result; }
    asset = henka_asset_manager_find_gltf_scene_entry(manager, key);
    if (asset != NULL)
    {
        if (asset->shader != shader)
        {
            henka_free(key);
            henka_free(source_path);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        *out_asset = asset;
        henka_free(key);
        henka_free(source_path);
        return HENKA_SUCCESS;
    }
    asset = henka_calloc(1U, sizeof(*asset));
    if (asset == NULL)
    {
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    result = henka_assets_build_gltf_scene_payload(manager, source_path, shader, asset);
    if (result != HENKA_SUCCESS)
    {
        henka_assets_rollback_texture_transaction(
            manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
        henka_free(asset);
        henka_free(key);
        henka_free(source_path);
        return result;
    }
    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_assets_destroy_gltf_scene_payload(asset);
        henka_assets_rollback_texture_transaction(
            manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
        henka_free(asset);
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (manager->gltf_scene_count == manager->gltf_scene_capacity)
    {
        result = henka_asset_manager_grow_gltf_scenes(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_assets_destroy_gltf_scene_payload(asset);
            henka_assets_rollback_texture_transaction(
                manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
            henka_free(display_name);
            henka_free(asset);
            henka_free(key);
            henka_free(source_path);
            return result;
        }
    }
    asset->key = key;
    asset->source_path = source_path;
    asset->display_name = display_name;
    asset->revision = 1U;
    asset->metadata.type = HENKA_ASSET_TYPE_GLTF_SCENE;
    asset->metadata.source_path = source_path;
    asset->metadata.display_name = display_name;
    asset->metadata.loaded = true;
    asset->metadata.fallback = false;
    asset->metadata.reload_supported = true;
    henka_asset_set_summary(&asset->metadata,
        "glTF scene imported with manager-owned primitive meshes and semantic material dependencies.", "");
    manager->gltf_scene_entries[manager->gltf_scene_count++] = asset;
    *out_asset = asset;
    return HENKA_SUCCESS;
}

henka_result henka_assets_load_prefab_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* inline_material_shader,
    henka_prefab** out_prefab)
{
    char* key = NULL;
    char* source_path = NULL;
    char* display_name = NULL;
    henka_asset_prefab_entry* entry = NULL;
    henka_prefab* prefab = NULL;
    henka_result result;

    if (manager == NULL || manager->engine == NULL || path == NULL ||
        out_prefab == NULL || *out_prefab != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_assets_normalize_source_path(path, &source_path);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        return result;
    }

    entry = henka_asset_manager_find_prefab_entry(manager, key);
    if (entry != NULL)
    {
        *out_prefab = entry->prefab;
        henka_free(key);
        henka_free(source_path);
        return HENKA_SUCCESS;
    }

    result = henka_prefab_load_file(
        manager,
        inline_material_shader,
        henka_engine_get_asset_base_path(manager->engine),
        source_path,
        &prefab);
    if (result != HENKA_SUCCESS)
    {
        henka_free(key);
        henka_free(source_path);
        return result;
    }

    display_name = henka_asset_copy_display_name(source_path);
    if (display_name == NULL)
    {
        henka_prefab_destroy(prefab);
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    entry = henka_calloc(1U, sizeof(*entry));
    if (entry == NULL)
    {
        henka_free(display_name);
        henka_prefab_destroy(prefab);
        henka_free(key);
        henka_free(source_path);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    if (manager->prefab_count == manager->prefab_capacity)
    {
        result = henka_asset_manager_grow_prefabs(manager);
        if (result != HENKA_SUCCESS)
        {
            henka_free(entry);
            henka_free(display_name);
            henka_prefab_destroy(prefab);
            henka_free(key);
            henka_free(source_path);
            return result;
        }
    }

    entry->key = key;
    entry->source_path = source_path;
    entry->display_name = display_name;
    entry->prefab = prefab;
    entry->metadata.type = HENKA_ASSET_TYPE_PREFAB;
    entry->metadata.source_path = source_path;
    entry->metadata.display_name = display_name;
    entry->metadata.loaded = true;
    entry->metadata.fallback = false;
    entry->metadata.reload_supported = false;
    henka_asset_set_summary(
        &entry->metadata,
        "Persisted prefab loaded through the project asset-manager authority.",
        "");
    manager->prefab_entries[manager->prefab_count++] = entry;
    *out_prefab = prefab;
    return HENKA_SUCCESS;
}

henka_result henka_assets_reload_prefab_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_shader* inline_material_shader,
    henka_prefab** out_prefab)
{
    char* key = NULL;
    henka_asset_prefab_entry* entry;
    henka_prefab* replacement = NULL;
    henka_result result;

    if (out_prefab != NULL)
    {
        *out_prefab = NULL;
    }
    if (manager == NULL || manager->engine == NULL || path == NULL ||
        out_prefab == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    entry = henka_asset_manager_find_prefab_entry(manager, key);
    henka_free(key);
    if (entry == NULL || entry->prefab == NULL || entry->source_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_prefab_load_file(
        manager,
        inline_material_shader,
        henka_engine_get_asset_base_path(manager->engine),
        entry->source_path,
        &replacement);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_prefab_replace_contents(entry->prefab, replacement);
    if (result != HENKA_SUCCESS)
    {
        henka_prefab_destroy(replacement);
        return result;
    }
    henka_prefab_destroy(replacement);
    entry->metadata.loaded = true;
    entry->metadata.fallback = false;
    entry->metadata.reload_supported = true;
    henka_asset_set_summary(
        &entry->metadata,
        "Persisted prefab reloaded transactionally while preserving the borrowed prefab identity.",
        "");
    *out_prefab = entry->prefab;
    return HENKA_SUCCESS;
}

henka_result henka_assets_reload_gltf_scene_asset(
    henka_asset_manager* manager,
    const char* path,
    henka_gltf_scene_asset** out_asset)
{
    char* key = NULL;
    henka_gltf_scene_asset* asset;
    henka_gltf_scene_asset* candidate;
    henka_material_asset** merged = NULL;
    size_t slots;
    size_t index;
    size_t retired_required;
    size_t retired_capacity;
    uint64_t next_revision;
    size_t initial_texture_count;
    uint64_t initial_resident_bytes;
    uint64_t initial_uploaded_bytes;
    henka_result result;

    if (out_asset != NULL) *out_asset = NULL;
    if (manager == NULL || path == NULL || out_asset == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS) return result;
    asset = henka_asset_manager_find_gltf_scene_entry(manager, key);
    henka_free(key);
    if (asset == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    initial_texture_count = manager->texture_count;
    initial_resident_bytes = manager->texture_resident_bytes;
    initial_uploaded_bytes = manager->texture_uploaded_bytes;
    result = henka_assets_advance_revision(asset->revision, &next_revision);
    if (result != HENKA_SUCCESS) return result;
    for (index = 0U; index < asset->data.material_count; ++index)
    {
        uint64_t next_material_revision;
        if (!asset->material_ready[index]) continue;
        result = henka_assets_advance_revision(asset->material_assets[index]->revision,
            &next_material_revision);
        if (result != HENKA_SUCCESS) return result;
    }
    candidate = henka_calloc(1U, sizeof(*candidate));
    if (candidate == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    result = henka_assets_build_gltf_scene_payload(manager, asset->source_path, asset->shader, candidate);
    if (result != HENKA_SUCCESS) goto failure;

    slots = asset->material_slot_count > candidate->material_slot_count ?
        asset->material_slot_count : candidate->material_slot_count;
    if (slots != 0U)
    {
        if (slots > SIZE_MAX / sizeof(*merged))
        {
            result = HENKA_ERROR_LIMIT;
            goto failure;
        }
        merged = henka_calloc(slots, sizeof(*merged));
        if (merged == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto failure;
        }
        if (asset->material_slot_count != 0U)
            memcpy(merged, asset->material_assets, asset->material_slot_count * sizeof(*merged));
    }
    for (index = 0U; index < candidate->material_slot_count; ++index)
    {
        const uint64_t previous_revision = merged[index] != NULL ? merged[index]->revision : 0U;
        if (!candidate->material_ready[index]) continue;
        result = henka_assets_advance_revision(previous_revision,
            &candidate->material_assets[index]->revision);
        if (result != HENKA_SUCCESS) goto failure;
    }
    if (!henka_checked_size_add(asset->retired_primitive_mesh_count,
            asset->data.primitive_count, &retired_required) ||
        !henka_checked_capacity(asset->retired_primitive_mesh_capacity, retired_required, 8U,
            SIZE_MAX / sizeof(*asset->retired_primitive_meshes), &retired_capacity))
    {
        result = HENKA_ERROR_LIMIT;
        goto failure;
    }
    if (retired_capacity != asset->retired_primitive_mesh_capacity)
    {
        henka_mesh** resized = henka_realloc(asset->retired_primitive_meshes,
            retired_capacity * sizeof(*resized));
        if (resized == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto failure;
        }
        asset->retired_primitive_meshes = resized;
        asset->retired_primitive_mesh_capacity = retired_capacity;
    }

    /* No fallible operations after preflight. Removed source slots retain
     * their borrowed wrappers; only active slots participate in lookup. */
    for (index = 0U; index < candidate->material_slot_count; ++index)
    {
        henka_material_asset* replacement = candidate->material_assets[index];
        if (replacement == NULL) continue;
        if (merged[index] != NULL)
        {
            *merged[index] = *replacement;
            henka_free(replacement);
        }
        else merged[index] = replacement;
        candidate->material_assets[index] = NULL;
    }
    for (index = 0U; index < asset->data.primitive_count; ++index)
        if (asset->primitive_meshes[index] != NULL)
            asset->retired_primitive_meshes[asset->retired_primitive_mesh_count++] =
                asset->primitive_meshes[index];
    henka_model_scene_data_destroy(&asset->data);
    henka_free(asset->primitive_meshes);
    henka_free(asset->materials);
    henka_free(asset->material_assets);
    henka_free(asset->material_ready);
    asset->data = candidate->data;
    asset->primitive_meshes = candidate->primitive_meshes;
    asset->materials = candidate->materials;
    asset->material_ready = candidate->material_ready;
    asset->material_assets = merged;
    asset->material_slot_count = slots;
    henka_free(candidate->material_assets);
    henka_free(candidate);
    asset->revision = next_revision;
    henka_asset_set_summary(&asset->metadata,
        "glTF scene reloaded transactionally while preserving stable scene identity.", "");
    *out_asset = asset;
    return HENKA_SUCCESS;

failure:
    henka_free(merged);
    henka_assets_destroy_gltf_scene_payload(candidate);
    henka_assets_rollback_texture_transaction(
        manager, initial_texture_count, initial_resident_bytes, initial_uploaded_bytes);
    henka_free(candidate);
    return result;
}

henka_result henka_assets_set_gltf_scene_active_scene(
    henka_gltf_scene_asset* asset,
    size_t scene_index)
{
    if (asset == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_model_scene_data_set_active_scene(&asset->data, scene_index);
}

static henka_result henka_assets_instantiate_gltf_scene_node(
    const henka_gltf_scene_asset* asset,
    henka_scene* target_scene,
    int node_index,
    const char* name_prefix,
    size_t* inout_count,
    henka_entity* inout_selection_owner)
{
    const henka_model_scene_node* node;
    size_t primitive_index;
    char name[HENKA_MAX_SCENE_TEXT_BYTES];
    henka_result result;

    if (asset == NULL || target_scene == NULL || inout_count == NULL || inout_selection_owner == NULL || node_index < 0 ||
        (size_t)node_index >= asset->data.node_count) return HENKA_ERROR_INVALID_ARGUMENT;
    node = &asset->data.nodes[node_index];
    for (primitive_index = 0U; primitive_index < asset->data.primitive_count; ++primitive_index)
    {
        henka_entity entity;
        henka_material material;
        const henka_material_asset* material_asset = NULL;
        int written = snprintf(name, sizeof(name), "%s%s%s", name_prefix == NULL ? "" : name_prefix,
            node->name == NULL ? "Node" : node->name,
            asset->data.primitive_count > 1U ? " Primitive" : "");
        if (asset->data.primitives[primitive_index].mesh_index != (uint32_t)node->mesh_index) continue;
        if (*inout_count == SIZE_MAX || written < 0 || (size_t)written >= sizeof(name)) return HENKA_ERROR_LIMIT;
        entity = henka_scene_create_entity_named(target_scene, name);
        if (entity == HENKA_INVALID_ENTITY) return HENKA_ERROR_OUT_OF_MEMORY;
        ++*inout_count;
        if (*inout_selection_owner == HENKA_INVALID_ENTITY)
        {
            *inout_selection_owner = entity;
        }
        else
        {
            result = henka_scene_set_entity_selection_owner(
                target_scene, entity, *inout_selection_owner);
            if (result != HENKA_SUCCESS) return result;
        }
        result = henka_scene_set_entity_mesh(target_scene, entity, asset->primitive_meshes[primitive_index]);
        if (result != HENKA_SUCCESS) return result;
        material = henka_gltf_material_default();
        material.shader = asset->shader;
        if (asset->data.primitives[primitive_index].material_index >= 0 &&
            (size_t)asset->data.primitives[primitive_index].material_index < asset->data.material_count &&
            asset->material_ready[asset->data.primitives[primitive_index].material_index])
        {
            material = asset->materials[asset->data.primitives[primitive_index].material_index];
            material_asset = asset->material_assets[asset->data.primitives[primitive_index].material_index];
        }
        if (material_asset != NULL)
        {
            result = henka_scene_apply_material_asset(
                target_scene, entity, material_asset, material,
                material_asset->revision);
            if (result != HENKA_SUCCESS) return result;
        }
        else
        {
            result = henka_scene_set_entity_material(target_scene, entity, material);
            if (result != HENKA_SUCCESS) return result;
            result = henka_scene_set_entity_material_asset(target_scene, entity, NULL);
            if (result != HENKA_SUCCESS) return result;
        }
        result = henka_scene_set_entity_transform(target_scene, entity, node->world_transform);
        if (result != HENKA_SUCCESS) return result;
    }
    return HENKA_SUCCESS;
}

/* Build an index-ordered adjacency list once. Traverse each active root
 * in the same preorder as the old recursive implementation. */
static henka_result henka_assets_instantiate_gltf_hierarchy(
    const henka_gltf_scene_asset* asset, henka_scene* scene, const char* name_prefix,
    size_t* created_count)
{
    const size_t count = asset->data.node_count;
    const size_t active = asset->data.active_scene_index;
    size_t* first_child = NULL;
    size_t* next_sibling = NULL;
    size_t* stack = NULL;
    unsigned char* visited = NULL;
    size_t index;
    size_t root_index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (asset->data.scene_root_counts == NULL || asset->data.scene_root_offsets == NULL) return result;
    if (count == 0U) return asset->data.scene_root_counts[active] == 0U ? HENKA_SUCCESS : result;
    if (asset->data.nodes == NULL || count - 1U > (size_t)INT_MAX ||
        count > SIZE_MAX / sizeof(*stack)) return HENKA_ERROR_LIMIT;
    first_child = henka_malloc(count * sizeof(*first_child));
    next_sibling = henka_malloc(count * sizeof(*next_sibling));
    stack = henka_malloc(count * sizeof(*stack));
    visited = henka_calloc(count, sizeof(*visited));
    if (first_child == NULL || next_sibling == NULL || stack == NULL || visited == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < count; ++index)
    {
        first_child[index] = SIZE_MAX;
        next_sibling[index] = SIZE_MAX;
    }
    for (index = count; index > 0U;)
    {
        const size_t child = --index;
        const int parent = asset->data.nodes[child].parent_index;
        if (parent < 0) continue;
        if ((size_t)parent >= count) goto cleanup;
        next_sibling[child] = first_child[parent];
        first_child[parent] = child;
    }
    if (asset->data.scene_root_counts[active] != 0U && asset->data.scene_root_nodes == NULL) goto cleanup;
    for (root_index = 0U; root_index < asset->data.scene_root_counts[active]; ++root_index)
    {
        const int root = asset->data.scene_root_nodes[asset->data.scene_root_offsets[active] + root_index];
        henka_entity selection_owner = HENKA_INVALID_ENTITY;
        size_t depth = 0U;
        size_t current;
        if (root < 0 || (size_t)root >= count || asset->data.nodes[root].parent_index >= 0)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        current = (size_t)root;
        for (;;)
        {
            if (visited[current])
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            visited[current] = 1U;
            result = henka_assets_instantiate_gltf_scene_node(asset, scene, (int)current,
                name_prefix, created_count, &selection_owner);
            if (result != HENKA_SUCCESS) goto cleanup;
            if (first_child[current] != SIZE_MAX)
            {
                if (depth >= count)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                stack[depth++] = next_sibling[current];
                current = first_child[current];
                continue;
            }
            if (next_sibling[current] != SIZE_MAX)
            {
                current = next_sibling[current];
                continue;
            }
            while (depth > 0U && stack[depth - 1U] == SIZE_MAX) --depth;
            if (depth == 0U) break;
            current = stack[--depth];
        }
    }
    result = HENKA_SUCCESS;
cleanup:
    henka_free(visited);
    henka_free(stack);
    henka_free(next_sibling);
    henka_free(first_child);
    return result;
}

static bool henka_assets_gltf_node_is_active(
    const henka_gltf_scene_asset* asset,
    int node_index)
{
    size_t root_index;
    size_t guard;
    int current;

    if (asset == NULL || node_index < 0 || (size_t)node_index >= asset->data.node_count ||
        asset->data.active_scene_index >= asset->data.scene_count) return false;
    current = node_index;
    for (guard = 0U; guard < asset->data.node_count; ++guard)
    {
        int parent = asset->data.nodes[current].parent_index;
        if (parent < 0)
        {
            for (root_index = 0U; root_index < asset->data.scene_root_counts[asset->data.active_scene_index]; ++root_index)
                if (asset->data.scene_root_nodes[asset->data.scene_root_offsets[asset->data.active_scene_index] + root_index] == current)
                    return true;
            return false;
        }
        if ((size_t)parent >= asset->data.node_count) return false;
        current = parent;
    }
    return false;
}

static henka_result henka_assets_validate_gltf_scene_light_capacity(
    const henka_gltf_scene_asset* asset,
    const henka_scene* target_scene)
{
    size_t existing_local_light_count = 0U;
    size_t imported_local_light_count = 0U;
    size_t index;

    if (asset == NULL || target_scene == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    existing_local_light_count=henka_scene_get_light_count(target_scene);
    for (index = 0U; index < asset->data.node_count; ++index)
    {
        const henka_model_scene_node* node = &asset->data.nodes[index];
        if (!henka_assets_gltf_node_is_active(asset, (int)index) ||
            node->light_index < 0 || (size_t)node->light_index >= asset->data.light_count)
        {
            continue;
        }
        if (asset->data.lights[node->light_index].type != HENKA_MODEL_SCENE_LIGHT_DIRECTIONAL)
        {
            ++imported_local_light_count;
        }
    }
    if (existing_local_light_count > UINT32_MAX ||
        imported_local_light_count > UINT32_MAX - existing_local_light_count ||
        (henka_scene_get_render_revision(target_scene) == UINT64_MAX && imported_local_light_count > 0U))
    {
        return HENKA_ERROR_LIMIT;
    }
    return HENKA_SUCCESS;
}

static henka_result henka_assets_apply_gltf_scene_bindings(
    const henka_gltf_scene_asset* asset,
    henka_scene* target_scene)
{
    bool camera_applied = false;
    size_t node_index;

    if (asset == NULL || target_scene == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    for (node_index = 0U; node_index < asset->data.node_count; ++node_index)
    {
        const henka_model_scene_node* node = &asset->data.nodes[node_index];
        if (!henka_assets_gltf_node_is_active(asset, (int)node_index)) continue;
        if (!camera_applied && node->camera_index >= 0 &&
            (size_t)node->camera_index < asset->data.camera_count)
        {
            henka_camera camera = asset->data.cameras[node->camera_index].camera;
            henka_vec3 forward = {
                -node->world_matrix.m[8],
                -node->world_matrix.m[9],
                -node->world_matrix.m[10]};
            float length = henka_vec3_length(forward);
            if (isfinite(length) && length > 0.000001f)
            {
                forward = henka_vec3_scale(forward, 1.0f / length);
                camera.position = (henka_vec3){
                    node->world_matrix.m[12], node->world_matrix.m[13], node->world_matrix.m[14]};
                camera.yaw_radians = atan2f(forward.z, forward.x);
                camera.pitch_radians = asinf(fmaxf(-1.0f, fminf(1.0f, forward.y)));
                if (henka_scene_set_camera(target_scene, &camera) != HENKA_SUCCESS)
                {
                    return HENKA_ERROR_LIMIT;
                }
                camera_applied = true;
            }
        }
        if (node->light_index >= 0 && (size_t)node->light_index < asset->data.light_count)
        {
            const henka_model_scene_light* source = &asset->data.lights[node->light_index];
            henka_vec3 direction = {
                -node->world_matrix.m[8],
                -node->world_matrix.m[9],
                -node->world_matrix.m[10]};
            henka_scene_light_desc light = {
                source->type == HENKA_MODEL_SCENE_LIGHT_SPOT ? HENKA_SCENE_LIGHT_SPOT : HENKA_SCENE_LIGHT_POINT,
                {node->world_matrix.m[12], node->world_matrix.m[13], node->world_matrix.m[14]},
                direction,
                source->color,
                source->intensity,
                source->range > 0.0f ? source->range : 10000.0f,
                source->inner_cone_cosine,
                source->outer_cone_cosine,
                true, {0}};
            if (source->type == HENKA_MODEL_SCENE_LIGHT_DIRECTIONAL)
            {
                uint64_t render_revision_before = target_scene->render_revision;
                uint64_t content_revision_before = target_scene->content_revision;

                henka_scene_set_light_color(target_scene, source->color);
                henka_scene_set_light_intensity(target_scene, source->intensity);
                henka_scene_set_light_direction(target_scene, direction);
                if (target_scene->render_revision != render_revision_before + 3U ||
                    target_scene->content_revision != content_revision_before + 3U)
                {
                    return HENKA_ERROR_LIMIT;
                }
            }
            else
            {
                uint32_t light_index = UINT32_MAX;
                henka_result result = henka_scene_add_light(target_scene, light, &light_index);
                if (result != HENKA_SUCCESS) return result;
            }
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_assets_instantiate_gltf_scene(
    henka_asset_manager* manager,
    const henka_gltf_scene_asset* asset,
    henka_scene* target_scene,
    const char* name_prefix,
    size_t* out_entity_count)
{
    size_t created_count = 0U;
    henka_scene* candidate_scene = NULL;
    henka_result result = HENKA_SUCCESS;

    if (out_entity_count != NULL) *out_entity_count = 0U;
    if (manager == NULL || asset == NULL || target_scene == NULL || out_entity_count == NULL ||
        asset->data.active_scene_index >= asset->data.scene_count) return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_validate_gltf_scene_light_capacity(asset, target_scene);
    if (result != HENKA_SUCCESS) return result;
    result = henka_scene_clone(target_scene, &candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_assets_instantiate_gltf_hierarchy(asset, candidate_scene, name_prefix, &created_count);
    if (result != HENKA_SUCCESS)
    {
        henka_scene_destroy(candidate_scene);
        return result;
    }
    result = henka_assets_apply_gltf_scene_bindings(asset, candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        henka_scene_destroy(candidate_scene);
        return result;
    }
    result = henka_scene_replace_contents_structural(target_scene, candidate_scene);
    henka_scene_destroy(candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    *out_entity_count = created_count;
    return HENKA_SUCCESS;
}

henka_result henka_assets_retry_failed_texture(
    henka_asset_manager* manager,
    const char* path,
    henka_texture** out_texture)
{
    henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();
    return henka_assets_retry_failed_texture_with_descriptor(
        manager,
        path,
        &descriptor,
        out_texture);
}

henka_result henka_assets_retry_failed_texture_in_root(
    henka_asset_manager* manager,
    const char* root,
    const char* path,
    const henka_texture_descriptor* descriptor,
    henka_texture** out_texture)
{
    henka_asset_texture_entry* entry;
    henka_texture_descriptor canonical_descriptor;
    char* key;
    char* resolved_path;
    henka_texture* replacement;
    henka_texture_info replacement_info;
    henka_result result;

    if (out_texture != NULL)
    {
        *out_texture = NULL;
    }

    if (manager == NULL ||
        path == NULL ||
        descriptor == NULL ||
        out_texture == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_texture_descriptor_validate(descriptor) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (henka_texture_descriptor_normalize(descriptor,&canonical_descriptor)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    key = NULL;
    result = henka_assets_make_texture_cache_key(
        path,
        &canonical_descriptor,
        &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    entry = (henka_asset_texture_entry*)henka_asset_manager_find_texture_entry_in_root_const(manager, key, root);
    henka_free(key);
    if (entry == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!entry->metadata.fallback || !entry->metadata.reload_supported)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    resolved_path = NULL;
    result = henka_assets_resolve_texture_source(
        manager, entry->source_root,
        entry->source_path,
        &resolved_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    replacement = NULL;
    result = henka_texture_create_from_file_with_descriptor(
        manager->engine,
        resolved_path,
        &entry->descriptor,
        &replacement);
    henka_free(resolved_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    memset(&replacement_info, 0, sizeof(replacement_info));
    if (henka_texture_get_info(replacement, &replacement_info) != HENKA_SUCCESS ||
        ((manager->texture_residency_budget_bytes != 0U &&
            (replacement_info.resident_gpu_bytes > manager->texture_residency_budget_bytes ||
                manager->texture_resident_bytes >
                    manager->texture_residency_budget_bytes - replacement_info.resident_gpu_bytes)) ||
            manager->texture_resident_bytes > UINT64_MAX - replacement_info.resident_gpu_bytes))
    {
        if (manager->texture_budget_rejection_count < UINT32_MAX)
            ++manager->texture_budget_rejection_count;
        henka_texture_destroy(replacement);
        return HENKA_ERROR_LIMIT;
    }

    result = henka_texture_adopt_owned_payload(
        entry->texture,
        replacement);
    if (result != HENKA_SUCCESS)
    {
        henka_texture_destroy(replacement);
        return result;
    }

    entry->owns_texture = true;
    manager->texture_resident_bytes += replacement_info.resident_gpu_bytes;
    entry->resident_gpu_bytes = replacement_info.resident_gpu_bytes;
    entry->metadata.loaded = true;
    entry->metadata.fallback = false;
    entry->metadata.reload_supported = true;
    henka_asset_set_summary(
        &entry->metadata,
        "Texture loaded after a transactional fallback retry while preserving the borrowed texture identity.",
        "");
    *out_texture = entry->texture;
    return HENKA_SUCCESS;
}

henka_result henka_assets_retry_failed_texture_with_descriptor(
    henka_asset_manager* manager, const char* path,
    const henka_texture_descriptor* descriptor, henka_texture** out_texture)
{
    return henka_assets_retry_failed_texture_in_root(manager, NULL, path, descriptor, out_texture);
}

henka_result henka_assets_retry_failed_obj_mesh(
    henka_asset_manager* manager,
    const char* path,
    henka_mesh** out_mesh)
{
    henka_asset_mesh_entry* entry;
    char* key;
    char* resolved_path;
    henka_mesh* replacement;
    henka_result result;

    if (out_mesh != NULL)
    {
        *out_mesh = NULL;
    }

    if (manager == NULL || path == NULL || out_mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    entry = henka_asset_manager_find_mesh_entry(manager, key);
    henka_free(key);
    if (entry == NULL || entry->mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!entry->metadata.fallback)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!entry->owns_mesh || entry->mesh == manager->fallback_mesh ||
        entry->source_path == NULL || entry->source_is_gltf)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    resolved_path = NULL;
    result = henka_assets_resolve_path(
        henka_engine_get_asset_base_path(manager->engine),
        entry->source_path,
        &resolved_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    replacement = NULL;
    result = henka_mesh_create_from_obj(
        manager->engine,
        resolved_path,
        &replacement);
    henka_free(resolved_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    henka_assets_replace_mesh_payload(entry->mesh, replacement);
    entry->metadata.loaded = true;
    entry->metadata.fallback = false;
    entry->metadata.reload_supported = true;
    henka_asset_set_summary(
        &entry->metadata,
        "Mesh loaded after a transactional fallback retry while preserving the borrowed mesh identity.",
        "");
    *out_mesh = entry->mesh;
    return HENKA_SUCCESS;
}

henka_result henka_assets_retry_failed_gltf_mesh(
    henka_asset_manager* manager,
    const char* path,
    henka_mesh** out_mesh)
{
    henka_asset_mesh_entry* entry;
    char* key = NULL;
    char* resolved_path = NULL;
    henka_mesh* replacement = NULL;
    henka_result result;

    if (out_mesh != NULL) *out_mesh = NULL;
    if (manager == NULL || path == NULL || out_mesh == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS) return result;
    entry = henka_asset_manager_find_mesh_entry(manager, key);
    henka_free(key);
    if (entry == NULL || entry->mesh == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!entry->metadata.fallback) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!entry->owns_mesh || entry->mesh == manager->fallback_mesh || entry->source_path == NULL ||
        !entry->source_is_gltf)
        return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_assets_resolve_path(henka_engine_get_asset_base_path(manager->engine), entry->source_path, &resolved_path);
    if (result != HENKA_SUCCESS) return result;
    result = henka_mesh_create_from_gltf(manager->engine, resolved_path, &replacement);
    henka_free(resolved_path);
    if (result != HENKA_SUCCESS) return result;
    henka_assets_replace_mesh_payload(entry->mesh, replacement);
    entry->metadata.loaded = true;
    entry->metadata.fallback = false;
    entry->metadata.reload_supported = true;
    henka_asset_set_summary(&entry->metadata, "glTF mesh loaded after a transactional fallback retry while preserving the borrowed mesh identity.", "");
    *out_mesh = entry->mesh;
    return HENKA_SUCCESS;
}

size_t henka_assets_get_metadata_count(const henka_asset_manager* manager)
{
    if (manager == NULL)
    {
        return 0U;
    }

    return manager->shader_count + manager->texture_count + manager->mesh_count +
        manager->audio_count + manager->material_count + manager->gltf_scene_count +
        manager->prefab_count;
}

henka_result henka_assets_get_texture_at_metadata_index(
    const henka_asset_manager* manager, size_t index, henka_texture** out_texture)
{
    if (out_texture) *out_texture = NULL;
    if (!manager || !out_texture || index < manager->shader_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    index -= manager->shader_count;
    if (index >= manager->texture_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_texture = manager->texture_entries[index].texture;
    return *out_texture != NULL ? HENKA_SUCCESS : HENKA_ERROR_INVALID_STATE;
}

henka_result henka_assets_get_metadata_at_index(
    const henka_asset_manager* manager,
    size_t index,
    henka_asset_metadata* out_metadata)
{
    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (index < manager->shader_count)
    {
        *out_metadata = manager->shader_entries[index].metadata;
        return HENKA_SUCCESS;
    }

    index -= manager->shader_count;
    if (index < manager->texture_count)
    {
        *out_metadata = manager->texture_entries[index].metadata;
        return HENKA_SUCCESS;
    }

    index -= manager->texture_count;
    if (index < manager->mesh_count)
    {
        *out_metadata = manager->mesh_entries[index].metadata;
        return HENKA_SUCCESS;
    }

    index -= manager->mesh_count;
    if (index < manager->audio_count)
    {
        *out_metadata = manager->audio_entries[index].metadata;
        return HENKA_SUCCESS;
    }

    index -= manager->audio_count;
    if (index < manager->material_count)
    {
        *out_metadata = manager->material_entries[index]->metadata;
        return HENKA_SUCCESS;
    }

    index -= manager->material_count;
    if (index < manager->gltf_scene_count)
    {
        *out_metadata = manager->gltf_scene_entries[index]->metadata;
        return HENKA_SUCCESS;
    }

    index -= manager->gltf_scene_count;
    if (index < manager->prefab_count)
    {
        *out_metadata = manager->prefab_entries[index]->metadata;
        return HENKA_SUCCESS;
    }

    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_assets_get_shader_metadata(
    const henka_asset_manager* manager,
    const henka_shader* shader,
    henka_asset_metadata* out_metadata)
{
    size_t index;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || shader == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < manager->shader_count; ++index)
    {
        if (manager->shader_entries[index].shader == shader)
        {
            *out_metadata = manager->shader_entries[index].metadata;
            return HENKA_SUCCESS;
        }
    }

    return HENKA_ERROR_UNKNOWN;
}

henka_result henka_assets_get_texture_metadata(
    const henka_asset_manager* manager,
    const henka_texture* texture,
    henka_asset_metadata* out_metadata)
{
    size_t index;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || texture == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (texture == manager->error_texture)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < manager->texture_count; ++index)
    {
        if (manager->texture_entries[index].texture == texture)
        {
            *out_metadata = manager->texture_entries[index].metadata;
            return HENKA_SUCCESS;
        }
    }

    return HENKA_ERROR_UNKNOWN;
}

henka_result henka_assets_get_mesh_metadata(
    const henka_asset_manager* manager,
    const henka_mesh* mesh,
    henka_asset_metadata* out_metadata)
{
    size_t index;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || mesh == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (mesh == manager->fallback_mesh)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < manager->mesh_count; ++index)
    {
        if (manager->mesh_entries[index].mesh == mesh)
        {
            *out_metadata = manager->mesh_entries[index].metadata;
            return HENKA_SUCCESS;
        }
    }

    return HENKA_ERROR_UNKNOWN;
}

henka_result henka_assets_get_audio_metadata(
    const henka_asset_manager* manager,
    const henka_audio_clip* clip,
    henka_asset_metadata* out_metadata)
{
    size_t index;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || clip == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < manager->audio_count; ++index)
    {
        if (manager->audio_entries[index].clip == clip)
        {
            *out_metadata = manager->audio_entries[index].metadata;
            return HENKA_SUCCESS;
        }
    }

    return HENKA_ERROR_UNKNOWN;
}

henka_result henka_assets_get_audio_stream_metadata(
    const henka_asset_manager* manager,
    const henka_audio_stream* stream,
    henka_asset_metadata* out_metadata)
{
    size_t index;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || stream == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < manager->audio_count; ++index)
    {
        if (manager->audio_entries[index].stream == stream)
        {
            *out_metadata = manager->audio_entries[index].metadata;
            return HENKA_SUCCESS;
        }
    }

    return HENKA_ERROR_UNKNOWN;
}

henka_result henka_assets_get_texture_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata)
{
    char* key;
    const henka_asset_texture_entry* entry;
    henka_result result;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || path == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    entry = henka_asset_manager_find_texture_entry_const(
        manager,
        key);
    henka_free(key);
    if (entry == NULL)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    *out_metadata = entry->metadata;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_mesh_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata)
{
    char* key;
    const henka_asset_mesh_entry* entry;
    henka_result result;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || path == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    entry = henka_asset_manager_find_mesh_entry_const(
        manager,
        key);
    henka_free(key);
    if (entry == NULL)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    *out_metadata = entry->metadata;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_audio_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata)
{
    char* key;
    const henka_asset_audio_entry* entry;
    henka_result result;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || path == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    entry = henka_asset_manager_find_audio_entry_const(manager, key);
    henka_free(key);
    if (entry == NULL)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    *out_metadata = entry->metadata;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_material_asset_for_path(
    const henka_asset_manager* manager,
    const char* path,
    const henka_material_asset** out_asset)
{
    char* key;
    const henka_material_asset* entry;
    henka_result result;

    if (out_asset != NULL)
    {
        *out_asset = NULL;
    }
    if (manager == NULL || path == NULL || out_asset == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    entry = henka_asset_manager_find_material_entry_const(manager, key);
    henka_free(key);
    if (entry == NULL)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    *out_asset = entry;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_material_metadata(
    const henka_asset_manager* manager,
    const henka_material_asset* asset,
    henka_asset_metadata* out_metadata)
{
    size_t index;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }
    if (manager == NULL || asset == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < manager->material_count; ++index)
    {
        const henka_material_asset* entry = manager->material_entries[index];
        if (entry == asset)
        {
            *out_metadata = entry->metadata;
            return HENKA_SUCCESS;
        }
    }
    /* Embedded glTF-scene material slots do not have an independently
     * resolvable material identity. Callers must not persist a path that
     * cannot be reconstructed by the standalone material lookup. */
    return HENKA_ERROR_UNKNOWN;
}

henka_result henka_assets_get_material_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata)
{
    char* key;
    const henka_material_asset* entry;
    henka_result result;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }

    if (manager == NULL || path == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    entry = henka_asset_manager_find_material_entry_const(manager, key);
    henka_free(key);
    if (entry == NULL)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    *out_metadata = entry->metadata;
    return HENKA_SUCCESS;
}

henka_result henka_assets_get_prefab_metadata(
    const henka_asset_manager* manager,
    const henka_prefab* prefab,
    henka_asset_metadata* out_metadata)
{
    size_t index;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }
    if (manager == NULL || prefab == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < manager->prefab_count; ++index)
    {
        const henka_asset_prefab_entry* entry = manager->prefab_entries[index];
        if (entry->prefab == prefab)
        {
            *out_metadata = entry->metadata;
            return HENKA_SUCCESS;
        }
    }

    return HENKA_ERROR_UNKNOWN;
}

henka_result henka_assets_get_prefab_metadata_for_path(
    const henka_asset_manager* manager,
    const char* path,
    henka_asset_metadata* out_metadata)
{
    char* key;
    const henka_asset_prefab_entry* entry;
    henka_result result;

    if (out_metadata != NULL)
    {
        memset(out_metadata, 0, sizeof(*out_metadata));
    }
    if (manager == NULL || path == NULL || out_metadata == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    key = NULL;
    result = henka_assets_make_canonical_key(path, &key);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    entry = henka_asset_manager_find_prefab_entry_const(manager, key);
    henka_free(key);
    if (entry == NULL)
    {
        return HENKA_ERROR_UNKNOWN;
    }

    *out_metadata = entry->metadata;
    return HENKA_SUCCESS;
}

henka_texture* henka_assets_get_white_texture(henka_asset_manager* manager)
{
    if (manager == NULL)
    {
        return NULL;
    }

    return manager->white_texture;
}

henka_texture* henka_assets_get_error_texture(henka_asset_manager* manager)
{
    if (manager == NULL)
    {
        return NULL;
    }

    return manager->error_texture;
}

henka_mesh* henka_assets_get_fallback_mesh(henka_asset_manager* manager)
{
    if (manager == NULL)
    {
        return NULL;
    }

    return manager->fallback_mesh;
}

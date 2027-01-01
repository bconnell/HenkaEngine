#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include <henka/core.h>
#include <henka/memory.h>
#include <henka/camera.h>
#include <henka/scene.h>
#include <henka/scene_document.h>
#include <henka/scene2d_runtime.h>

#include "../engine/src/core/memory_internal.h"

static FILE* test_scene_document_open_file(const char* path, const char* mode)
{
#if defined(_WIN32)
    FILE* file = NULL;
    if (fopen_s(&file, path, mode) != 0) return NULL;
    return file;
#else
    return fopen(path, mode);
#endif
}

static bool test_scene_document_files_equal(const char* left_path, const char* right_path)
{
    FILE* left = fopen(left_path, "rb");
    FILE* right = fopen(right_path, "rb");
    unsigned char left_buffer[256];
    unsigned char right_buffer[256];
    size_t left_size;
    size_t right_size;
    bool equal = true;

    if (left == NULL || right == NULL)
    {
        if (left != NULL) fclose(left);
        if (right != NULL) fclose(right);
        return false;
    }
    do
    {
        left_size = fread(left_buffer, 1U, sizeof(left_buffer), left);
        right_size = fread(right_buffer, 1U, sizeof(right_buffer), right);
        if (left_size != right_size || memcmp(left_buffer, right_buffer, left_size) != 0)
        {
            equal = false;
            break;
        }
    } while (left_size != 0U);
    if (fgetc(left) != EOF || fgetc(right) != EOF)
    {
        equal = false;
    }
    fclose(left);
    fclose(right);
    return equal;
}

static bool test_scene_document_write_bytes(const char* path, const void* data, size_t size)
{
    FILE* file = fopen(path, "wb");
    bool result;
    if (file == NULL)
    {
        return false;
    }
    result = fwrite(data, 1U, size, file) == size;
    if (fclose(file) != 0)
    {
        result = false;
    }
    return result;
}

static bool test_scene_document_patch_u32(const char* path, long offset, uint32_t value)
{
    unsigned char bytes[4];
    FILE* file = fopen(path, "r+b");
    bool result;
    if (file == NULL)
    {
        return false;
    }
    bytes[0] = (unsigned char)(value & UINT32_C(0xFF));
    bytes[1] = (unsigned char)((value >> 8U) & UINT32_C(0xFF));
    bytes[2] = (unsigned char)((value >> 16U) & UINT32_C(0xFF));
    bytes[3] = (unsigned char)((value >> 24U) & UINT32_C(0xFF));
    result = fseek(file, offset, SEEK_SET) == 0 &&
        fwrite(bytes, 1U, sizeof(bytes), file) == sizeof(bytes);
    if (fclose(file) != 0)
    {
        result = false;
    }
    return result;
}

static bool test_scene_document_legacy_write_u16(
    unsigned char* buffer,
    size_t capacity,
    size_t* position,
    uint16_t value)
{
    if (buffer == NULL || position == NULL || *position > capacity - 2U)
    {
        return false;
    }
    buffer[(*position)++] = (unsigned char)(value & 0xFFU);
    buffer[(*position)++] = (unsigned char)((value >> 8U) & 0xFFU);
    return true;
}

static bool test_scene_document_legacy_write_u32(
    unsigned char* buffer,
    size_t capacity,
    size_t* position,
    uint32_t value)
{
    size_t index;
    if (buffer == NULL || position == NULL || *position > capacity - 4U)
    {
        return false;
    }
    for (index = 0U; index < 4U; ++index)
    {
        buffer[(*position)++] = (unsigned char)((value >> (index * 8U)) & 0xFFU);
    }
    return true;
}

static bool test_scene_document_legacy_write_u64(
    unsigned char* buffer,
    size_t capacity,
    size_t* position,
    uint64_t value)
{
    size_t index;
    if (buffer == NULL || position == NULL || *position > capacity - 8U)
    {
        return false;
    }
    for (index = 0U; index < 8U; ++index)
    {
        buffer[(*position)++] = (unsigned char)((value >> (index * 8U)) & 0xFFU);
    }
    return true;
}

static bool test_scene_document_legacy_write_float(
    unsigned char* buffer,
    size_t capacity,
    size_t* position,
    float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return test_scene_document_legacy_write_u32(buffer, capacity, position, bits);
}

static bool test_scene_document_legacy_write_string(
    unsigned char* buffer,
    size_t capacity,
    size_t* position,
    const char* value)
{
    const size_t length = strlen(value);
    return length <= UINT16_MAX &&
        test_scene_document_legacy_write_u16(buffer, capacity, position, (uint16_t)length) &&
        *position <= capacity - length &&
        (memcpy(buffer + *position, value, length), *position += length, true);
}

static uint32_t test_scene_document_legacy_checksum(
    const unsigned char* data,
    size_t size)
{
    uint32_t checksum = UINT32_C(0xFFFFFFFF);
    size_t index;
    for (index = 0U; index < size; ++index)
    {
        uint32_t bit;
        checksum ^= data[index];
        for (bit = 0U; bit < 8U; ++bit)
        {
            checksum = (checksum & 1U) != 0U
                ? (checksum >> 1U) ^ UINT32_C(0xEDB88320)
                : checksum >> 1U;
        }
    }
    return ~checksum;
}

static bool test_scene_document_write_v16_or_v17_fixture(
    const char* current_path,
    const char* legacy_path,
    uint32_t version)
{
    FILE* file = NULL;
    unsigned char* data = NULL;
    long file_length;
    size_t size;
    size_t payload_size;
    size_t name_prefix_size;
    const uint16_t name_length = (uint16_t)strlen(HENKA_SCENE_DOCUMENT_DEFAULT_NAME);
    uint32_t checksum;
    size_t index;
    bool result = false;

    if (current_path == NULL || legacy_path == NULL ||
        (version != 16U && version != 17U && version != 18U && version != 19U && version != 20U && version != 21U && version != 22U && version != 23U && version != 24U && version != 25U))
    {
        return false;
    }
#if defined(_WIN32)
    if (fopen_s(&file, current_path, "rb") != 0)
    {
        file = NULL;
    }
#else
    file = fopen(current_path, "rb");
#endif
    if (file == NULL || fseek(file, 0L, SEEK_END) != 0 ||
        (file_length = ftell(file)) < 42L || fseek(file, 0L, SEEK_SET) != 0)
    {
        if (file != NULL) fclose(file);
        return false;
    }
    size = (size_t)file_length;
    data = (unsigned char*)malloc(size);
    if (data == NULL || fread(data, 1U, size, file) != size)
    {
        free(data);
        fclose(file);
        return false;
    }
    if (fclose(file) != 0)
    {
        free(data);
        return false;
    }

    name_prefix_size = sizeof(uint16_t) + (size_t)name_length;
    if (size - 40U < name_prefix_size + 52U ||
        data[size - name_prefix_size] != (unsigned char)(name_length & 0xFFU) ||
        data[size - name_prefix_size + 1U] != (unsigned char)((name_length >> 8U) & 0xFFU) ||
        memcmp(
            data + size - name_length,
            HENKA_SCENE_DOCUMENT_DEFAULT_NAME,
            name_length) != 0)
    {
        free(data);
        return false;
    }
    if (version >= 17U)
    {
        const size_t removed = version >= 19U ? 0U : (version == 18U ? 4U : 52U);
        memmove(data + size - name_prefix_size - removed,
            data + size - name_prefix_size, name_prefix_size);
        size -= removed;
    }
    else
    {
        size -= name_prefix_size + 52U;
    }
    payload_size = size - 40U;
    data[4] = (unsigned char)version;
    data[5] = 0U;
    data[6] = 0U;
    data[7] = 0U;
    for (index = 0U; index < sizeof(uint64_t); ++index)
    {
        data[12U + index] = (unsigned char)(((uint64_t)payload_size >> (index * 8U)) & 0xFFU);
    }
    checksum = test_scene_document_legacy_checksum(data + 40U, payload_size);
    for (index = 0U; index < sizeof(uint32_t); ++index)
    {
        data[32U + index] = (unsigned char)((checksum >> (index * 8U)) & 0xFFU);
    }
    result = test_scene_document_write_bytes(legacy_path, data, size);
    free(data);
    return result;
}

static bool test_scene_document_name_api(void)
{
    const char* path = "build/test_tmp/scene_document_name.hscene";
    henka_scene_document* document = NULL;
    henka_scene_document* loaded = NULL;
    henka_scene_document* copied = NULL;
    char name[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    char oversized[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES + 1U];
    char short_output[4] = {'x', 'x', 'x', '\0'};
    char inspection[256];
    size_t inspection_size = 0U;
    bool success = false;

    (void)remove(path);
    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_document_create(&loaded) != HENKA_SUCCESS ||
        henka_scene_document_create(&copied) != HENKA_SUCCESS ||
        henka_scene_document_get_name(document, name, sizeof(name)) != HENKA_SUCCESS ||
        strcmp(name, HENKA_SCENE_DOCUMENT_DEFAULT_NAME) != 0 ||
        henka_scene_document_get_name(document, short_output, sizeof(short_output)) != HENKA_ERROR_LIMIT ||
        strcmp(short_output, "xxx") != 0 ||
        henka_scene_document_set_name(document, "") != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_scene_document_set_name(document, "invalid\nname") != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_scene_document_set_name(document, "invalid\tname") != HENKA_ERROR_INVALID_ARGUMENT)
    {
        goto cleanup;
    }
    memset(oversized, 'X', sizeof(oversized));
    oversized[sizeof(oversized) - 1U] = '\0';
    if (henka_scene_document_set_name(document, oversized) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_scene_document_get_name(document, name, sizeof(name)) != HENKA_SUCCESS ||
        strcmp(name, HENKA_SCENE_DOCUMENT_DEFAULT_NAME) != 0 ||
        henka_scene_document_set_name(document, "Highlands Workshop 03") != HENKA_SUCCESS ||
        henka_scene_document_copy(copied, document) != HENKA_SUCCESS ||
        henka_scene_document_save_file(document, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_get_name(loaded, name, sizeof(name)) != HENKA_SUCCESS ||
        strcmp(name, "Highlands Workshop 03") != 0 ||
        henka_scene_document_format_inspection(
            copied, inspection, sizeof(inspection), &inspection_size) != HENKA_SUCCESS ||
        strstr(inspection, "HSCN version=28 name=Highlands Workshop 03") == NULL ||
        henka_scene_document_clear(document) != HENKA_SUCCESS ||
        henka_scene_document_get_name(document, name, sizeof(name)) != HENKA_SUCCESS ||
        strcmp(name, HENKA_SCENE_DOCUMENT_DEFAULT_NAME) != 0)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    (void)remove(path);
    henka_scene_document_destroy(copied);
    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(document);
    return success;
}

static bool test_scene_document_legacy_read_u16(
    const unsigned char* buffer,
    size_t capacity,
    size_t* position,
    uint16_t* out_value)
{
    if (buffer == NULL || position == NULL || out_value == NULL ||
        *position > capacity || sizeof(uint16_t) > capacity - *position)
    {
        return false;
    }
    *out_value = (uint16_t)buffer[*position] |
        (uint16_t)((uint16_t)buffer[*position + 1U] << 8U);
    *position += sizeof(uint16_t);
    return true;
}

static bool test_scene_document_legacy_read_u32(
    const unsigned char* buffer,
    size_t capacity,
    size_t* position,
    uint32_t* out_value)
{
    uint32_t value = 0U;
    size_t index;

    if (buffer == NULL || position == NULL || out_value == NULL ||
        *position > capacity || sizeof(uint32_t) > capacity - *position)
    {
        return false;
    }
    for (index = 0U; index < sizeof(uint32_t); ++index)
    {
        value |= (uint32_t)buffer[*position + index] << (index * 8U);
    }
    *position += sizeof(uint32_t);
    *out_value = value;
    return true;
}

static bool test_scene_document_legacy_skip_bytes(
    const unsigned char* buffer,
    size_t capacity,
    size_t* position,
    size_t bytes)
{
    if (buffer == NULL || position == NULL || *position > capacity ||
        bytes > capacity - *position)
    {
        return false;
    }
    *position += bytes;
    return true;
}

static bool test_scene_document_legacy_skip_string(
    const unsigned char* buffer,
    size_t capacity,
    size_t* position)
{
    uint16_t length;

    return test_scene_document_legacy_read_u16(
               buffer, capacity, position, &length) &&
        test_scene_document_legacy_skip_bytes(
            buffer, capacity, position, (size_t)length);
}

static bool test_scene_document_legacy_compact_current_extensions(
    unsigned char* data,
    size_t source_size,
    size_t object_count,
    bool remove_prefab_transform_extension,
    bool remove_texture_extensions,
    bool remove_capsule_extensions,
    size_t* out_size)
{
    const size_t header_bytes = 40U;
    const size_t material_prefix_bytes =
        10U * sizeof(uint32_t) +
        9U * sizeof(uint32_t) +
        24U * sizeof(uint32_t) +
        sizeof(uint32_t);
    const size_t material_texture_count = 7U;
    size_t read_position = header_bytes;
    size_t write_position = header_bytes;
    size_t suffix_end = source_size;
    size_t object_index;
    uint32_t source_format_version;

    if (data == NULL || out_size == NULL || source_size < header_bytes ||
        object_count > (source_size - header_bytes) /
            (2U * sizeof(uint64_t) + sizeof(uint32_t)) ||
        !test_scene_document_legacy_read_u32(
            data, source_size, &(size_t){4U}, &source_format_version))
    {
        return false;
    }

    for (object_index = 0U; object_index < object_count; ++object_index)
    {
        const size_t object_start = read_position;
        const size_t current_physics_bytes = 76U;
        size_t prefab_extension_start;
        size_t prefab_extension_end;
        size_t prefab_transform_start;
        size_t prefab_transform_end;
        size_t prefab_copy_start;
        size_t prefab_copy_end;
        size_t texture_extension_start;
        size_t texture_extension_end;
        size_t capsule_extension_start;
        size_t capsule_extension_end;
        size_t physics_start;
        size_t object_end;
        size_t prefix_bytes;
        size_t middle_bytes;
        size_t suffix_bytes;
        uint32_t behavior_count;
        size_t texture_index;
        size_t behavior_index;

        if (!test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position,
                2U * sizeof(uint64_t) + sizeof(uint32_t)) ||
            !test_scene_document_legacy_skip_string(
                data, source_size, &read_position) ||
            !test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position,
                10U * sizeof(uint32_t) + 2U * sizeof(uint32_t) +
                    3U * sizeof(uint32_t)) ||
            !test_scene_document_legacy_skip_string(
                data, source_size, &read_position) ||
            !test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position, sizeof(uint32_t)))
        {
            return false;
        }
        prefab_extension_start = read_position;
        if (!test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position,
                3U * sizeof(uint64_t) + sizeof(uint32_t) +
                    10U * sizeof(uint32_t)))
        {
            return false;
        }
        prefab_extension_end = read_position;
        prefab_transform_start = prefab_extension_start +
            3U * sizeof(uint64_t);
        prefab_transform_end = prefab_transform_start + sizeof(uint32_t) +
            10U * sizeof(uint32_t);
        prefab_copy_start = remove_prefab_transform_extension
            ? prefab_transform_start : prefab_extension_start;
        prefab_copy_end = remove_prefab_transform_extension
            ? prefab_transform_end : prefab_extension_end;
        if (!test_scene_document_legacy_skip_string(
                data, source_size, &read_position) ||
            !test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position, material_prefix_bytes))
        {
            return false;
        }
        texture_extension_start = read_position;
        if (!test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position, sizeof(uint32_t)))
        {
            return false;
        }
        for (texture_index = 0U;
             texture_index < material_texture_count;
             ++texture_index)
        {
            if (!test_scene_document_legacy_skip_string(
                    data, source_size, &read_position))
            {
                return false;
            }
        }
        texture_extension_end = read_position;
        if (!test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position, sizeof(uint32_t)) ||
            !test_scene_document_legacy_skip_string(
                data, source_size, &read_position))
        {
            return false;
        }
        physics_start = read_position;
        if (!test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position, current_physics_bytes) ||
            !test_scene_document_legacy_skip_string(
                data, source_size, &read_position) ||
            !test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position, 5U * sizeof(uint32_t)) ||
            !test_scene_document_legacy_read_u32(
                data, source_size, &read_position, &behavior_count))
        {
            return false;
        }
        capsule_extension_start = physics_start + 6U * sizeof(uint32_t);
        capsule_extension_end = capsule_extension_start + 2U * sizeof(uint32_t);
        for (behavior_index = 0U;
             behavior_index < (size_t)behavior_count;
             ++behavior_index)
        {
            if (!test_scene_document_legacy_skip_bytes(
                    data, source_size, &read_position,
                    sizeof(uint32_t) + sizeof(uint64_t) + sizeof(uint32_t)) ||
                !test_scene_document_legacy_skip_string(
                    data, source_size, &read_position))
            {
                return false;
            }
        }
        if (!test_scene_document_legacy_skip_bytes(
                data, source_size, &read_position,
                8U * sizeof(uint32_t) + 2U * sizeof(uint32_t)))
        {
            return false;
        }
        object_end = read_position;
        if (object_end < capsule_extension_end ||
            texture_extension_start < object_start ||
            texture_extension_end < texture_extension_start ||
            capsule_extension_start < texture_extension_end ||
            capsule_extension_end < capsule_extension_start ||
            prefab_extension_start < object_start ||
            prefab_extension_end < prefab_extension_start ||
            prefab_transform_start < prefab_extension_start ||
            prefab_transform_end < prefab_transform_start ||
            prefab_transform_end > prefab_extension_end ||
            texture_extension_start < prefab_copy_end ||
            write_position > source_size)
        {
            return false;
        }
        prefix_bytes = prefab_copy_start - object_start;
        middle_bytes = (remove_texture_extensions ? texture_extension_start :
            remove_capsule_extensions ? capsule_extension_start : object_end) -
            prefab_copy_end;
        suffix_bytes = remove_capsule_extensions ?
            object_end - capsule_extension_end : 0U;
        if (prefix_bytes > source_size - write_position ||
            middle_bytes > source_size - write_position - prefix_bytes ||
            suffix_bytes > source_size - write_position - prefix_bytes - middle_bytes)
        {
            return false;
        }
        memmove(
            data + write_position,
            data + object_start,
            prefix_bytes);
        write_position += prefix_bytes;
        if (middle_bytes > 0U)
        {
            memmove(
                data + write_position,
                data + prefab_copy_end,
                middle_bytes);
            write_position += middle_bytes;
        }
        if (remove_texture_extensions)
        {
            const size_t post_texture_bytes = (remove_capsule_extensions ?
                capsule_extension_start : object_end) - texture_extension_end;
            if (post_texture_bytes > source_size - write_position)
            {
                return false;
            }
            memmove(
                data + write_position,
                data + texture_extension_end,
                post_texture_bytes);
            write_position += post_texture_bytes;
        }
        if (remove_capsule_extensions)
        {
            memmove(
                data + write_position,
                data + capsule_extension_end,
                suffix_bytes);
            write_position += suffix_bytes;
        }
    }

    if (source_format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V17)
    {
        const size_t scene_name_length = strlen(HENKA_SCENE_DOCUMENT_DEFAULT_NAME);
        const size_t scene_name_extension_bytes = sizeof(uint16_t) + scene_name_length;
        size_t scene_name_prefix_position;

        /* These legacy fixtures are derived from the default-named source. */
        if (source_size < scene_name_extension_bytes)
        {
            return false;
        }
        scene_name_prefix_position = source_size - scene_name_extension_bytes;
        if (
            data[scene_name_prefix_position] != (unsigned char)(scene_name_length & 0xFFU) ||
            data[scene_name_prefix_position + 1U] !=
                (unsigned char)((scene_name_length >> 8U) & 0xFFU) ||
            memcmp(
                data + scene_name_prefix_position + sizeof(uint16_t),
                HENKA_SCENE_DOCUMENT_DEFAULT_NAME,
                scene_name_length) != 0)
        {
            return false;
        }
        /* Legacy fixtures omit the v17 name, v18 weather and v19 phase trailers. */
        if (source_format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V18)
        {
            const size_t trailer = source_format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V19 ? 52U : 48U;
            if (scene_name_prefix_position < trailer) return false;
            scene_name_prefix_position -= trailer;
        }
        suffix_end = scene_name_prefix_position;
    }

    if (write_position > read_position || suffix_end < read_position)
    {
        return false;
    }
    memmove(
        data + write_position,
        data + read_position,
        suffix_end - read_position);
    write_position += suffix_end - read_position;
    *out_size = write_position;
    return true;
}

static bool test_scene_document_patch_u64_and_checksum(
    const char* path,
    long payload_offset,
    uint64_t value)
{
    FILE* file = fopen(path, "r+b");
    unsigned char* data = NULL;
    long length;
    size_t size;
    size_t index;
    bool result = false;
    if (file == NULL || fseek(file, 0L, SEEK_END) != 0 ||
        (length = ftell(file)) < 40L || fseek(file, 0L, SEEK_SET) != 0)
    {
        if (file != NULL) fclose(file);
        return false;
    }
    size = (size_t)length;
    if ((uint64_t)payload_offset > (uint64_t)size ||
        size - (size_t)payload_offset < sizeof(value))
    {
        fclose(file);
        return false;
    }
    data = (unsigned char*)malloc(size);
    if (data != NULL && fread(data, 1U, size, file) == size)
    {
        for (index = 0U; index < sizeof(value); ++index)
        {
            data[(size_t)payload_offset + index] =
                (unsigned char)((value >> (index * 8U)) & UINT64_C(0xFF));
        }
        (void)test_scene_document_legacy_write_u32(
            data,
            size,
            &(size_t){32U},
            test_scene_document_legacy_checksum(data + 40U, size - 40U));
        result = fseek(file, 0L, SEEK_SET) == 0 &&
            fwrite(data, 1U, size, file) == size;
    }
    free(data);
    if (fclose(file) != 0)
    {
        result = false;
    }
    return result;
}

static bool test_scene_document_patch_u32_and_checksum(
    const char* path,
    long payload_offset,
    uint32_t value)
{
    FILE* file = fopen(path, "r+b");
    unsigned char* data = NULL;
    long length;
    size_t size;
    bool result = false;
    if (file == NULL || fseek(file, 0L, SEEK_END) != 0 ||
        (length = ftell(file)) < 40L || fseek(file, 0L, SEEK_SET) != 0)
    {
        if (file != NULL) fclose(file);
        return false;
    }
    size = (size_t)length;
    if ((uint64_t)payload_offset > (uint64_t)size ||
        size - (size_t)payload_offset < sizeof(value))
    {
        fclose(file);
        return false;
    }
    data = (unsigned char*)malloc(size);
    if (data != NULL && fread(data, 1U, size, file) == size)
    {
        (void)test_scene_document_legacy_write_u32(
            data,
            size,
            &(size_t){(size_t)payload_offset},
            value);
        (void)test_scene_document_legacy_write_u32(
            data,
            size,
            &(size_t){32U},
            test_scene_document_legacy_checksum(data + 40U, size - 40U));
        result = fseek(file, 0L, SEEK_SET) == 0 &&
            fwrite(data, 1U, size, file) == size;
    }
    free(data);
    if (fclose(file) != 0)
    {
        result = false;
    }
    return result;
}

static bool test_scene_document_read_name_extension_size(
    FILE* file,
    long file_size,
    size_t* out_extension_size)
{
    unsigned char version_bytes[sizeof(uint32_t)];
    unsigned char name_extension[
        sizeof(uint16_t) + sizeof(HENKA_SCENE_DOCUMENT_DEFAULT_NAME) - 1U];
    const size_t name_length = sizeof(HENKA_SCENE_DOCUMENT_DEFAULT_NAME) - 1U;
    const size_t extension_size = sizeof(uint16_t) + name_length;
    uint32_t format_version;

    if (file == NULL || out_extension_size == NULL || file_size < 40L ||
        fseek(file, 4L, SEEK_SET) != 0 ||
        fread(version_bytes, 1U, sizeof(version_bytes), file) != sizeof(version_bytes))
    {
        return false;
    }
    format_version = (uint32_t)version_bytes[0] |
        ((uint32_t)version_bytes[1] << 8U) |
        ((uint32_t)version_bytes[2] << 16U) |
        ((uint32_t)version_bytes[3] << 24U);
    if (format_version < HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V17)
    {
        *out_extension_size = 0U;
        return true;
    }
    /* This downgrade fixture only supports the name-at-tail v17-v28 layout;
     * conditional v29/v30 appended trailers have separate regression tests. */
    if ((format_version != HENKA_SCENE_DOCUMENT_NATIVE_METADATA_FORMAT_VERSION &&
         format_version != HENKA_SCENE_DOCUMENT_PHYSICS2D_FORMAT_VERSION &&
         format_version != HENKA_SCENE_DOCUMENT_PASSIVE_ANIMATION2D_FORMAT_VERSION &&
         format_version != HENKA_SCENE_DOCUMENT_PARTICLE2D_FORMAT_VERSION &&
         format_version != HENKA_SCENE_DOCUMENT_CAMERA_PRESENTATION2D_FORMAT_VERSION &&
         format_version != HENKA_SCENE_DOCUMENT_PLAYER2D_FORMAT_VERSION &&
         format_version != HENKA_SCENE_DOCUMENT_TILESET2D_FORMAT_VERSION &&
         format_version != HENKA_SCENE_DOCUMENT_TILEMAP2D_FORMAT_VERSION &&
         format_version != HENKA_SCENE_DOCUMENT_SPRITE2D_FORMAT_VERSION &&
         format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V19 &&
         format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V18 &&
         format_version != HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V17) ||
        (uint64_t)file_size < 40U + (uint64_t)extension_size ||
        fseek(file, file_size - (long)extension_size, SEEK_SET) != 0 ||
        fread(name_extension, 1U, extension_size, file) != extension_size ||
        name_extension[0] != (unsigned char)(name_length & 0xFFU) ||
        name_extension[1] != (unsigned char)((name_length >> 8U) & 0xFFU) ||
        memcmp(name_extension + sizeof(uint16_t),
            HENKA_SCENE_DOCUMENT_DEFAULT_NAME, name_length) != 0)
    {
        return false;
    }
    *out_extension_size = extension_size +
        (format_version >= HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V19 ? 52U :
         format_version == HENKA_SCENE_DOCUMENT_LEGACY_FORMAT_VERSION_V18 ? 48U : 0U);
    return true;
}

static bool test_scene_document_patch_weather_value(
    const char* path, size_t field, uint32_t value)
{
    FILE* file = NULL;
    long length = 0L;
    size_t extension_size = 0U;
    bool valid;
    if (field >= 13U)
        return false;
#if defined(_WIN32)
    if (fopen_s(&file, path, "rb") != 0)
        return false;
#else
    file = fopen(path, "rb");
#endif
    if (file == NULL)
        return false;
    valid = fseek(file, 0L, SEEK_END) == 0 &&
        (length = ftell(file)) >= 40L &&
        test_scene_document_read_name_extension_size(file, length, &extension_size) &&
        extension_size == 52U + sizeof(uint16_t) +
            strlen(HENKA_SCENE_DOCUMENT_DEFAULT_NAME) &&
        (size_t)length >= 40U + extension_size;
    if (fclose(file) != 0 || !valid)
        return false;
    return test_scene_document_patch_u32_and_checksum(
        path, length - (long)extension_size + (long)(field * sizeof(uint32_t)), value);
}

static bool test_scene_document_patch_v10_environment_mode(
    const char* path,
    uint32_t mode)
{
    const size_t environment_bytes = 49U * sizeof(uint32_t);
    const size_t render_settings_bytes = 18U * sizeof(uint32_t);
    const size_t render_resources_bytes = 144U * sizeof(uint32_t);
    FILE* file = NULL;
    long length;
    size_t name_extension_size = 0U;
    bool result;

    if (path == NULL ||
#if defined(_WIN32)
        fopen_s(&file, path, "rb") != 0 ||
#else
        (file = fopen(path, "rb")) == NULL ||
#endif
        fseek(file, 0L, SEEK_END) != 0 ||
        (length = ftell(file)) <
            (long)(40U + environment_bytes + render_settings_bytes + render_resources_bytes) ||
        !test_scene_document_read_name_extension_size(
            file, length, &name_extension_size) ||
        (uint64_t)length < (uint64_t)name_extension_size + 40U +
            environment_bytes + render_settings_bytes + render_resources_bytes)
    {
        if (file != NULL) fclose(file);
        return false;
    }
    result = fclose(file) == 0 &&
        test_scene_document_patch_u32_and_checksum(
            path,
            length - (long)name_extension_size -
                (long)environment_bytes - (long)render_settings_bytes -
                (long)render_resources_bytes +
                (long)(11U * sizeof(uint32_t)),
            mode);
    return result;
}

static bool test_scene_document_write_legacy_fixture(const char* path)
{
    const henka_scene_document_object object = henka_scene_document_object_default();
    unsigned char payload[2048];
    unsigned char header[40];
    size_t position = 0U;
    FILE* file;
    bool result = true;
    memset(payload, 0, sizeof(payload));
    memset(header, 0, sizeof(header));
    result = result && test_scene_document_legacy_write_u64(payload, sizeof(payload), &position, 1U);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, 3U);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, "legacy");
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.position.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.position.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.position.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.w);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.scale.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.scale.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.scale.z);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.source.kind);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.source.primitive);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.source.primitive_dimensions.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.source.primitive_dimensions.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.source.primitive_dimensions.z);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.source.path);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.source.asset_kind);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.renderer.material_path);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.w);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.metallic);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.roughness);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive_strength);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.interaction.max_distance);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.interaction.prompt);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.physics.body_type);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.physics.shape);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.collider_offset.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.collider_offset.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.collider_offset.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.sphere_radius);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.box_half_extents.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.box_half_extents.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.box_half_extents.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.mass);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.restitution);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.static_friction);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.dynamic_friction);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.linear_damping);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.angular_damping);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, object.physics.layer);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, object.physics.mask);
    if (!result)
    {
        return false;
    }
    header[0] = 'H'; header[1] = 'S'; header[2] = 'C'; header[3] = 'N';
    result = test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){4U}, 1U) &&
        test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){8U}, 40U) &&
        test_scene_document_legacy_write_u64(header, sizeof(header), &(size_t){12U}, (uint64_t)position) &&
        test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){20U}, 1U) &&
        test_scene_document_legacy_write_u64(header, sizeof(header), &(size_t){24U}, 2U) &&
        test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){32U}, test_scene_document_legacy_checksum(payload, position));
    if (!result)
    {
        return false;
    }
#if defined(_WIN32)
    if (fopen_s(&file, path, "wb") != 0)
    {
        return false;
    }
#else
    file = fopen(path, "wb");
#endif
    if (file == NULL)
    {
        return false;
    }
    result = fwrite(header, 1U, sizeof(header), file) == sizeof(header) &&
        fwrite(payload, 1U, position, file) == position && fclose(file) == 0;
    return result;
}

static bool test_scene_document_write_v2_fixture(const char* path)
{
    const henka_scene_document_object object = henka_scene_document_object_default();
    unsigned char payload[2048];
    unsigned char header[40];
    size_t position = 0U;
    FILE* file;
    bool result = true;
    memset(payload, 0, sizeof(payload));
    memset(header, 0, sizeof(header));
    result = result && test_scene_document_legacy_write_u64(payload, sizeof(payload), &position, 1U);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, 3U);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, "v2");
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.position.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.position.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.position.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.w);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.scale.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.scale.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.scale.z);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.source.kind);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.source.primitive);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.source.primitive_dimensions.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.source.primitive_dimensions.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.source.primitive_dimensions.z);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.source.path);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.source.asset_kind);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.renderer.material_path);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.w);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.metallic);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.roughness);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive_strength);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.interaction.max_distance);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.interaction.prompt);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.physics.body_type);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.physics.shape);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.collider_offset.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.collider_offset.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.collider_offset.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.sphere_radius);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.box_half_extents.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.box_half_extents.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.box_half_extents.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.mass);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.restitution);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.static_friction);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.dynamic_friction);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.linear_damping);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.angular_damping);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, object.physics.layer);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, object.physics.mask);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, 0U);
    if (!result)
    {
        return false;
    }
    header[0] = 'H'; header[1] = 'S'; header[2] = 'C'; header[3] = 'N';
    result = test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){4U}, 2U) &&
        test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){8U}, 40U) &&
        test_scene_document_legacy_write_u64(header, sizeof(header), &(size_t){12U}, (uint64_t)position) &&
        test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){20U}, 1U) &&
        test_scene_document_legacy_write_u64(header, sizeof(header), &(size_t){24U}, 2U) &&
        test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){32U}, test_scene_document_legacy_checksum(payload, position));
    if (!result)
    {
        return false;
    }
#if defined(_WIN32)
    if (fopen_s(&file, path, "wb") != 0)
    {
        return false;
    }
#else
    file = fopen(path, "wb");
#endif
    if (file == NULL)
    {
        return false;
    }
    result = fwrite(header, 1U, sizeof(header), file) == sizeof(header) &&
        fwrite(payload, 1U, position, file) == position && fclose(file) == 0;
    return result;
}

static bool test_scene_document_write_v3_to_v8_fixture(
    const char* path,
    uint32_t version)
{
    const henka_scene_document_object object = henka_scene_document_object_default();
    const henka_audio_listener listener = henka_audio_listener_default();
    unsigned char payload[2048];
    unsigned char header[40];
    size_t position = 0U;
    FILE* file;
    bool result = true;

    if (path == NULL ||
        (version != 3U && version != 4U && version != 5U &&
            version != 6U && version != 7U && version != 8U))
    {
        return false;
    }
    memset(payload, 0, sizeof(payload));
    memset(header, 0, sizeof(header));
    result = result && test_scene_document_legacy_write_u64(payload, sizeof(payload), &position, 1U);
    if (version >= 6U)
    {
        result = result && test_scene_document_legacy_write_u64(
            payload,
            sizeof(payload),
            &position,
            HENKA_INVALID_SCENE_DOCUMENT_ID);
    }
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, 3U);
    result = result && test_scene_document_legacy_write_string(
        payload,
        sizeof(payload),
        &position,
        version == 3U ? "v3" : (version == 4U ? "v4" :
            (version == 5U ? "v5" : (version == 6U ? "v6" :
                (version == 7U ? "v7" : "v8")))));
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.position.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.position.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.position.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.rotation.w);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.scale.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.scale.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.transform.scale.z);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.source.kind);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.source.primitive);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.source.primitive_dimensions.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.source.primitive_dimensions.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.source.primitive_dimensions.z);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.source.path);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.source.asset_kind);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.renderer.material_path);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.base_color.w);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.metallic);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.roughness);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.renderer.emissive_strength);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.interaction.max_distance);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.interaction.prompt);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.physics.body_type);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.physics.shape);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.collider_offset.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.collider_offset.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.collider_offset.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.sphere_radius);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.box_half_extents.x);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.box_half_extents.y);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.box_half_extents.z);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.mass);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.restitution);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.static_friction);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.dynamic_friction);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.linear_damping);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.physics.material.angular_damping);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, object.physics.layer);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, object.physics.mask);
    result = result && test_scene_document_legacy_write_string(payload, sizeof(payload), &position, object.audio.clip_path);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, (uint32_t)object.audio.bus);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.audio.gain);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.audio.pitch);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.audio.min_distance);
    result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, object.audio.max_distance);
    result = result && test_scene_document_legacy_write_u32(payload, sizeof(payload), &position, 0U);
    if (version >= 8U)
    {
        result = result && test_scene_document_legacy_write_float(
            payload, sizeof(payload), &position, object.character_controller.radius);
        result = result && test_scene_document_legacy_write_float(
            payload, sizeof(payload), &position, object.character_controller.half_height);
        result = result && test_scene_document_legacy_write_float(
            payload, sizeof(payload), &position, object.character_controller.max_speed);
        result = result && test_scene_document_legacy_write_float(
            payload, sizeof(payload), &position, object.character_controller.jump_speed);
        result = result && test_scene_document_legacy_write_float(
            payload, sizeof(payload), &position, object.character_controller.acceleration);
        result = result && test_scene_document_legacy_write_float(
            payload, sizeof(payload), &position, object.character_controller.deceleration);
        result = result && test_scene_document_legacy_write_float(
            payload, sizeof(payload), &position, object.character_controller.air_control);
        result = result && test_scene_document_legacy_write_float(
            payload, sizeof(payload), &position, object.character_controller.slope_limit_degrees);
        result = result && test_scene_document_legacy_write_u32(
            payload, sizeof(payload), &position, object.character_controller.layer);
        result = result && test_scene_document_legacy_write_u32(
            payload, sizeof(payload), &position, object.character_controller.mask);
    }
    if (version >= 4U)
    {
        result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, listener.position.x);
        result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, listener.position.y);
        result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, listener.position.z);
        result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, listener.forward.x);
        result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, listener.forward.y);
        result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, listener.forward.z);
        result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, listener.up.x);
        result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, listener.up.y);
        result = result && test_scene_document_legacy_write_float(payload, sizeof(payload), &position, listener.up.z);
    }
    if (version >= 7U)
    {
        result = result && test_scene_document_legacy_write_u32(
            payload, sizeof(payload), &position, 0U);
    }
    if (!result)
    {
        return false;
    }
    header[0] = 'H'; header[1] = 'S'; header[2] = 'C'; header[3] = 'N';
    result = test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){4U}, version) &&
        test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){8U}, 40U) &&
        test_scene_document_legacy_write_u64(header, sizeof(header), &(size_t){12U}, (uint64_t)position) &&
        test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){20U}, 1U) &&
        test_scene_document_legacy_write_u64(header, sizeof(header), &(size_t){24U}, 2U) &&
        test_scene_document_legacy_write_u32(header, sizeof(header), &(size_t){32U}, test_scene_document_legacy_checksum(payload, position));
    if (!result)
    {
        return false;
    }
#if defined(_WIN32)
    if (fopen_s(&file, path, "wb") != 0)
    {
        return false;
    }
#else
    file = fopen(path, "wb");
#endif
    if (file == NULL)
    {
        return false;
    }
    return fwrite(header, 1U, sizeof(header), file) == sizeof(header) &&
        fwrite(payload, 1U, position, file) == position && fclose(file) == 0;
}

static bool test_scene_document_write_v9_fixture(
    const char* source_path,
    const char* destination_path)
{
    const size_t environment_bytes = 49U * sizeof(uint32_t);
    const size_t render_settings_bytes = 18U * sizeof(uint32_t);
    const size_t render_resources_bytes = 144U * sizeof(uint32_t);
    FILE* source = NULL;
    unsigned char* data = NULL;
    long length;
    size_t source_size;
    size_t destination_size;
    size_t compacted_size;
    uint32_t object_count;
    bool result = false;

    if (source_path == NULL || destination_path == NULL ||
#if defined(_WIN32)
        (fopen_s(&source, source_path, "rb") != 0) ||
#else
        (source = fopen(source_path, "rb")) == NULL ||
#endif
        fseek(source, 0L, SEEK_END) != 0 ||
        (length = ftell(source)) < 40L ||
        fseek(source, 0L, SEEK_SET) != 0)
    {
        if (source != NULL) fclose(source);
        return false;
    }
    source_size = (size_t)length;
    if (source_size < 40U + environment_bytes + render_settings_bytes +
            render_resources_bytes ||
        (data = (unsigned char*)malloc(source_size)) == NULL ||
        fread(data, 1U, source_size, source) != source_size)
    {
        free(data);
        fclose(source);
        return false;
    }
    fclose(source);
    if (!test_scene_document_legacy_read_u32(
            data, source_size, &(size_t){20U}, &object_count) ||
        !test_scene_document_legacy_compact_current_extensions(
            data, source_size, (size_t)object_count, false, true, true,
            &compacted_size) ||
        compacted_size < environment_bytes + render_settings_bytes +
            render_resources_bytes)
    {
        free(data);
        return false;
    }
    destination_size = compacted_size - environment_bytes - render_settings_bytes -
        render_resources_bytes;
    (void)test_scene_document_legacy_write_u32(
        data, source_size, &(size_t){4U}, 9U);
    (void)test_scene_document_legacy_write_u64(
        data, source_size, &(size_t){12U}, (uint64_t)(destination_size - 40U));
    (void)test_scene_document_legacy_write_u32(
        data,
        source_size,
        &(size_t){32U},
        test_scene_document_legacy_checksum(data + 40U, destination_size - 40U));
    result = test_scene_document_write_bytes(
        destination_path, data, destination_size);
    free(data);
    return result;
}

static bool test_scene_document_write_v10_fixture(
    const char* source_path,
    const char* destination_path)
{
    const size_t render_settings_bytes = 18U * sizeof(uint32_t);
    const size_t render_resources_bytes = 144U * sizeof(uint32_t);
    FILE* source = NULL;
    unsigned char* data = NULL;
    long length;
    size_t source_size;
    size_t destination_size;
    size_t compacted_size;
    uint32_t object_count;
    bool result = false;

    if (source_path == NULL || destination_path == NULL ||
#if defined(_WIN32)
        (fopen_s(&source, source_path, "rb") != 0) ||
#else
        (source = fopen(source_path, "rb")) == NULL ||
#endif
        fseek(source, 0L, SEEK_END) != 0 ||
        (length = ftell(source)) < 40L ||
        fseek(source, 0L, SEEK_SET) != 0)
    {
        if (source != NULL) fclose(source);
        return false;
    }
    source_size = (size_t)length;
    if (source_size < 40U + render_settings_bytes + render_resources_bytes ||
        (data = (unsigned char*)malloc(source_size)) == NULL ||
        fread(data, 1U, source_size, source) != source_size)
    {
        free(data);
        fclose(source);
        return false;
    }
    fclose(source);
    if (!test_scene_document_legacy_read_u32(
            data, source_size, &(size_t){20U}, &object_count) ||
        !test_scene_document_legacy_compact_current_extensions(
            data, source_size, (size_t)object_count, false, true, true,
            &compacted_size) ||
        compacted_size < render_settings_bytes + render_resources_bytes)
    {
        free(data);
        return false;
    }
    destination_size = compacted_size - render_settings_bytes - render_resources_bytes;
    (void)test_scene_document_legacy_write_u32(
        data, source_size, &(size_t){4U}, 10U);
    (void)test_scene_document_legacy_write_u64(
        data, source_size, &(size_t){12U}, (uint64_t)(destination_size - 40U));
    (void)test_scene_document_legacy_write_u32(
        data,
        source_size,
        &(size_t){32U},
        test_scene_document_legacy_checksum(data + 40U, destination_size - 40U));
    result = test_scene_document_write_bytes(
        destination_path, data, destination_size);
    free(data);
    return result;
}

static bool test_scene_document_write_v11_fixture(
    const char* source_path,
    const char* destination_path)
{
    const size_t render_resources_bytes = 144U * sizeof(uint32_t);
    FILE* source = NULL;
    unsigned char* data = NULL;
    long length;
    size_t source_size;
    size_t destination_size;
    size_t compacted_size;
    uint32_t object_count;
    bool result = false;

    if (source_path == NULL || destination_path == NULL ||
#if defined(_WIN32)
        (fopen_s(&source, source_path, "rb") != 0) ||
#else
        (source = fopen(source_path, "rb")) == NULL ||
#endif
        fseek(source, 0L, SEEK_END) != 0 ||
        (length = ftell(source)) < 40L ||
        fseek(source, 0L, SEEK_SET) != 0)
    {
        if (source != NULL) fclose(source);
        return false;
    }
    source_size = (size_t)length;
    if (source_size < 40U + render_resources_bytes ||
        (data = (unsigned char*)malloc(source_size)) == NULL ||
        fread(data, 1U, source_size, source) != source_size)
    {
        free(data);
        fclose(source);
        return false;
    }
    fclose(source);
    if (!test_scene_document_legacy_read_u32(
            data, source_size, &(size_t){20U}, &object_count) ||
        !test_scene_document_legacy_compact_current_extensions(
            data,
            source_size,
            (size_t)object_count,
            false,
            true,
            true,
            &compacted_size) ||
        compacted_size < render_resources_bytes)
    {
        free(data);
        return false;
    }
    destination_size = compacted_size - render_resources_bytes;
    (void)test_scene_document_legacy_write_u32(
        data, source_size, &(size_t){4U}, 11U);
    (void)test_scene_document_legacy_write_u64(
        data, source_size, &(size_t){12U}, (uint64_t)(destination_size - 40U));
    (void)test_scene_document_legacy_write_u32(
        data,
        source_size,
        &(size_t){32U},
        test_scene_document_legacy_checksum(data + 40U, destination_size - 40U));
    result = test_scene_document_write_bytes(
        destination_path, data, destination_size);
    free(data);
    return result;
}

static bool test_scene_document_write_v12_fixture(
    const char* source_path,
    const char* destination_path)
{
    FILE* source = NULL;
    unsigned char* data = NULL;
    long length;
    size_t source_size;
    size_t destination_size;
    uint32_t object_count;
    bool result = false;

    if (source_path == NULL || destination_path == NULL ||
#if defined(_WIN32)
        (fopen_s(&source, source_path, "rb") != 0) ||
#else
        (source = fopen(source_path, "rb")) == NULL ||
#endif
        fseek(source, 0L, SEEK_END) != 0 ||
        (length = ftell(source)) < 40L ||
        fseek(source, 0L, SEEK_SET) != 0)
    {
        if (source != NULL) fclose(source);
        return false;
    }
    source_size = (size_t)length;
    if ((data = (unsigned char*)malloc(source_size)) == NULL ||
        fread(data, 1U, source_size, source) != source_size)
    {
        free(data);
        fclose(source);
        return false;
    }
    fclose(source);
    if (!test_scene_document_legacy_read_u32(
            data, source_size, &(size_t){20U}, &object_count) ||
        !test_scene_document_legacy_compact_current_extensions(
            data, source_size, (size_t)object_count, false, true, true,
            &destination_size))
    {
        free(data);
        return false;
    }
    (void)test_scene_document_legacy_write_u32(
        data, source_size, &(size_t){4U}, 12U);
    (void)test_scene_document_legacy_write_u64(
        data, source_size, &(size_t){12U}, (uint64_t)(destination_size - 40U));
    (void)test_scene_document_legacy_write_u32(
        data,
        source_size,
        &(size_t){32U},
        test_scene_document_legacy_checksum(data + 40U, destination_size - 40U));
    result = test_scene_document_write_bytes(
        destination_path, data, destination_size);
    free(data);
    return result;
}

static bool test_scene_document_write_v13_fixture(
    const char* source_path,
    const char* destination_path)
{
    FILE* source = NULL;
    unsigned char* data = NULL;
    long length;
    size_t source_size;
    size_t destination_size;
    uint32_t object_count;
    bool result = false;

    if (source_path == NULL || destination_path == NULL ||
#if defined(_WIN32)
        (fopen_s(&source, source_path, "rb") != 0) ||
#else
        (source = fopen(source_path, "rb")) == NULL ||
#endif
        fseek(source, 0L, SEEK_END) != 0 ||
        (length = ftell(source)) < 40L ||
        fseek(source, 0L, SEEK_SET) != 0)
    {
        if (source != NULL) fclose(source);
        return false;
    }
    source_size = (size_t)length;
    if ((data = (unsigned char*)malloc(source_size)) == NULL ||
        fread(data, 1U, source_size, source) != source_size)
    {
        free(data);
        fclose(source);
        return false;
    }
    fclose(source);
    if (!test_scene_document_legacy_read_u32(
            data, source_size, &(size_t){20U}, &object_count) ||
        !test_scene_document_legacy_compact_current_extensions(
            data, source_size, (size_t)object_count, false, false, true,
            &destination_size))
    {
        free(data);
        return false;
    }
    (void)test_scene_document_legacy_write_u32(
        data, source_size, &(size_t){4U}, 13U);
    (void)test_scene_document_legacy_write_u64(
        data, source_size, &(size_t){12U}, (uint64_t)(destination_size - 40U));
    (void)test_scene_document_legacy_write_u32(
        data,
        source_size,
        &(size_t){32U},
        test_scene_document_legacy_checksum(data + 40U, destination_size - 40U));
    result = test_scene_document_write_bytes(
        destination_path, data, destination_size);
    free(data);
    return result;
}

static bool test_scene_document_write_v14_fixture(
    const char* source_path,
    const char* destination_path)
{
    FILE* source = NULL;
    unsigned char* data = NULL;
    long length;
    size_t source_size;
    size_t destination_size;
    uint32_t object_count;
    bool result = false;

    if (source_path == NULL || destination_path == NULL ||
#if defined(_WIN32)
        (fopen_s(&source, source_path, "rb") != 0) ||
#else
        (source = fopen(source_path, "rb")) == NULL ||
#endif
        fseek(source, 0L, SEEK_END) != 0 ||
        (length = ftell(source)) < 40L ||
        fseek(source, 0L, SEEK_SET) != 0)
    {
        if (source != NULL) fclose(source);
        return false;
    }
    source_size = (size_t)length;
    if ((data = (unsigned char*)malloc(source_size)) == NULL ||
        fread(data, 1U, source_size, source) != source_size)
    {
        free(data);
        fclose(source);
        return false;
    }
    fclose(source);
    if (!test_scene_document_legacy_read_u32(
            data, source_size, &(size_t){20U}, &object_count) ||
        !test_scene_document_legacy_compact_current_extensions(
            data, source_size, (size_t)object_count, false, false, false,
            &destination_size))
    {
        free(data);
        return false;
    }
    (void)test_scene_document_legacy_write_u32(
        data, source_size, &(size_t){4U}, 14U);
    (void)test_scene_document_legacy_write_u64(
        data, source_size, &(size_t){12U}, (uint64_t)(destination_size - 40U));
    (void)test_scene_document_legacy_write_u32(
        data,
        source_size,
        &(size_t){32U},
        test_scene_document_legacy_checksum(data + 40U, destination_size - 40U));
    result = test_scene_document_write_bytes(
        destination_path, data, destination_size);
    free(data);
    return result;
}

static bool test_scene_document_write_v15_fixture(
    const char* source_path,
    const char* destination_path)
{
    FILE* source = NULL;
    unsigned char* data = NULL;
    long length;
    size_t source_size;
    size_t destination_size;
    uint32_t object_count;
    bool result = false;

    if (source_path == NULL || destination_path == NULL ||
#if defined(_WIN32)
        (fopen_s(&source, source_path, "rb") != 0) ||
#else
        (source = fopen(source_path, "rb")) == NULL ||
#endif
        fseek(source, 0L, SEEK_END) != 0 ||
        (length = ftell(source)) < 40L ||
        fseek(source, 0L, SEEK_SET) != 0)
    {
        if (source != NULL) fclose(source);
        return false;
    }
    source_size = (size_t)length;
    if ((data = (unsigned char*)malloc(source_size)) == NULL ||
        fread(data, 1U, source_size, source) != source_size)
    {
        free(data);
        fclose(source);
        return false;
    }
    fclose(source);
    if (!test_scene_document_legacy_read_u32(
            data, source_size, &(size_t){20U}, &object_count) ||
        !test_scene_document_legacy_compact_current_extensions(
            data,
            source_size,
            (size_t)object_count,
            true,
            false,
            false,
            &destination_size))
    {
        free(data);
        return false;
    }
    (void)test_scene_document_legacy_write_u32(
        data, source_size, &(size_t){4U}, 15U);
    (void)test_scene_document_legacy_write_u64(
        data, source_size, &(size_t){12U}, (uint64_t)(destination_size - 40U));
    (void)test_scene_document_legacy_write_u32(
        data,
        source_size,
        &(size_t){32U},
        test_scene_document_legacy_checksum(data + 40U, destination_size - 40U));
    result = test_scene_document_write_bytes(
        destination_path, data, destination_size);
    free(data);
    return result;
}

static bool test_scene_document_patch_render_resource_u32(
    const char* path,
    size_t resource_u32_index,
    uint32_t value)
{
    FILE* file = NULL;
    long length;
    const size_t render_resources_bytes = 144U * sizeof(uint32_t);
    const size_t header_bytes = 40U;
    size_t name_extension_size = 0U;
    size_t resource_start;

    if (path == NULL ||
#if defined(_WIN32)
        fopen_s(&file, path, "rb") != 0 ||
#else
        (file = fopen(path, "rb")) == NULL ||
#endif
        fseek(file, 0L, SEEK_END) != 0 ||
        (length = ftell(file)) < (long)(header_bytes + render_resources_bytes) ||
        !test_scene_document_read_name_extension_size(
            file, length, &name_extension_size) ||
        (uint64_t)length <
            (uint64_t)header_bytes + (uint64_t)render_resources_bytes +
                (uint64_t)name_extension_size)
    {
        if (file != NULL) fclose(file);
        return false;
    }
    resource_start = (size_t)length - name_extension_size - render_resources_bytes;
    fclose(file);
    return test_scene_document_patch_u32_and_checksum(
        path,
        (long)(resource_start + resource_u32_index * sizeof(uint32_t)),
        value);
}

static void test_scene_document_save_propagates_path_errors(void)
{
    henka_scene_document* document = NULL;
    henka_result result;

    assert(henka_scene_document_create(&document) == HENKA_SUCCESS);

    /* The first destination-path allocation must remain an allocation error;
     * it must not be collapsed into invalid-argument. */
    henka_memory_test_fail_after(0U);
    result = henka_scene_document_save_file(
        document, ".", "test_tmp/scene_document_path_error.hscene");
    henka_memory_test_disable_failures();
    assert(result == HENKA_ERROR_OUT_OF_MEMORY);

    /* Six allocations reach parent-directory preparation. Its allocation
     * failure must also remain visible to the caller. */
    henka_memory_test_fail_after(6U);
    result = henka_scene_document_save_file(
        document, ".", "test_tmp/scene_document_parent_error.hscene");
    henka_memory_test_disable_failures();
    assert(result == HENKA_ERROR_OUT_OF_MEMORY);

    henka_scene_document_destroy(document);
}

static void test_scene_document_load_propagates_path_errors(void)
{
    henka_scene_document* document = NULL;
    henka_result result;

    assert(henka_scene_document_create(&document) == HENKA_SUCCESS);

    /* The destination path allocation must remain an allocation error;
     * it must not be collapsed into invalid-argument. */
    henka_memory_test_fail_after(0U);
    result = henka_scene_document_load_file(
        document, ".", "test_tmp/scene_document_load_path_error.hscene");
    henka_memory_test_disable_failures();
    assert(result == HENKA_ERROR_OUT_OF_MEMORY);

    henka_scene_document_destroy(document);
}

static void test_scene_document_prefab_provenance_round_trip(void)
{
    const char* path = "build/test_tmp/scene_document_prefab_provenance.hscene";
    henka_scene_document* document = NULL;
    henka_scene_document* loaded = NULL;
    henka_scene_document_object root;
    henka_scene_document_object child;
    henka_scene_document_object loaded_root;
    henka_scene_document_object loaded_child;
    henka_scene_document_id root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    assert(henka_scene_document_create(&document) == HENKA_SUCCESS);
    assert(henka_scene_document_create(&loaded) == HENKA_SUCCESS);

    root = henka_scene_document_object_default();
    (void)snprintf(root.name, sizeof(root.name), "PrefabRoot");
    assert(henka_scene_document_add_object(document, &root, &root_id) == HENKA_SUCCESS);
    assert(root_id != HENKA_INVALID_SCENE_DOCUMENT_ID);
    assert(henka_scene_document_get_object(document, root_id, &root) == HENKA_SUCCESS);
    root.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    root.source.asset_kind = HENKA_SCENE_DOCUMENT_ASSET_PREFAB;
    (void)snprintf(root.source.path, sizeof(root.source.path), "prefabs/crane.hprefab");
    root.source.prefab_instance_root_id = root_id;
    root.source.prefab_source_id = UINT64_C(41);
    root.source.prefab_source_revision = UINT64_C(9);
    assert(henka_scene_document_set_object(document, &root) == HENKA_SUCCESS);

    child = henka_scene_document_object_default();
    (void)snprintf(child.name, sizeof(child.name), "PrefabChild");
    child.parent_id = root_id;
    child.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    child.source.asset_kind = HENKA_SCENE_DOCUMENT_ASSET_PREFAB;
    (void)snprintf(child.source.path, sizeof(child.source.path), "prefabs/crane.hprefab");
    child.source.prefab_instance_root_id = root_id;
    child.source.prefab_source_id = UINT64_C(42);
    child.source.prefab_source_revision = UINT64_C(9);
    assert(henka_scene_document_add_object(document, &child, &child_id) == HENKA_SUCCESS);
    assert(henka_scene_document_validate(document) == HENKA_SUCCESS);
    assert(henka_scene_document_save_file(document, ".", path) == HENKA_SUCCESS);
    assert(henka_scene_document_load_file(loaded, ".", path) == HENKA_SUCCESS);
    assert(henka_scene_document_get_object(loaded, root_id, &loaded_root) == HENKA_SUCCESS);
    assert(henka_scene_document_get_object_at(loaded, 1U, &loaded_child) == HENKA_SUCCESS);
    assert(loaded_root.source.asset_kind == HENKA_SCENE_DOCUMENT_ASSET_PREFAB);
    assert(strcmp(loaded_root.source.path, "prefabs/crane.hprefab") == 0);
    assert(loaded_root.source.prefab_instance_root_id == root_id);
    assert(loaded_root.source.prefab_source_id == UINT64_C(41));
    assert(loaded_root.source.prefab_source_revision == UINT64_C(9));
    assert(loaded_child.parent_id == root_id);
    assert(loaded_child.source.prefab_instance_root_id == root_id);
    assert(loaded_child.source.prefab_source_id == UINT64_C(42));
    assert(loaded_child.source.prefab_source_revision == UINT64_C(9));

    loaded_child.source.prefab_source_id =
        HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID;
    assert(henka_scene_document_set_object(loaded, &loaded_child) == HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_scene_document_get_object_at(loaded, 1U, &loaded_child) == HENKA_SUCCESS);
    assert(loaded_child.source.prefab_source_id == UINT64_C(42));

    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(document);
}

static void test_scene_document_prefab_transform_override_round_trip(void)
{
    const char* path =
        "build/test_tmp/scene_document_prefab_transform_override.hscene";
    const char* malformed_path =
        "build/test_tmp/scene_document_prefab_transform_override_malformed.hscene";
    henka_scene_document* document = NULL;
    henka_scene_document* loaded = NULL;
    henka_scene_document_object root;
    henka_scene_document_object child;
    henka_scene_document_object loaded_child;
    henka_scene_document_id root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;

    assert(henka_scene_document_create(&document) == HENKA_SUCCESS);
    assert(henka_scene_document_create(&loaded) == HENKA_SUCCESS);

    root = henka_scene_document_object_default();
    (void)snprintf(root.name, sizeof(root.name), "OverrideRoot");
    assert(henka_scene_document_add_object(document, &root, &root_id) ==
        HENKA_SUCCESS);
    assert(henka_scene_document_get_object(document, root_id, &root) ==
        HENKA_SUCCESS);
    root.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    root.source.asset_kind = HENKA_SCENE_DOCUMENT_ASSET_PREFAB;
    (void)snprintf(root.source.path, sizeof(root.source.path),
        "prefabs/crane.hprefab");
    root.source.prefab_instance_root_id = root_id;
    root.source.prefab_source_id = UINT64_C(101);
    root.source.prefab_source_revision = UINT64_C(7);
    assert(henka_scene_document_set_object(document, &root) == HENKA_SUCCESS);

    child = henka_scene_document_object_default();
    (void)snprintf(child.name, sizeof(child.name), "OverrideChild");
    child.parent_id = root_id;
    child.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    child.source.asset_kind = HENKA_SCENE_DOCUMENT_ASSET_PREFAB;
    (void)snprintf(child.source.path, sizeof(child.source.path),
        "prefabs/crane.hprefab");
    child.source.prefab_instance_root_id = root_id;
    child.source.prefab_source_id = UINT64_C(102);
    child.source.prefab_source_revision = UINT64_C(7);
    child.source.prefab_local_transform_override = true;
    child.source.prefab_local_transform = (henka_transform){
        {2.0f, 3.0f, 4.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
        {1.5f, 2.0f, 2.5f}};
    assert(henka_scene_document_add_object(document, &child, &child_id) ==
        HENKA_SUCCESS);
    assert(henka_scene_document_validate(document) == HENKA_SUCCESS);
    {
        henka_scene_document_object invalid_child = child;
        invalid_child.source.prefab_local_transform.rotation.w = 0.0f;
        assert(henka_scene_document_set_object(document, &invalid_child) ==
            HENKA_ERROR_INVALID_ARGUMENT);
    }
    assert(henka_scene_document_save_file(document, ".", path) ==
        HENKA_SUCCESS);
    assert(henka_scene_document_load_file(loaded, ".", path) == HENKA_SUCCESS);
    assert(henka_scene_document_get_object(
        loaded, child_id, &loaded_child) == HENKA_SUCCESS);
    assert(loaded_child.source.prefab_local_transform_override);
    assert(loaded_child.source.prefab_local_transform.position.x == 2.0f);
    assert(loaded_child.source.prefab_local_transform.position.y == 3.0f);
    assert(loaded_child.source.prefab_local_transform.position.z == 4.0f);
    assert(loaded_child.source.prefab_local_transform.scale.x == 1.5f);
    assert(loaded_child.source.prefab_local_transform.scale.y == 2.0f);
    assert(loaded_child.source.prefab_local_transform.scale.z == 2.5f);
    assert(henka_scene_document_save_file(document, ".", malformed_path) ==
        HENKA_SUCCESS);
    assert(test_scene_document_patch_u32_and_checksum(
        malformed_path,
        40L +
            2L * (long)sizeof(uint64_t) +
            (long)sizeof(uint32_t) +
            (long)sizeof(uint16_t) + (long)strlen(root.name) +
            10L * (long)sizeof(uint32_t) +
            2L * (long)sizeof(uint32_t) +
            3L * (long)sizeof(uint32_t) +
            (long)sizeof(uint16_t) + (long)strlen(root.source.path) +
            (long)sizeof(uint32_t) + 3L * (long)sizeof(uint64_t),
        2U));
    assert(henka_scene_document_load_file(loaded, ".", malformed_path) !=
        HENKA_SUCCESS);
    assert(henka_scene_document_get_object(
        loaded, child_id, &loaded_child) == HENKA_SUCCESS);
    assert(loaded_child.source.prefab_local_transform_override);
    assert(loaded_child.source.prefab_local_transform.position.x == 2.0f);

    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(document);
}

static void test_scene_document_content_equality(void)
{
    henka_scene_document* left = NULL;
    henka_scene_document* right = NULL;
    henka_scene_document_object object = henka_scene_document_object_default();
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    bool equal = false;

    assert(henka_scene_document_create(&left) == HENKA_SUCCESS);
    assert(henka_scene_document_create(&right) == HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(left, right, &equal) ==
        HENKA_SUCCESS);
    assert(equal);

    assert(henka_scene_document_set_name(right, "Changed Scene") ==
        HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(left, right, &equal) ==
        HENKA_SUCCESS);
    assert(!equal);

    assert(henka_scene_document_copy(right, left) == HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(left, right, &equal) ==
        HENKA_SUCCESS);
    assert(equal);

    (void)snprintf(object.name, sizeof(object.name), "%s", "Added Object");
    assert(henka_scene_document_add_object(right, &object, &object_id) ==
        HENKA_SUCCESS);
    assert(object_id != HENKA_INVALID_SCENE_DOCUMENT_ID);
    assert(henka_scene_document_content_equal(left, right, &equal) ==
        HENKA_SUCCESS);
    assert(!equal);

    assert(henka_scene_document_swap_contents(left, right) == HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(left, right, &equal) ==
        HENKA_SUCCESS);
    assert(!equal);
    assert(henka_scene_document_content_equal(NULL, right, &equal) ==
        HENKA_ERROR_INVALID_ARGUMENT);
    assert(!equal);

    henka_scene_document_destroy(right);
    henka_scene_document_destroy(left);
}

static bool test_scene_document_sprite2d(void)
{
    const char* path = "build/test_tmp/sprite2d_v21.hscene";
    const char* legacy = "build/test_tmp/sprite2d_v19.hscene";
    henka_scene_document* d = NULL;
    henka_scene_document* loaded = NULL;
    henka_scene_document_id id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object o = henka_scene_document_object_default();
    henka_scene_document_object actual;
    henka_scene_sprite2d sprite;
    henka_camera camera = henka_camera_create_perspective(
        55.0f * 0.017453292519943295f, 1000.0f / 720.0f, 0.1f, 100.0f);
    bool equal = false;
    bool ok = false;
    if (henka_scene_document_create(&d) != HENKA_SUCCESS ||
        henka_scene_document_create(&loaded) != HENKA_SUCCESS ||
        henka_camera2d_configure(&camera, (henka_camera2d_viewport){1000, 720},
            (henka_vec2){0.0f, 0.0f}, 6.0f) != HENKA_SUCCESS ||
        henka_scene_document_set_camera(d, &camera) != HENKA_SUCCESS ||
        henka_scene_document_add_object(d, &o, &id) != HENKA_SUCCESS ||
        henka_scene_document_save_file(d, ".", path) != HENKA_SUCCESS ||
        !test_scene_document_write_v16_or_v17_fixture(path, legacy, 19U) ||
        henka_scene_document_load_file(loaded, ".", legacy) != HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded, id, &actual) != HENKA_SUCCESS ||
        actual.sprite2d.enabled ||
        henka_scene_document_get_object(d, id, &o) != HENKA_SUCCESS)
        goto cleanup;
    o.sprite2d.enabled = true;
    (void)snprintf(o.sprite2d.atlas_path, sizeof(o.sprite2d.atlas_path), "%s", "assets/sprites/atlas.png");
    o.sprite2d.descriptor = henka_texture_descriptor_default_color();
    o.sprite2d.descriptor.anisotropy = 2.1234f;
    o.sprite2d.descriptor.vertical_flip = true;
    o.sprite2d.region.texture_width = 64U;
    o.sprite2d.region.texture_height = 32U;
    o.sprite2d.region.x = 16U;
    o.sprite2d.region.width = 16U;
    o.sprite2d.region.height = 16U;
    o.sprite2d.region.pixels_per_unit = 16.0f;
    o.sprite2d.region.pivot = (henka_vec2){0.5f, 0.25f};
    o.sprite2d.region.flip_x = true;
    o.sprite2d.region.texture_vertically_flipped = true;
    o.sprite2d.tint = (henka_vec4){0.5f, 1.0f, 1.0f, 0.75f};
    o.sprite2d.layer = INT32_MIN;
    o.sprite2d.order = INT32_MAX;
    if (henka_scene_document_set_object(d, &o) != HENKA_SUCCESS ||
        henka_scene_document_save_file(d, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_content_equal(d, loaded, &equal) != HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded, id, &actual) != HENKA_SUCCESS ||
        !actual.sprite2d.enabled || actual.sprite2d.descriptor.anisotropy != 2.123f ||
        actual.sprite2d.layer != INT32_MIN || actual.sprite2d.order != INT32_MAX ||
        strcmp(actual.sprite2d.atlas_path, o.sprite2d.atlas_path) != 0 ||
        !actual.sprite2d.region.flip_x || !actual.sprite2d.region.texture_vertically_flipped ||
        henka_scene_document_sprite2d_component(&actual, 17U, &sprite) != HENKA_SUCCESS ||
        sprite.texture_key != 17U || sprite.layer != INT32_MIN || sprite.order != INT32_MAX)
        goto cleanup;
    /* A sprite-bearing v20 payload is still valid in v21. */
    if (!test_scene_document_write_v16_or_v17_fixture(path, legacy, 20U) ||
        henka_scene_document_load_file(loaded, ".", legacy) != HENKA_SUCCESS ||
        henka_scene_document_content_equal(d, loaded, &equal) != HENKA_SUCCESS || !equal)
        goto cleanup;
    if (!test_scene_document_write_v16_or_v17_fixture(path, legacy, 19U) ||
        henka_scene_document_load_file(loaded, ".", legacy) == HENKA_SUCCESS ||
        henka_scene_document_content_equal(d, loaded, &equal) != HENKA_SUCCESS || !equal)
        goto cleanup;
    o.sprite2d.descriptor.vertical_flip = false;
    if (henka_scene_document_set_object(d, &o) == HENKA_SUCCESS) goto cleanup;
    o.sprite2d.descriptor.vertical_flip = true;
    o.physics.enabled = true;
    if (henka_scene_document_set_object(d, &o) == HENKA_SUCCESS) goto cleanup;
    o.physics.enabled = false;
    o.transform.scale.z = 2.0f;
    if (henka_scene_document_set_object(d, &o) == HENKA_SUCCESS) goto cleanup;
    o.transform.scale.z = 1.0f;
    (void)snprintf(o.sprite2d.atlas_path, sizeof(o.sprite2d.atlas_path), "%s", "../outside.png");
    if (henka_scene_document_set_object(d, &o) == HENKA_SUCCESS ||
        henka_scene_document_content_equal(d, loaded, &equal) != HENKA_SUCCESS || !equal)
        goto cleanup;
    o.sprite2d.enabled = false;
    if (henka_scene_document_set_object(d, &o) != HENKA_SUCCESS ||
        henka_scene_document_get_object(d, id, &actual) != HENKA_SUCCESS ||
        actual.sprite2d.enabled || actual.sprite2d.atlas_path[0] != '\0')
        goto cleanup;
    ok = true;
cleanup:
    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(d);
    return ok;
}

static bool test_scene_document_passive_animation2d(void)
{
    const char* path="build/test_tmp/passive2d_current.hscene";
    const char* legacy="build/test_tmp/passive2d_v25.hscene";
    henka_scene_document *d=NULL,*loaded=NULL;
    henka_scene_document_id id;
    henka_scene_document_object o=henka_scene_document_object_default(),actual;
    bool equal=false,ok=false;
    o.sprite2d.enabled=true;o.sprite2d.descriptor=henka_texture_descriptor_default_color();
    o.sprite2d.region=(henka_sprite2d_region){32,16,0,0,16,16,16,{0.5f,0.5f},false,false,o.sprite2d.descriptor.vertical_flip};
    o.sprite2d.tint=(henka_vec4){1,1,1,1};
    (void)snprintf(o.sprite2d.atlas_path,sizeof(o.sprite2d.atlas_path),"%s","assets/actor.png");
    if (henka_scene_document_create(&d)!=HENKA_SUCCESS || henka_scene_document_create(&loaded)!=HENKA_SUCCESS ||
        henka_scene_document_add_object(d,&o,&id)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,id,&o)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,25U) ||
        henka_scene_document_load_file(loaded,".",legacy)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    o.animation2d_enabled=true;o.animation2d_initial_state=UINT64_MAX;o.animation2d_flags=UINT32_MAX;
    (void)snprintf(o.animation2d_path,sizeof(o.animation2d_path),"%s","assets/actor.hag2");
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded,id,&actual)!=HENKA_SUCCESS ||
        !actual.animation2d_enabled || actual.animation2d_initial_state!=UINT64_MAX ||
        actual.animation2d_flags!=UINT32_MAX ||
        strcmp(actual.animation2d_path,o.animation2d_path)!=0 ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,25U) ||
        henka_scene_document_load_file(loaded,".",legacy)==HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    actual=o;actual.animation2d_initial_state=0;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.sprite2d.region.width=15U;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.animation2d_enabled=false;
    if (henka_scene_document_set_object(d,&actual)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,id,&actual)!=HENKA_SUCCESS ||
        actual.animation2d_enabled || actual.animation2d_path[0] || actual.animation2d_initial_state || actual.animation2d_flags)
        goto cleanup;
    ok=true;
cleanup:
    henka_scene_document_destroy(loaded);henka_scene_document_destroy(d);
    return ok;
}

static bool test_scene_document_particle2d(void)
{
    const char* path="build/test_tmp/particle2d_v25.hscene";
    const char* legacy="build/test_tmp/particle2d_v24.hscene";
    henka_scene_document *d=NULL,*loaded=NULL;
    henka_scene_document_id id;
    henka_scene_document_object o=henka_scene_document_object_default(),actual;
    bool equal=false,ok=false;
    o.sprite2d.enabled=true;o.sprite2d.descriptor=henka_texture_descriptor_default_color();
    o.sprite2d.region=(henka_sprite2d_region){16,16,0,0,16,16,16,{0.5f,0.5f},false,false,o.sprite2d.descriptor.vertical_flip};
    o.sprite2d.tint=(henka_vec4){1,1,1,1};
    (void)snprintf(o.sprite2d.atlas_path,sizeof(o.sprite2d.atlas_path),"%s","assets/particle.png");
    if (henka_scene_document_create(&d)!=HENKA_SUCCESS || henka_scene_document_create(&loaded)!=HENKA_SUCCESS ||
        henka_scene_document_add_object(d,&o,&id)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,id,&o)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,24U) ||
        henka_scene_document_load_file(loaded,".",legacy)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    o.particle2d_enabled=true;
    o.particle2d=(henka_particle2d_config){.seed=UINT64_MAX,.delay_ticks=3,.interval_ticks=4,.burst_count=2,
        .lifetime_ticks=12,.duration_ticks=9,.velocity_min={-1,2},.velocity_max={1,4},
        .acceleration={0,-10},.start_scale=0.5f,.end_scale=2,.end_alpha=0,.spin_min=-1,.spin_max=1,.additive=true};
    o.particle2d_activation=HENKA_PARTICLE2D_GRAPH_ENTRY;o.particle2d_event_id=UINT64_MAX;
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded,id,&actual)!=HENKA_SUCCESS ||
        !actual.particle2d_enabled || actual.particle2d.seed!=UINT64_MAX ||
        actual.particle2d.acceleration.y!=-10 || actual.particle2d.end_scale!=2 || !actual.particle2d.additive ||
        actual.particle2d_activation!=HENKA_PARTICLE2D_GRAPH_ENTRY || actual.particle2d_event_id!=UINT64_MAX ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,24U) ||
        henka_scene_document_load_file(loaded,".",legacy)==HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    actual=o;actual.particle2d.duration_ticks=0;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.particle2d.interval_ticks=0;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.parallax2d_enabled=true;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.particle2d_enabled=false;
    if (henka_scene_document_set_object(d,&actual)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,id,&actual)!=HENKA_SUCCESS ||
        actual.particle2d_enabled || actual.particle2d.seed || actual.particle2d.interval_ticks ||
        actual.particle2d_activation!=HENKA_PARTICLE2D_AUTOSTART || actual.particle2d_event_id) goto cleanup;
    ok=true;
cleanup:
    henka_scene_document_destroy(loaded);henka_scene_document_destroy(d);
    return ok;
}

static bool test_scene_document_light2d(void)
{
    const char* path="build/test_tmp/light2d_v24.hscene";
    const char* legacy="build/test_tmp/light2d_v23.hscene";
    henka_scene_document *d=NULL,*loaded=NULL;
    henka_scene_document_id ambient,point,blocker;
    henka_scene_document_object o=henka_scene_document_object_default(),actual;
    bool equal=false,ok=false;
    if (henka_scene_document_create(&d)!=HENKA_SUCCESS || henka_scene_document_create(&loaded)!=HENKA_SUCCESS)
        goto cleanup;
    o.light2d=(henka_scene_document_light2d){.kind=HENKA_DOCUMENT_LIGHT2D_AMBIENT,
        .color={0.25f,0.5f,0.75f},.minimum_layer=INT32_MIN,.maximum_layer=INT32_MAX};
    if (henka_scene_document_add_object(d,&o,&ambient)!=HENKA_SUCCESS) goto cleanup;
    o.light2d=(henka_scene_document_light2d){.kind=HENKA_DOCUMENT_LIGHT2D_POINT,
        .color={1,0.5f,0},.radius=7,.intensity=2,.minimum_layer=-2,.maximum_layer=5,.mask=UINT32_MAX};
    if (henka_scene_document_add_object(d,&o,&point)!=HENKA_SUCCESS) goto cleanup;
    o.light2d=(henka_scene_document_light2d){.kind=HENKA_DOCUMENT_LIGHT2D_OCCLUDER,.mask=UINT32_MAX,.half={0.25f,0.5f}};
    if (henka_scene_document_add_object(d,&o,&blocker)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded,ambient,&actual)!=HENKA_SUCCESS ||
        actual.light2d.minimum_layer!=INT32_MIN || actual.light2d.maximum_layer!=INT32_MAX ||
        henka_scene_document_get_object(loaded,point,&actual)!=HENKA_SUCCESS ||
        actual.light2d.mask!=UINT32_MAX || actual.light2d.radius!=7 ||
        henka_scene_document_get_object(loaded,blocker,&actual)!=HENKA_SUCCESS ||
        actual.light2d.half.y!=0.5f || actual.light2d.mask!=UINT32_MAX ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,23U) ||
        henka_scene_document_load_file(loaded,".",legacy)==HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    actual.light2d.mask=0;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual.light2d.mask=1;actual.light2d.half.x=-1;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    ok=true;
cleanup:
    henka_scene_document_destroy(loaded);henka_scene_document_destroy(d);
    return ok;
}

static bool test_scene_document_player2d(void)
{
    const char* path="build/test_tmp/player2d_v23.hscene";
    const char* legacy="build/test_tmp/player2d_v22.hscene";
    const char* runtime_path="build/test_tmp/player2d_runtime.hscene";
    henka_scene_document* d=NULL;
    henka_scene_document* loaded=NULL;
    henka_scene_document* runtime=NULL;
    henka_scene_document_object o=henka_scene_document_object_default(),actual;
    henka_scene_document_object runtime_object;
    henka_scene_document_id id=0U;
    henka_camera camera=henka_camera_create_perspective(
        55.0f*0.017453292519943295f,1000.0f/720.0f,0.1f,100.0f);
    const char* failure_stage="base scene and legacy v22";
    bool equal=false,ok=false;
    o.sprite2d.enabled=true;
    o.sprite2d.descriptor=henka_texture_descriptor_default_color();
    o.sprite2d.region=(henka_sprite2d_region){64,32,0,0,16,16,16,{0.5f,0.5f},false,false,o.sprite2d.descriptor.vertical_flip};
    o.sprite2d.tint=(henka_vec4){1,1,1,1};
    (void)snprintf(o.sprite2d.atlas_path,sizeof(o.sprite2d.atlas_path),"%s","assets/sprites/atlas.png");
    if (henka_scene_document_create(&d)!=HENKA_SUCCESS || henka_scene_document_create(&loaded)!=HENKA_SUCCESS ||
        henka_scene_document_add_object(d,&o,&id)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,id,&o)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,22U) ||
        henka_scene_document_load_file(loaded,".",legacy)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded,id,&actual)!=HENKA_SUCCESS || actual.player2d.enabled ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    failure_stage="Player2D persistence and legacy v22 rejection";
    o.player2d.enabled=true;o.player2d.follow_camera=true;
    o.player2d.controller=(henka_controller2d_config){HENKA_CONTROLLER2D_PLATFORMER,{0.25f,0.4f},5,30,18,7,25,3,6,8};
    o.player2d.initial_state=UINT64_MAX;
    (void)snprintf(o.player2d.animation_path,sizeof(o.player2d.animation_path),"%s","assets/sprites/player.hag2");
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded,id,&actual)!=HENKA_SUCCESS ||
        !actual.player2d.enabled || !actual.player2d.follow_camera ||
        actual.player2d.initial_state!=UINT64_MAX || actual.player2d.controller.coyote_ticks!=6U ||
        strcmp(actual.player2d.animation_path,o.player2d.animation_path)!=0 ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,22U) ||
        henka_scene_document_load_file(loaded,".",legacy)==HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    /* Emit a self-contained runtime scene without an optional animation-graph dependency. */
    failure_stage="runtime document creation";
    if (henka_scene_document_create(&runtime)!=HENKA_SUCCESS) goto cleanup;
    failure_stage="runtime document copy";
    if (henka_scene_document_copy(runtime,d)!=HENKA_SUCCESS) goto cleanup;
    failure_stage="runtime camera configuration";
    if (henka_camera2d_configure(&camera,(henka_camera2d_viewport){1000,720},(henka_vec2){0,0},6.0f)!=HENKA_SUCCESS) goto cleanup;
    failure_stage="runtime camera assignment";
    if (henka_scene_document_set_camera(runtime,&camera)!=HENKA_SUCCESS) goto cleanup;
    failure_stage="runtime player retrieval";
    if (henka_scene_document_get_object(runtime,id,&runtime_object)!=HENKA_SUCCESS) goto cleanup;
    runtime_object.player2d.animation_path[0]='\0';
    runtime_object.player2d.initial_state=0U;
    failure_stage="runtime player validation";
    if (henka_scene_document_set_object(runtime,&runtime_object)!=HENKA_SUCCESS) goto cleanup;
    failure_stage="runtime fixture persistence";
    if (henka_scene_document_save_file(runtime,".",runtime_path)!=HENKA_SUCCESS) goto cleanup;
    henka_scene_document_destroy(runtime);
    runtime=NULL;
    /* Existing player payloads still load without a camera profile. */
    failure_stage="legacy v23 without camera profile";
    if (!test_scene_document_write_v16_or_v17_fixture(path,legacy,23U) ||
        henka_scene_document_load_file(loaded,".",legacy)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    o.player2d.camera_profile_enabled=true;
    o.player2d.camera_profile=(henka_camera2d_profile){{{1,2},0.3f,4},true,true,{{-10,-20},{10,20}},32,2};
    failure_stage="camera-profile persistence and rejection";
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded,id,&actual)!=HENKA_SUCCESS ||
        !actual.player2d.camera_profile_enabled || actual.player2d.camera_profile.integer_zoom!=2U ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,23U) ||
        henka_scene_document_load_file(loaded,".",legacy)==HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    actual=o;actual.player2d.camera_profile.follow.responsiveness=-1;
    failure_stage="invalid Player2D and parallax values";
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.parallax2d_enabled=true;actual.parallax2d_factor=(henka_vec2){0.5f,1};
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.player2d.controller.acceleration=0;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.sprite2d.enabled=false;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.player2d.initial_state=0;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.sprite2d.region.width=15U;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.player2d.enabled=false;
    if (henka_scene_document_set_object(d,&actual)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,id,&actual)!=HENKA_SUCCESS ||
        actual.player2d.enabled || actual.player2d.animation_path[0] || actual.player2d.initial_state)
        goto cleanup;
    actual.parallax2d_enabled=true;actual.parallax2d_factor=(henka_vec2){0,2};
    failure_stage="disabled-player cleanup and parallax round trip";
    actual.parallax2d_repeat_x=true;actual.parallax2d_repeat_y=true;
    if (henka_scene_document_set_object(d,&actual)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded,id,&actual)!=HENKA_SUCCESS ||
        !actual.parallax2d_enabled || actual.parallax2d_factor.y!=2 ||
        !actual.parallax2d_repeat_x || !actual.parallax2d_repeat_y ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,23U) ||
        henka_scene_document_load_file(loaded,".",legacy)==HENKA_SUCCESS) goto cleanup;
    actual.parallax2d_factor.x=-1;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    ok=true;
cleanup:
    if (!ok) fprintf(stderr,"player2d document regression failed during %s\n",failure_stage);
    henka_scene_document_destroy(runtime);henka_scene_document_destroy(loaded);henka_scene_document_destroy(d);
    return ok;
}

static bool test_scene_document_tilemap2d(void)
{
    const char* path="build/test_tmp/tilemap2d_v22.hscene";
    const char* legacy="build/test_tmp/tilemap2d_v20.hscene";
    henka_scene_document* d=NULL;
    henka_scene_document* loaded=NULL;
    henka_scene_document* copied=NULL;
    henka_scene_document_object o=henka_scene_document_object_default(),actual;
    henka_scene_document_id id=0U,duplicate=0U;
    bool equal=false,ok=false;
    if (henka_scene_document_create(&d)!=HENKA_SUCCESS ||
        henka_scene_document_create(&loaded)!=HENKA_SUCCESS ||
        henka_scene_document_create(&copied)!=HENKA_SUCCESS ||
        henka_scene_document_add_object(d,&o,&id)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,20U) ||
        henka_scene_document_load_file(loaded,".",legacy)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(d,id,&o)!=HENKA_SUCCESS ||
        o.tilemap2d.enabled) goto cleanup;
    o.tilemap2d.enabled=true;
    (void)snprintf(o.tilemap2d.layer_path,sizeof(o.tilemap2d.layer_path),"%s","assets/levels/ground.h2tm");
    (void)snprintf(o.tilemap2d.atlas_path,sizeof(o.tilemap2d.atlas_path),"%s","assets/tiles/ground.png");
    o.tilemap2d.texture_width=64U;o.tilemap2d.texture_height=32U;
    o.tilemap2d.tile_width=16U;o.tilemap2d.tile_height=8U;
    o.tilemap2d.layer=INT32_MIN;o.tilemap2d.order=INT32_MAX;
    o.transform.position=(henka_vec3){-2.5f,4.0f,0.5f};
    o.transform.scale=(henka_vec3){2,3,1};
    o.visible=false;
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded,id,&actual)!=HENKA_SUCCESS ||
        !actual.tilemap2d.enabled || actual.visible || actual.transform.scale.y!=3.0f ||
        actual.tilemap2d.layer!=INT32_MIN || actual.tilemap2d.order!=INT32_MAX ||
        actual.tilemap2d.tile_width!=16U || actual.tilemap2d.tile_height!=8U ||
        strcmp(actual.tilemap2d.layer_path,o.tilemap2d.layer_path)!=0 ||
        strcmp(actual.tilemap2d.atlas_path,o.tilemap2d.atlas_path)!=0 ||
        henka_scene_document_copy(copied,loaded)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,copied,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_duplicate_object(copied,id,&duplicate)!=HENKA_SUCCESS ||
        duplicate==id || henka_scene_document_get_object(copied,duplicate,&actual)!=HENKA_SUCCESS ||
        !actual.tilemap2d.enabled) goto cleanup;
    /* Relabeling an enabled v21 payload as v20 must not lose its layer. */
    if (!test_scene_document_write_v16_or_v17_fixture(path,legacy,20U) ||
        henka_scene_document_load_file(loaded,".",legacy)==HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal)
        goto cleanup;
    /* v21 layers without a metadata reference remain readable. */
    if (!test_scene_document_write_v16_or_v17_fixture(path,legacy,21U) ||
        henka_scene_document_load_file(loaded,".",legacy)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded,id,&actual)!=HENKA_SUCCESS ||
        actual.tilemap2d.tileset_path[0]) goto cleanup;
    (void)snprintf(o.tilemap2d.tileset_path,sizeof(o.tilemap2d.tileset_path),"%s","assets/tiles/ground.h2ts");
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document_get_object(loaded,id,&actual)!=HENKA_SUCCESS ||
        strcmp(actual.tilemap2d.tileset_path,o.tilemap2d.tileset_path)!=0 ||
        !test_scene_document_write_v16_or_v17_fixture(path,legacy,21U) ||
        henka_scene_document_load_file(loaded,".",legacy)==HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    actual=o;
    (void)snprintf(actual.tilemap2d.tileset_path,sizeof(actual.tilemap2d.tileset_path),"%s","assets/tiles/ground.png");
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;
    (void)snprintf(actual.tilemap2d.tileset_path,sizeof(actual.tilemap2d.tileset_path),"%s","../outside.h2ts");
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.tilemap2d.tile_width=17U;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.transform.rotation.z=1.0f;actual.transform.rotation.w=0.0f;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.parent_id=id;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;actual.physics.enabled=true;
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    actual=o;
    (void)snprintf(actual.tilemap2d.layer_path,sizeof(actual.tilemap2d.layer_path),"%s","../outside.h2tm");
    if (henka_scene_document_set_object(d,&actual)==HENKA_SUCCESS) goto cleanup;
    henka_scene_document_behavior behavior=henka_scene_document_behavior_default();
    behavior.language=HENKA_SCRIPT_LANGUAGE_LUA;
    (void)snprintf(behavior.asset_path,sizeof(behavior.asset_path),"%s","assets/scripts/test.lua");
    henka_scene_document_behavior_id behavior_id=0U;
    if (henka_scene_document_add_behavior(d,id,&behavior,&behavior_id)==HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal)
        goto cleanup;
    actual=o;actual.tilemap2d.enabled=false;
    if (henka_scene_document_set_object(d,&actual)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,id,&actual)!=HENKA_SUCCESS ||
        actual.tilemap2d.enabled || actual.tilemap2d.layer_path[0]!='\0') goto cleanup;
    ok=true;
cleanup:
    henka_scene_document_destroy(copied);
    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(d);
    return ok;
}

static bool test_scene_document_exclusive_temporary(void)
{
    const char* path = "scene-document-exclusive-regression.hscene";
    const char* temporary = "scene-document-exclusive-regression.hscene.tmp";
    henka_scene_document* document = NULL;
    henka_scene_document* loaded = NULL;
    FILE* file = NULL;
    bool owns_path = false, owns_temporary = false, ok = false;
    char name[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_document_create(&loaded) != HENKA_SUCCESS) goto cleanup;
    file = test_scene_document_open_file(path, "wbx");
    if (file == NULL) goto cleanup;
    owns_path = true;
    { const int status = fclose(file); file = NULL; if (status != 0) goto cleanup; }
    if (henka_scene_document_set_name(document, "Saved baseline") != HENKA_SUCCESS ||
        henka_scene_document_save_file(document, ".", path) != HENKA_SUCCESS) goto cleanup;
    file = test_scene_document_open_file(temporary, "wbx");
    if (file == NULL) goto cleanup;
    owns_temporary = true;
    if (fputc(73, file) != 73) goto cleanup;
    { const int status = fclose(file); file = NULL; if (status != 0) goto cleanup; }
    if (henka_scene_document_set_name(document, "Pending edit") != HENKA_SUCCESS ||
        henka_scene_document_save_file(document, ".", path) != HENKA_ERROR_PLATFORM) goto cleanup;
    file = test_scene_document_open_file(temporary, "rb");
    if (file == NULL || fgetc(file) != 73 || fgetc(file) != EOF) goto cleanup;
    { const int status = fclose(file); file = NULL; if (status != 0) goto cleanup; }
    if (henka_scene_document_load_file(loaded, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_get_name(loaded, name, sizeof(name)) != HENKA_SUCCESS ||
        strcmp(name, "Saved baseline") != 0) goto cleanup;
    if (remove(temporary) != 0) goto cleanup;
    owns_temporary = false;
    if (henka_scene_document_save_file(document, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_get_name(loaded, name, sizeof(name)) != HENKA_SUCCESS ||
        strcmp(name, "Pending edit") != 0) goto cleanup;
    ok = true;
cleanup:
    if (file != NULL) (void)fclose(file);
    if (owns_temporary) (void)remove(temporary);
    if (owns_path) (void)remove(path);
    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(document);
    return ok;
}

static bool test_scene_document_spot_cutoff(void)
{
    const char* legacy="build/test_tmp/scene_document_cutoff_legacy.hscene";
    const char* restored="build/test_tmp/scene_document_cutoff_restored.hscene";
    const char* profile="build/test_tmp/scene_document_cutoff_profile.hscene";
    henka_scene_document *doc=NULL,*loaded=NULL,*snapshot=NULL;
    henka_scene_light_desc light={HENKA_SCENE_LIGHT_SPOT,{0,1,0},{0,0,-1},{1,1,1},10,50,.94f,.85f,true,{0}};
    henka_scene_light_desc seen={0},before={0};
    bool equal=false,pass=false;
    uint32_t id=UINT32_MAX;
    long length=0;
    FILE* file=NULL;
#define CUT_CHECK(e) do{if(!(e)){fprintf(stderr,"spot cutoff test line %d: %s\n",__LINE__,#e);goto done;}}while(0)
    CUT_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    CUT_CHECK(henka_scene_document_create(&loaded)==HENKA_SUCCESS);
    CUT_CHECK(henka_scene_document_create(&snapshot)==HENKA_SUCCESS);
    for(uint32_t i=0;i<6;++i){light.position.x=(float)i;CUT_CHECK(henka_scene_document_add_light(doc,light,&id)==HENKA_SUCCESS&&id==i);}
    CUT_CHECK(henka_scene_document_save_file(doc,".",legacy)==HENKA_SUCCESS);
    CUT_CHECK(henka_scene_document_get_light(doc,0,&before)==HENKA_SUCCESS);
    light=before;light.upper_cutoff=(henka_scene_spot_cutoff){true,{0,0,-1},-.01f,.005f};
    CUT_CHECK(henka_scene_document_update_light(doc,0,light)==HENKA_ERROR_INVALID_ARGUMENT);
    light.upper_cutoff.up=(henka_vec3){0,1,0};light.upper_cutoff.fade_end_radians=-.02f;
    CUT_CHECK(henka_scene_document_update_light(doc,0,light)==HENKA_ERROR_INVALID_ARGUMENT);
    light.upper_cutoff.fade_end_radians=NAN;
    CUT_CHECK(henka_scene_document_update_light(doc,0,light)==HENKA_ERROR_INVALID_ARGUMENT);
    light.upper_cutoff.fade_end_radians=.005f;light.type=HENKA_SCENE_LIGHT_POINT;
    CUT_CHECK(henka_scene_document_update_light(doc,0,light)==HENKA_ERROR_INVALID_ARGUMENT);
    CUT_CHECK(henka_scene_document_save_file(doc,".",restored)==HENKA_SUCCESS);
    CUT_CHECK(test_scene_document_files_equal(legacy,restored));
    light.type=HENKA_SCENE_LIGHT_SPOT;
    CUT_CHECK(henka_scene_document_update_light(doc,0,light)==HENKA_SUCCESS);
    CUT_CHECK(henka_scene_document_get_light(doc,5,&light)==HENKA_SUCCESS);
    light.upper_cutoff=(henka_scene_spot_cutoff){true,{0,1,0},-.02f,.01f};
    CUT_CHECK(henka_scene_document_update_light(doc,5,light)==HENKA_SUCCESS);
    CUT_CHECK(henka_scene_document_save_file(doc,".",profile)==HENKA_SUCCESS);
    {unsigned char header[8];file=test_scene_document_open_file(profile,"rb");CUT_CHECK(file&&fread(header,1,8,file)==8&&header[4]==36);CUT_CHECK(fseek(file,0,SEEK_END)==0);length=ftell(file);CUT_CHECK(length>52);fclose(file);file=NULL;}
    CUT_CHECK(henka_scene_document_load_file(loaded,".",profile)==HENKA_SUCCESS);
    CUT_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    CUT_CHECK(henka_scene_document_get_light(loaded,0,&seen)==HENKA_SUCCESS&&seen.upper_cutoff.enabled&&seen.upper_cutoff.up.y==1&&seen.upper_cutoff.fade_start_radians==-.01f&&seen.upper_cutoff.fade_end_radians==.005f);
    CUT_CHECK(henka_scene_document_get_light(loaded,5,&seen)==HENKA_SUCCESS&&seen.upper_cutoff.enabled&&seen.upper_cutoff.fade_start_radians==-.02f&&seen.upper_cutoff.fade_end_radians==.01f);
    CUT_CHECK(henka_scene_document_save_file(loaded,".",restored)==HENKA_SUCCESS);
    CUT_CHECK(test_scene_document_files_equal(profile,restored));
    CUT_CHECK(henka_scene_document_copy(snapshot,doc)==HENKA_SUCCESS);
    /* Duplicate second stable ID with a valid checksum must fail closed. */
    CUT_CHECK(test_scene_document_patch_u32_and_checksum(profile,length-24L,0));
    CUT_CHECK(henka_scene_document_load_file(loaded,".",profile)==HENKA_ERROR_INVALID_ARGUMENT);
    CUT_CHECK(henka_scene_document_content_equal(loaded,snapshot,&equal)==HENKA_SUCCESS&&equal);
    CUT_CHECK(henka_scene_document_save_file(doc,".",profile)==HENKA_SUCCESS);
    CUT_CHECK(test_scene_document_patch_u32_and_checksum(profile,length-52L,UINT32_MAX));
    CUT_CHECK(henka_scene_document_load_file(loaded,".",profile)==HENKA_ERROR_INVALID_ARGUMENT);
    CUT_CHECK(henka_scene_document_content_equal(loaded,snapshot,&equal)==HENKA_SUCCESS&&equal);
    CUT_CHECK(henka_scene_document_save_file(doc,".",profile)==HENKA_SUCCESS);
    CUT_CHECK(test_scene_document_patch_u32_and_checksum(profile,length-24L,99));
    CUT_CHECK(henka_scene_document_load_file(loaded,".",profile)==HENKA_ERROR_INVALID_ARGUMENT);
    CUT_CHECK(henka_scene_document_content_equal(loaded,snapshot,&equal)==HENKA_SUCCESS&&equal);
    for(uint32_t i=0;i<6;++i){CUT_CHECK(henka_scene_document_get_light(loaded,i,&seen)==HENKA_SUCCESS);seen.upper_cutoff=(henka_scene_spot_cutoff){0};CUT_CHECK(henka_scene_document_update_light(loaded,i,seen)==HENKA_SUCCESS);}
    CUT_CHECK(henka_scene_document_save_file(loaded,".",restored)==HENKA_SUCCESS);
    CUT_CHECK(test_scene_document_files_equal(legacy,restored));
    pass=true;
done:
    if(file)fclose(file);
    henka_scene_document_destroy(snapshot);henka_scene_document_destroy(loaded);henka_scene_document_destroy(doc);
    (void)remove(profile);(void)remove(restored);(void)remove(legacy);
    return pass;
#undef CUT_CHECK
}

static bool test_scene_document_extended_lights(void)
{
    const char* path="build/test_tmp/scene_document_extended_lights.hscene";
    const char* legacy="build/test_tmp/scene_document_light_legacy28.hscene";
    henka_scene_document *doc=NULL,*loaded=NULL,*copy=NULL;
    henka_scene_light_desc light={HENKA_SCENE_LIGHT_POINT,{0,1,0},{0,-1,0},{1,.8f,.6f},1,10,1,.5f,true, {0}};
    henka_scene_light_desc seen={0};henka_scene_render_resources rr;
    const henka_scene_light_entry* entries=NULL;
    size_t count=0;uint32_t id=UINT32_MAX;bool equal=false,pass=false;
    FILE* file=NULL;long length=0;
#define LIGHT_CHECK(e) do{if(!(e)){fprintf(stderr,"extended light test line %d: %s\n",__LINE__,#e);goto done;}}while(0)
    LIGHT_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_create(&loaded)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_create(&copy)==HENKA_SUCCESS);
    for(uint32_t i=0;i<4;++i){light.position.x=(float)i;LIGHT_CHECK(henka_scene_document_add_light(doc,light,&id)==HENKA_SUCCESS&&id==i);}
    LIGHT_CHECK(henka_scene_document_save_file(doc,".",legacy)==HENKA_SUCCESS);
    {unsigned char header[8];file=test_scene_document_open_file(legacy,"rb");LIGHT_CHECK(file&&fread(header,1,8,file)==8&&header[4]==28);fclose(file);file=NULL;}
    LIGHT_CHECK(henka_scene_document_load_file(loaded,".",legacy)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    for(uint32_t i=4;i<12;++i){light.position.x=(float)i;light.enabled=i!=10;LIGHT_CHECK(henka_scene_document_add_light(doc,light,&id)==HENKA_SUCCESS&&id==i);}
    LIGHT_CHECK(henka_scene_document_remove_light(doc,6)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_get_light(doc,6,&seen)!=HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_add_light(doc,light,&id)==HENKA_SUCCESS&&id==6);
    LIGHT_CHECK(henka_scene_document_remove_light(doc,8)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_get_light(doc,9,&seen)==HENKA_SUCCESS);
    seen.direction=(henka_vec3){1.23f,-2.34f,.88f};
    LIGHT_CHECK(henka_scene_document_update_light(doc,9,seen)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_get_render_resources(doc,&rr)==HENKA_SUCCESS);
    rr.local_lights[0].intensity=2;
    LIGHT_CHECK(henka_scene_document_set_render_resources(doc,rr)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_get_extended_lights(doc,&entries,&count)==HENKA_SUCCESS&&count==7&&entries[4].index==9);
    LIGHT_CHECK(henka_scene_document_get_light(doc,10,&seen)==HENKA_SUCCESS&&!seen.enabled);
    LIGHT_CHECK(henka_scene_document_copy(copy,doc)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_content_equal(copy,doc,&equal)==HENKA_SUCCESS&&equal);
    henka_memory_test_fail_after(1);
    {henka_result r=henka_scene_document_copy(copy,doc);henka_memory_test_disable_failures();LIGHT_CHECK(r==HENKA_ERROR_OUT_OF_MEMORY);}
    LIGHT_CHECK(henka_scene_document_content_equal(copy,doc,&equal)==HENKA_SUCCESS&&equal);
    henka_scene_light_entry different={42,light};
    henka_memory_test_fail_after(0);
    {henka_result r=henka_scene_document_set_extended_lights(doc,&different,1);henka_memory_test_disable_failures();LIGHT_CHECK(r==HENKA_ERROR_OUT_OF_MEMORY);}
    LIGHT_CHECK(henka_scene_document_content_equal(copy,doc,&equal)==HENKA_SUCCESS&&equal);
    LIGHT_CHECK(henka_scene_document_save_file(doc,".",path)==HENKA_SUCCESS);
    {unsigned char header[8];file=test_scene_document_open_file(path,"rb");LIGHT_CHECK(file&&fread(header,1,8,file)==8&&header[4]==29);LIGHT_CHECK(fseek(file,0,SEEK_END)==0);length=ftell(file);LIGHT_CHECK(length>500);fclose(file);file=NULL;}
    LIGHT_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    for(size_t budget=0;budget<3;++budget){
        henka_memory_test_fail_after(budget);
        henka_result r=henka_scene_document_load_file(loaded,".",path);
        henka_memory_test_disable_failures();
        LIGHT_CHECK(r==HENKA_ERROR_OUT_OF_MEMORY);
        LIGHT_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    }
    /* Corrupt the distinct second extension ID into a duplicate with valid
       checksum so the failure exercises identity validation, not CRC. */
    LIGHT_CHECK(test_scene_document_patch_u32_and_checksum(path,length-7L*68L+68L,4));
    LIGHT_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_ERROR_INVALID_ARGUMENT);
    LIGHT_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    LIGHT_CHECK(henka_scene_document_save_file(doc,".",path)==HENKA_SUCCESS);
    LIGHT_CHECK(test_scene_document_patch_u32_and_checksum(path,length-7L*68L-4L,UINT32_MAX));
    LIGHT_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_ERROR_INVALID_ARGUMENT);
    LIGHT_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    LIGHT_CHECK(henka_scene_document_clear(copy)==HENKA_SUCCESS);
    LIGHT_CHECK(henka_scene_document_get_extended_lights(copy,&entries,&count)==HENKA_SUCCESS&&count==0&&entries==NULL);
    pass=true;
done:
    henka_memory_test_disable_failures();if(file)fclose(file);
    henka_scene_document_destroy(copy);henka_scene_document_destroy(loaded);henka_scene_document_destroy(doc);
    (void)remove(path);(void)remove(legacy);return pass;
#undef LIGHT_CHECK
}

/* Shorten the extension while keeping both header payload size and checksum
 * internally consistent; the schema, not generic file integrity, must reject. */
static bool test_scene_document_truncate_precipitation(const char* path)
{
    FILE* file=test_scene_document_open_file(path,"rb");
    unsigned char* bytes=NULL;bool ok=false;long length=0;
    if(!file || fseek(file,0,SEEK_END)!=0 || (length=ftell(file))<=41 || fseek(file,0,SEEK_SET)!=0)
        goto cleanup;
    bytes=malloc((size_t)length);
    if(!bytes || fread(bytes,1U,(size_t)length,file)!=(size_t)length) goto cleanup;
    if(fclose(file)!=0){file=NULL;goto cleanup;}file=NULL;
    const size_t shortened=(size_t)length-1U;
    if(!test_scene_document_legacy_write_u64(bytes,shortened,&(size_t){12U},shortened-40U) ||
        !test_scene_document_legacy_write_u32(bytes,shortened,&(size_t){32U},
            test_scene_document_legacy_checksum(bytes+40U,shortened-40U))) goto cleanup;
    file=test_scene_document_open_file(path,"wb");
    if(!file || fwrite(bytes,1U,shortened,file)!=shortened) goto cleanup;
    if(fclose(file)!=0){file=NULL;goto cleanup;}file=NULL;
    ok=true;
cleanup:
    if(file)fclose(file);
    free(bytes);return ok;
}

static bool test_scene_document_precipitation(void)
{
    const char* v28="build/test_tmp/scene_document_weather_legacy28.hscene";
    const char* v29="build/test_tmp/scene_document_weather_legacy29.hscene";
    const char* v30="build/test_tmp/scene_document_weather30.hscene";
    const char* roundtrip="build/test_tmp/scene_document_weather_roundtrip.hscene";
    henka_scene_document *doc=NULL,*loaded=NULL,*copy=NULL;
    const henka_scene_precipitation_desc weather={.rain=.8f,.snow=.2f,.wind={-4,6},.rain_offset={255.5f,2,3},
        .snow_offset={4,5,6},.storm_strength=.7f,.storm_phase=15.5f};
    henka_scene_precipitation_desc seen={0},invalid=weather;
    henka_scene_light_desc light={HENKA_SCENE_LIGHT_POINT,{0,1,0},{0,-1,0},{1,.8f,.6f},1,10,1,.5f,true, {0}};
    const henka_scene_light_entry extended={9U,light};const henka_scene_light_entry* entries=NULL;
    size_t count=0;bool equal=false,pass=false;
    FILE* file=NULL;long length=0;
    const size_t baseline=henka_memory_get_allocation_count();
#define WEATHER_CHECK(e) do{if(!(e)){fprintf(stderr,"precipitation document line %d: %s\n",__LINE__,#e);goto done;}}while(0)
    WEATHER_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_create(&loaded)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_create(&copy)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_save_file(doc,".",v28)==HENKA_SUCCESS);
    {unsigned char header[8];file=test_scene_document_open_file(v28,"rb");WEATHER_CHECK(file&&fread(header,1,8,file)==8&&header[4]==28);fclose(file);file=NULL;}
    WEATHER_CHECK(henka_scene_document_set_precipitation(doc,weather)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_save_file(doc,".",v30)==HENKA_SUCCESS);
    {unsigned char header[8];file=test_scene_document_open_file(v30,"rb");WEATHER_CHECK(file&&fread(header,1,8,file)==8&&header[4]==30);fclose(file);file=NULL;}
    WEATHER_CHECK(henka_scene_document_load_file(loaded,".",v30)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    WEATHER_CHECK(henka_scene_document_get_precipitation(loaded,&seen)==HENKA_SUCCESS&&seen.rain==weather.rain &&
        seen.snow==weather.snow && seen.wind.x==weather.wind.x && seen.wind.y==weather.wind.y &&
        seen.rain_offset.x==weather.rain_offset.x && seen.rain_offset.y==weather.rain_offset.y && seen.rain_offset.z==weather.rain_offset.z &&
        seen.snow_offset.x==weather.snow_offset.x && seen.snow_offset.y==weather.snow_offset.y && seen.snow_offset.z==weather.snow_offset.z &&
        seen.storm_strength==weather.storm_strength && seen.storm_phase==weather.storm_phase);
    WEATHER_CHECK(henka_scene_document_copy(copy,doc)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_content_equal(copy,doc,&equal)==HENKA_SUCCESS&&equal);
    invalid.rain=NAN;
    WEATHER_CHECK(henka_scene_document_set_precipitation(doc,invalid)==HENKA_ERROR_INVALID_ARGUMENT);
    WEATHER_CHECK(henka_scene_document_content_equal(copy,doc,&equal)==HENKA_SUCCESS&&equal);
    invalid=weather;invalid.snow_offset.z=256.0f;
    WEATHER_CHECK(henka_scene_document_set_precipitation(doc,invalid)==HENKA_ERROR_INVALID_ARGUMENT);
    WEATHER_CHECK(henka_scene_document_load_file(loaded,".",v28)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_get_precipitation(loaded,&seen)==HENKA_SUCCESS&&seen.rain==0.0f&&seen.snow==0.0f&&seen.storm_phase==0.0f);
    WEATHER_CHECK(henka_scene_document_save_file(loaded,".",roundtrip)==HENKA_SUCCESS);
    WEATHER_CHECK(test_scene_document_files_equal(v28,roundtrip));
    WEATHER_CHECK(henka_scene_document_set_precipitation(doc,(henka_scene_precipitation_desc){0})==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_save_file(doc,".",roundtrip)==HENKA_SUCCESS);
    WEATHER_CHECK(test_scene_document_files_equal(v28,roundtrip));
    WEATHER_CHECK(henka_scene_document_set_extended_lights(doc,&extended,1)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_save_file(doc,".",v29)==HENKA_SUCCESS);
    {unsigned char header[8];file=test_scene_document_open_file(v29,"rb");WEATHER_CHECK(file&&fread(header,1,8,file)==8&&header[4]==29);fclose(file);file=NULL;}
    WEATHER_CHECK(henka_scene_document_set_precipitation(doc,weather)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_save_file(doc,".",v30)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_load_file(loaded,".",v30)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    WEATHER_CHECK(henka_scene_document_get_extended_lights(loaded,&entries,&count)==HENKA_SUCCESS&&count==1&&entries[0].index==9U);
    WEATHER_CHECK(henka_scene_document_save_file(loaded,".",roundtrip)==HENKA_SUCCESS);
    WEATHER_CHECK(test_scene_document_files_equal(v30,roundtrip));
    for(size_t budget=0;budget<3U;++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result result=henka_scene_document_load_file(loaded,".",v30);
        henka_memory_test_disable_failures();
        WEATHER_CHECK(result==HENKA_ERROR_OUT_OF_MEMORY);
        WEATHER_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    }
    file=test_scene_document_open_file(v30,"rb");WEATHER_CHECK(file&&fseek(file,0,SEEK_END)==0);
    length=ftell(file);WEATHER_CHECK(length>52);fclose(file);file=NULL;
    /* Valid CRC, malformed rain range, nonfinite storm phase, and mismatched light count. */
    const long offsets[]={length-48L,length-4L,length-48L-68L-4L};
    const uint32_t values[]={UINT32_C(0x40000000),UINT32_C(0x7fc00000),UINT32_MAX};
    for(size_t i=0;i<3U;++i)
    {
        WEATHER_CHECK(henka_scene_document_save_file(doc,".",v30)==HENKA_SUCCESS);
        WEATHER_CHECK(test_scene_document_patch_u32_and_checksum(v30,offsets[i],values[i]));
        WEATHER_CHECK(henka_scene_document_load_file(loaded,".",v30)==HENKA_ERROR_INVALID_ARGUMENT);
        WEATHER_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    }
    WEATHER_CHECK(henka_scene_document_save_file(doc,".",v30)==HENKA_SUCCESS);
    WEATHER_CHECK(test_scene_document_truncate_precipitation(v30));
    WEATHER_CHECK(henka_scene_document_load_file(loaded,".",v30)==HENKA_ERROR_INVALID_ARGUMENT);
    WEATHER_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    WEATHER_CHECK(henka_scene_document_set_precipitation(doc,(henka_scene_precipitation_desc){0})==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_save_file(doc,".",roundtrip)==HENKA_SUCCESS);
    WEATHER_CHECK(test_scene_document_files_equal(v29,roundtrip));
    WEATHER_CHECK(henka_scene_document_load_file(loaded,".",v29)==HENKA_SUCCESS);
    WEATHER_CHECK(henka_scene_document_get_precipitation(loaded,&seen)==HENKA_SUCCESS&&seen.rain==0&&seen.wind.x==0);
    WEATHER_CHECK(henka_scene_document_save_file(loaded,".",roundtrip)==HENKA_SUCCESS&&test_scene_document_files_equal(v29,roundtrip));
    pass=true;
done:
    if(file)fclose(file);
    henka_memory_test_disable_failures();
    henka_scene_document_destroy(copy);henka_scene_document_destroy(loaded);henka_scene_document_destroy(doc);
    (void)remove(v28);(void)remove(v29);(void)remove(v30);(void)remove(roundtrip);
    return pass&&henka_memory_get_allocation_count()==baseline;
#undef WEATHER_CHECK
}

static bool test_scene_document_interaction_proxy(void)
{
    const char* legacy28="build/test_tmp/scene_proxy28.hscene",*legacy29="build/test_tmp/scene_proxy29.hscene";
    const char* legacy30="build/test_tmp/scene_proxy30.hscene",*current="build/test_tmp/scene_proxy31.hscene";
    const char* roundtrip="build/test_tmp/scene_proxy_roundtrip.hscene";
    const char marker[]="PROXY-CODEC-WITNESS";
    henka_scene_document *doc=NULL,*loaded=NULL,*copy=NULL;
    henka_scene_document_id parent=0,child=0,other=0;
    henka_scene_document_object owner=henka_scene_document_object_default(),proxy=owner,foreign=owner,seen={0};
    const henka_scene_precipitation_desc rain={.rain=.7f,.wind={1,-.5f},.storm_phase=3.25f};
    henka_scene_precipitation_desc weather={0};
    const henka_scene_light_entry extended={9U,{HENKA_SCENE_LIGHT_POINT,{0,1,0},{0,-1,0},{1,.8f,.6f},1,10,1,.5f,true,{0}}};
    bool passed=false,equal=false;FILE* file=NULL;uint8_t* bytes=NULL;long length=0,owner_offset=-1;
    const size_t baseline=henka_memory_get_allocation_count();
#define PROXY_CHECK(e) do{if(!(e)){fprintf(stderr,"interaction proxy document %d: %s\n",__LINE__,#e);goto done;}}while(0)
    PROXY_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS&&henka_scene_document_create(&loaded)==HENKA_SUCCESS&&henka_scene_document_create(&copy)==HENKA_SUCCESS);
    owner.id=UINT64_C(0x100000012);owner.interaction.enabled=true;owner.interaction.max_distance=8;
    PROXY_CHECK(henka_scene_document_add_object(doc,&owner,&parent)==HENKA_SUCCESS);
    proxy.parent_id=parent;memcpy(proxy.interaction.prompt,marker,sizeof(marker));
    PROXY_CHECK(henka_scene_document_add_object(doc,&proxy,&child)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_add_object(doc,&foreign,&other)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_get_object(doc,child,&proxy)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_save_file(doc,".",legacy28)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_set_extended_lights(doc,&extended,1)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_save_file(doc,".",legacy29)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_set_precipitation(doc,rain)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_save_file(doc,".",legacy30)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_copy(copy,doc)==HENKA_SUCCESS);
    proxy.interaction.proxy_parent_id=other;
    PROXY_CHECK(henka_scene_document_set_object(doc,&proxy)==HENKA_ERROR_INVALID_ARGUMENT);
    proxy.interaction.proxy_parent_id=parent;proxy.interaction.enabled=true;
    PROXY_CHECK(henka_scene_document_set_object(doc,&proxy)==HENKA_ERROR_INVALID_ARGUMENT);
    PROXY_CHECK(henka_scene_document_content_equal(copy,doc,&equal)==HENKA_SUCCESS&&equal);
    proxy.interaction.enabled=false;
    PROXY_CHECK(henka_scene_document_set_object(doc,&proxy)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_copy(copy,doc)==HENKA_SUCCESS);
    proxy.parent_id=other;proxy.interaction.proxy_parent_id=other;
    PROXY_CHECK(henka_scene_document_set_object(doc,&proxy)==HENKA_ERROR_INVALID_ARGUMENT);
    PROXY_CHECK(henka_scene_document_content_equal(copy,doc,&equal)==HENKA_SUCCESS&&equal);
    proxy.parent_id=parent;proxy.interaction.proxy_parent_id=parent;
    PROXY_CHECK(henka_scene_document_save_file(doc,".",current)==HENKA_SUCCESS);
    file=test_scene_document_open_file(current,"rb");
    PROXY_CHECK(file&&fseek(file,0,SEEK_END)==0&&(length=ftell(file))>80&&fseek(file,0,SEEK_SET)==0);
    bytes=henka_calloc((size_t)length,1U);PROXY_CHECK(bytes&&fread(bytes,1,(size_t)length,file)==(size_t)length);
    fclose(file);file=NULL;
    PROXY_CHECK(bytes[4]==31);
    for(size_t i=40U;i+sizeof(marker)+8U<(size_t)length;++i)
        if(memcmp(bytes+i,marker,sizeof(marker)-1U)==0)
        {PROXY_CHECK(owner_offset<0);owner_offset=(long)(i+sizeof(marker)-1U);}
    PROXY_CHECK(owner_offset>=0);
    henka_free(bytes);bytes=NULL;
    PROXY_CHECK(henka_scene_document_load_file(loaded,".",current)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    PROXY_CHECK(henka_scene_document_get_object(loaded,child,&seen)==HENKA_SUCCESS&&seen.interaction.proxy_parent_id==parent);
    PROXY_CHECK(henka_scene_document_get_precipitation(loaded,&weather)==HENKA_SUCCESS&&weather.rain==rain.rain&&weather.wind.y==rain.wind.y);
    PROXY_CHECK(henka_scene_document_save_file(loaded,".",roundtrip)==HENKA_SUCCESS&&test_scene_document_files_equal(current,roundtrip));
    /* CRC-valid wrong pinned ID, zero ID under a proxy flag, and prior version tag. */
    PROXY_CHECK(test_scene_document_patch_u32_and_checksum(current,owner_offset,0x14U));
    PROXY_CHECK(henka_scene_document_load_file(loaded,".",current)==HENKA_ERROR_INVALID_ARGUMENT);
    PROXY_CHECK(henka_scene_document_content_equal(loaded,copy,&equal)==HENKA_SUCCESS&&equal);
    PROXY_CHECK(henka_scene_document_save_file(doc,".",current)==HENKA_SUCCESS);
    PROXY_CHECK(test_scene_document_patch_u32_and_checksum(current,owner_offset,0U));
    PROXY_CHECK(test_scene_document_patch_u32_and_checksum(current,owner_offset+4L,0U));
    PROXY_CHECK(henka_scene_document_load_file(loaded,".",current)==HENKA_ERROR_INVALID_ARGUMENT);
    PROXY_CHECK(henka_scene_document_content_equal(loaded,copy,&equal)==HENKA_SUCCESS&&equal);
    PROXY_CHECK(henka_scene_document_save_file(doc,".",current)==HENKA_SUCCESS);
    PROXY_CHECK(test_scene_document_patch_u32(current,4L,30U));
    PROXY_CHECK(henka_scene_document_load_file(loaded,".",current)==HENKA_ERROR_INVALID_ARGUMENT);
    PROXY_CHECK(henka_scene_document_content_equal(loaded,copy,&equal)==HENKA_SUCCESS&&equal);
    proxy.interaction.proxy_parent_id=0;
    PROXY_CHECK(henka_scene_document_set_object(doc,&proxy)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_save_file(doc,".",roundtrip)==HENKA_SUCCESS&&test_scene_document_files_equal(legacy30,roundtrip));
    PROXY_CHECK(henka_scene_document_set_precipitation(doc,(henka_scene_precipitation_desc){0})==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_save_file(doc,".",roundtrip)==HENKA_SUCCESS&&test_scene_document_files_equal(legacy29,roundtrip));
    PROXY_CHECK(henka_scene_document_set_extended_lights(doc,NULL,0)==HENKA_SUCCESS);
    proxy.interaction.proxy_parent_id=parent;
    PROXY_CHECK(henka_scene_document_set_object(doc,&proxy)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_save_file(doc,".",current)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_load_file(loaded,".",current)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_get_precipitation(loaded,&weather)==HENKA_SUCCESS&&weather.rain==0);
    proxy.interaction.proxy_parent_id=0;
    PROXY_CHECK(henka_scene_document_set_object(doc,&proxy)==HENKA_SUCCESS);
    PROXY_CHECK(henka_scene_document_save_file(doc,".",roundtrip)==HENKA_SUCCESS&&test_scene_document_files_equal(legacy28,roundtrip));
    passed=true;
done:
    if(file)fclose(file);
    henka_free(bytes);
    henka_scene_document_destroy(copy);henka_scene_document_destroy(loaded);henka_scene_document_destroy(doc);
    (void)remove(legacy28);(void)remove(legacy29);(void)remove(legacy30);(void)remove(current);(void)remove(roundtrip);
    return passed&&henka_memory_get_allocation_count()==baseline;
#undef PROXY_CHECK
}

static bool test_scene_document_oriented_box(void)
{
    const char* legacy="build/test_tmp/scene_obb31.hscene";
    const char* current="build/test_tmp/scene_obb32.hscene";
    const char* roundtrip="build/test_tmp/scene_obb_roundtrip.hscene";
    const char marker[]="ORIENTED-BOX-CODEC-WITNESS";
    henka_scene_document *doc=NULL,*loaded=NULL,*copy=NULL;
    henka_scene_document_id parent=0,child=0,box=0;
    henka_scene_document_object owner=henka_scene_document_object_default(),proxy=owner,object=owner,seen={0},prior={0};
    bool success=false,equal=false;FILE* file=NULL;uint8_t* bytes=NULL;long length=0,shape_offset=-1;
    const size_t baseline=henka_memory_get_allocation_count();
#define OBB_CHECK(e) do{if(!(e)){fprintf(stderr,"oriented box document %d: %s\n",__LINE__,#e);goto done;}}while(0)
    OBB_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS&&henka_scene_document_create(&loaded)==HENKA_SUCCESS&&henka_scene_document_create(&copy)==HENKA_SUCCESS);
    owner.interaction.enabled=true;owner.interaction.max_distance=3.0f;
    OBB_CHECK(henka_scene_document_add_object(doc,&owner,&parent)==HENKA_SUCCESS);
    proxy.parent_id=parent;proxy.interaction.proxy_parent_id=parent;
    OBB_CHECK(henka_scene_document_add_object(doc,&proxy,&child)==HENKA_SUCCESS);
    object.physics.enabled=true;object.physics.box_half_extents=(henka_vec3){0.2f,0.9f,0.7f};
    object.physics.collider_offset=(henka_vec3){0.15f,0.0f,-0.1f};
    object.transform.position=(henka_vec3){1.0f,1.5f,2.0f};
    memcpy(object.interaction.prompt,marker,sizeof(marker));
    OBB_CHECK(henka_scene_document_add_object(doc,&object,&box)==HENKA_SUCCESS);
    OBB_CHECK(henka_scene_document_get_object(doc,box,&object)==HENKA_SUCCESS);
    prior=object;
    OBB_CHECK(henka_scene_document_save_file(doc,".",legacy)==HENKA_SUCCESS);
    object.physics.shape=HENKA_PHYSICS_SHAPE_ORIENTED_BOX;
    object.transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},0.71f);
    object.transform.scale=(henka_vec3){1.2f,0.9f,1.1f};
    /* An earlier proxy must not hide a newer OBB later in the document. */
    OBB_CHECK(henka_scene_document_set_object(doc,&object)==HENKA_SUCCESS);
    OBB_CHECK(henka_scene_document_copy(copy,doc)==HENKA_SUCCESS);
    seen=object;seen.physics.box_half_extents.z=0;
    OBB_CHECK(henka_scene_document_set_object(doc,&seen)==HENKA_ERROR_INVALID_ARGUMENT);
    seen=object;seen.physics.shape=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
    OBB_CHECK(henka_scene_document_set_object(doc,&seen)==HENKA_ERROR_INVALID_ARGUMENT);
    seen=object;seen.physics.shape=HENKA_PHYSICS_SHAPE_COMPOUND;
    OBB_CHECK(henka_scene_document_set_object(doc,&seen)==HENKA_ERROR_INVALID_ARGUMENT);
    OBB_CHECK(henka_scene_document_content_equal(copy,doc,&equal)==HENKA_SUCCESS&&equal);
    OBB_CHECK(henka_scene_document_save_file(doc,".",current)==HENKA_SUCCESS);
    file=test_scene_document_open_file(current,"rb");
    OBB_CHECK(file&&fseek(file,0,SEEK_END)==0&&(length=ftell(file))>80&&fseek(file,0,SEEK_SET)==0);
    bytes=henka_calloc((size_t)length,1U);OBB_CHECK(bytes&&fread(bytes,1,(size_t)length,file)==(size_t)length);
    fclose(file);file=NULL;
    OBB_CHECK(bytes[4]==32);
    for(size_t i=40U;i+sizeof(marker)+8U<(size_t)length;++i)
        if(memcmp(bytes+i,marker,sizeof(marker)-1U)==0)
        {OBB_CHECK(shape_offset<0);shape_offset=(long)(i+sizeof(marker)-1U+4U);}
    OBB_CHECK(shape_offset>=0&&bytes[shape_offset]==(uint8_t)HENKA_PHYSICS_SHAPE_ORIENTED_BOX);
    henka_free(bytes);bytes=NULL;
    OBB_CHECK(henka_scene_document_load_file(loaded,".",current)==HENKA_SUCCESS);
    OBB_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    OBB_CHECK(henka_scene_document_get_object(loaded,box,&seen)==HENKA_SUCCESS&&seen.physics.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX&&seen.physics.collider_offset.x==0.15f&&seen.transform.scale.z==1.1f);
    OBB_CHECK(henka_scene_document_save_file(loaded,".",roundtrip)==HENKA_SUCCESS&&test_scene_document_files_equal(current,roundtrip));
    OBB_CHECK(test_scene_document_patch_u32(current,4L,31U));
    OBB_CHECK(henka_scene_document_load_file(loaded,".",current)==HENKA_ERROR_INVALID_ARGUMENT);
    OBB_CHECK(henka_scene_document_content_equal(loaded,copy,&equal)==HENKA_SUCCESS&&equal);
    OBB_CHECK(henka_scene_document_save_file(doc,".",current)==HENKA_SUCCESS);
    OBB_CHECK(test_scene_document_patch_u32_and_checksum(current,shape_offset,(uint32_t)HENKA_PHYSICS_SHAPE_TRIANGLE_MESH));
    OBB_CHECK(henka_scene_document_load_file(loaded,".",current)==HENKA_ERROR_INVALID_ARGUMENT);
    OBB_CHECK(henka_scene_document_content_equal(loaded,copy,&equal)==HENKA_SUCCESS&&equal);
    /* A disabled authored collider keeps its exact shape and new schema. */
    object.physics.enabled=false;
    OBB_CHECK(henka_scene_document_set_object(doc,&object)==HENKA_SUCCESS&&henka_scene_document_save_file(doc,".",current)==HENKA_SUCCESS);
    OBB_CHECK(henka_scene_document_load_file(loaded,".",current)==HENKA_SUCCESS&&henka_scene_document_get_object(loaded,box,&seen)==HENKA_SUCCESS&&seen.physics.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX&&!seen.physics.enabled);
    /* Returning to the pre-extension configuration restores exact old bytes. */
    OBB_CHECK(henka_scene_document_set_object(doc,&prior)==HENKA_SUCCESS);
    OBB_CHECK(henka_scene_document_save_file(doc,".",roundtrip)==HENKA_SUCCESS&&test_scene_document_files_equal(legacy,roundtrip));
    success=true;
done:
    if(file)fclose(file);
    henka_free(bytes);henka_scene_document_destroy(copy);henka_scene_document_destroy(loaded);henka_scene_document_destroy(doc);
    (void)remove(legacy);(void)remove(current);(void)remove(roundtrip);
    return success&&henka_memory_get_allocation_count()==baseline;
#undef OBB_CHECK
}

static bool test_scene_document_hinged_door(void)
{
    const char* old="build/test_tmp/door32.hscene",*path="build/test_tmp/door33.hscene",
        *round="build/test_tmp/door_roundtrip.hscene";
    henka_scene_document *doc=NULL,*loaded=NULL;
    henka_scene_document_id id=0;
    henka_scene_document_object door=henka_scene_document_object_default(),prior,seen;
    bool equal=false,ok=false;
    const size_t baseline=henka_memory_get_allocation_count();
#define DOOR_CHECK(e) do{if(!(e)){fprintf(stderr,"hinged door document %d: %s\n",__LINE__,#e);goto done;}}while(0)
    DOOR_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS&&henka_scene_document_create(&loaded)==HENKA_SUCCESS);
    door.physics.enabled=true;door.physics.body_type=HENKA_PHYSICS_BODY_KINEMATIC;
    door.physics.shape=HENKA_PHYSICS_SHAPE_ORIENTED_BOX;door.physics.box_half_extents=(henka_vec3){.5f,1,.05f};
    door.interaction.enabled=true;door.interaction.max_distance=3;
    DOOR_CHECK(henka_scene_document_add_object(doc,&door,&id)==HENKA_SUCCESS&&henka_scene_document_get_object(doc,id,&door)==HENKA_SUCCESS);
    prior=door;
    DOOR_CHECK(henka_scene_document_save_file(doc,".",old)==HENKA_SUCCESS);
    door.hinged_door=(henka_scene_document_hinged_door){true,{-.5f,0,-.05f},{0,1.57079632679f,0},60};
    DOOR_CHECK(henka_scene_document_set_object(doc,&door)==HENKA_SUCCESS);
    DOOR_CHECK(henka_scene_document_save_file(doc,".",path)==HENKA_SUCCESS);
    DOOR_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_SUCCESS);
    DOOR_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    DOOR_CHECK(henka_scene_document_get_object(loaded,id,&seen)==HENKA_SUCCESS&&seen.hinged_door.enabled&&seen.hinged_door.duration_ticks==60&&seen.hinged_door.hinge_local.x==-.5f);
    DOOR_CHECK(henka_scene_document_save_file(loaded,".",round)==HENKA_SUCCESS&&test_scene_document_files_equal(path,round));
    DOOR_CHECK(test_scene_document_patch_u32(path,4L,32U));
    DOOR_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_ERROR_INVALID_ARGUMENT);
    DOOR_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    seen=door;seen.physics.collider_offset.x=.01f;
    DOOR_CHECK(henka_scene_document_set_object(doc,&seen)==HENKA_ERROR_INVALID_ARGUMENT);
    seen=door;seen.hinged_door.duration_ticks=0;
    DOOR_CHECK(henka_scene_document_set_object(doc,&seen)==HENKA_ERROR_INVALID_ARGUMENT);
    seen=door;seen.hinged_door.enabled=false;
    DOOR_CHECK(henka_scene_document_set_object(doc,&seen)==HENKA_ERROR_INVALID_ARGUMENT);
    seen=door;seen.interaction.enabled=false;
    DOOR_CHECK(henka_scene_document_set_object(doc,&seen)==HENKA_ERROR_INVALID_ARGUMENT);
    DOOR_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    DOOR_CHECK(henka_scene_document_set_object(doc,&prior)==HENKA_SUCCESS);
    DOOR_CHECK(henka_scene_document_save_file(doc,".",round)==HENKA_SUCCESS&&test_scene_document_files_equal(old,round));
    DOOR_CHECK(henka_scene_document_load_file(loaded,".",old)==HENKA_SUCCESS&&henka_scene_document_get_object(loaded,id,&seen)==HENKA_SUCCESS&&!seen.hinged_door.enabled);
    DOOR_CHECK(henka_scene_document_set_object(doc, &door) == HENKA_SUCCESS);
    /* A descriptor after a door must select v34 for the entire document. */
    henka_scene_document_object textured = henka_scene_document_object_default();
    henka_scene_document_renderer* renderer = &textured.renderer;
    renderer->material_override = true;
    memcpy(renderer->material_path, "materials/sample", sizeof("materials/sample"));
    memcpy(renderer->normal_texture_path, "maps/detail.png", sizeof("maps/detail.png"));
    memcpy(renderer->thickness_texture_path, "maps/detail.png", sizeof("maps/detail.png"));
    renderer->texture_override_mask = HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_NORMAL |
        HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_THICKNESS;
    renderer->texture_descriptor_mask = renderer->texture_override_mask;
    renderer->texture_descriptors[1] = henka_texture_descriptor_default_normal();
    renderer->texture_descriptors[6] = henka_texture_descriptor_default_data();
    henka_scene_document_id texture_id = 0U;
    DOOR_CHECK(henka_scene_document_add_object(doc, &textured, &texture_id) == HENKA_SUCCESS);
    DOOR_CHECK(henka_scene_document_save_file(doc, ".", path) == HENKA_SUCCESS);
    DOOR_CHECK(henka_scene_document_load_file(loaded, ".", path) == HENKA_SUCCESS);
    DOOR_CHECK(henka_scene_document_get_object(loaded, texture_id, &seen) == HENKA_SUCCESS);
    DOOR_CHECK(seen.renderer.texture_descriptor_mask == renderer->texture_descriptor_mask);
    DOOR_CHECK(henka_texture_descriptor_equal(&seen.renderer.texture_descriptors[1], &renderer->texture_descriptors[1]));
    DOOR_CHECK(henka_texture_descriptor_equal(&seen.renderer.texture_descriptors[6], &renderer->texture_descriptors[6]));
    DOOR_CHECK(henka_scene_document_save_file(loaded, ".", round) == HENKA_SUCCESS &&
        test_scene_document_files_equal(path, round));
    DOOR_CHECK(test_scene_document_patch_u32(path, 4L, 33U));
    DOOR_CHECK(henka_scene_document_load_file(loaded, ".", path) == HENKA_ERROR_INVALID_ARGUMENT);
    seen.renderer.texture_descriptors[1].anisotropy = NAN;
    DOOR_CHECK(henka_scene_document_set_object(doc, &seen) == HENKA_ERROR_INVALID_ARGUMENT);
    seen.renderer = *renderer;
    seen.renderer.texture_descriptor_mask |= HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_EMISSIVE;
    DOOR_CHECK(henka_scene_document_set_object(doc, &seen) == HENKA_ERROR_INVALID_ARGUMENT);
    DOOR_CHECK(henka_scene_document_content_equal(doc, loaded, &equal) == HENKA_SUCCESS && equal);
    DOOR_CHECK(henka_scene_document_remove_object(doc, texture_id) == HENKA_SUCCESS);
    ok=true;
done:
    henka_scene_document_destroy(doc);henka_scene_document_destroy(loaded);
    (void)remove(old);(void)remove(path);(void)remove(round);
    return ok&&henka_memory_get_allocation_count()==baseline;
#undef DOOR_CHECK
}

static bool test_explicit_material_value_admission(void)
{
    henka_scene_document *doc=NULL,*baseline=NULL;
    henka_scene_document_object source=henka_scene_document_object_default(),candidate;
    henka_scene_document_id id=0;
    bool same=false,ok=false;
    const size_t allocations=henka_memory_get_allocation_count();
#define MAT_DOC_CHECK(c) do{if(!(c)){fprintf(stderr,"explicit material admission line %d: %s\n",__LINE__,#c);goto mat_doc_done;}}while(0)
    MAT_DOC_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    MAT_DOC_CHECK(henka_scene_document_create(&baseline)==HENKA_SUCCESS);
    source.renderer.material_override=true;
    MAT_DOC_CHECK(henka_scene_document_add_object(doc,&source,&id)==HENKA_SUCCESS);
    MAT_DOC_CHECK(henka_scene_document_get_object(doc,id,&source)==HENKA_SUCCESS);
    MAT_DOC_CHECK(henka_scene_document_copy(baseline,doc)==HENKA_SUCCESS);
    candidate=source;candidate.renderer.roughness=.04f;
    MAT_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_ERROR_INVALID_ARGUMENT);
    candidate=source;candidate.renderer.base_color.x=1.01f;
    MAT_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_ERROR_INVALID_ARGUMENT);
    candidate=source;candidate.renderer.emissive.y=-.01f;
    MAT_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_ERROR_INVALID_ARGUMENT);
    candidate=source;candidate.renderer.emissive_strength=101.0f;
    MAT_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_ERROR_INVALID_ARGUMENT);
    MAT_DOC_CHECK(henka_scene_document_content_equal(doc,baseline,&same)==HENKA_SUCCESS&&same);
    candidate=source;candidate.renderer.roughness=.045f;candidate.renderer.ior=1.333f;
    candidate.renderer.transmission=1.0f;candidate.renderer.thickness=.017f;
    henka_material projected=henka_material_default();
    static const char owner_name[]="Borrowed material name";
    projected.name=owner_name;
    MAT_DOC_CHECK(henka_scene_document_overlay_material_values(&candidate.renderer,&projected)==HENKA_SUCCESS);
    MAT_DOC_CHECK(projected.name==owner_name && projected.roughness==candidate.renderer.roughness &&
        projected.transmission==candidate.renderer.transmission &&
        projected.ior==candidate.renderer.ior && projected.thickness==candidate.renderer.thickness &&
        henka_material_validate_values(&projected)==HENKA_SUCCESS);
    MAT_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_SUCCESS);
    /* Legacy inactive scalar snapshots remain opaque data: these values
       do not own runtime material presentation when override is disabled. */
    candidate=source;candidate.renderer.material_override=false;candidate.renderer.roughness=.04f;
    MAT_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_SUCCESS);
    ok=true;
mat_doc_done:
    henka_scene_document_destroy(baseline);henka_scene_document_destroy(doc);
    return ok&&henka_memory_get_allocation_count()==allocations;
#undef MAT_DOC_CHECK
}

static bool test_native_static_mesh_document(void)
{
    const char* path="test-native-static-mesh.hscene";
    const char* round="test-native-static-mesh-round.hscene";
    henka_scene_document *doc=NULL,*loaded=NULL;
    henka_scene_document_object o=henka_scene_document_object_default(),candidate,seen;
    henka_scene_document_id id=0;
    bool pass=false,equal=false;
    const size_t baseline=henka_memory_get_allocation_count();
#define MESH_DOC_CHECK(c) do { if (!(c)) { fprintf(stderr,"native mesh document line %d: %s\n",__LINE__,#c); goto done_mesh; } } while(0)
    MESH_DOC_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_create(&loaded)==HENKA_SUCCESS);
    o.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    memcpy(o.source.path,"test-surface.hams",sizeof("test-surface.hams"));
    o.physics.enabled=true;
    o.physics.shape=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
    o.physics.layer=4U;o.physics.mask=8U;
    o.transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},.5f);
    MESH_DOC_CHECK(henka_scene_document_add_object(doc,&o,&id)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_get_object(doc,id,&o)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_save_file(doc,".",path)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    MESH_DOC_CHECK(henka_scene_document_save_file(loaded,".",round)==HENKA_SUCCESS&&test_scene_document_files_equal(path,round));
    MESH_DOC_CHECK(test_scene_document_patch_u32(path,4L,34U));
    MESH_DOC_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_ERROR_INVALID_ARGUMENT);
    MESH_DOC_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    candidate=o;candidate.physics.body_type=HENKA_PHYSICS_BODY_DYNAMIC;candidate.physics.mass=1;
    MESH_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_ERROR_INVALID_ARGUMENT);
    candidate=o;candidate.physics.body_type=HENKA_PHYSICS_BODY_KINEMATIC;
    MESH_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_ERROR_INVALID_ARGUMENT);
    candidate=o;candidate.physics.is_trigger=true;
    MESH_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_ERROR_INVALID_ARGUMENT);
    /* The document owns only the structural reference; the native owner
     * must validate canonical material-only metadata before publication.
     * First prove all prior denials preserve the existing document. */
    candidate=o;candidate.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_ASSET;candidate.source.asset_kind=HENKA_SCENE_DOCUMENT_ASSET_MESH;
    MESH_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_ERROR_INVALID_ARGUMENT);
    MESH_DOC_CHECK(henka_scene_document_get_object(doc,id,&seen)==HENKA_SUCCESS&&seen.physics.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH);
    MESH_DOC_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    candidate=o;memcpy(candidate.source.native_metadata_path,"material.native-settings",sizeof("material.native-settings"));
    MESH_DOC_CHECK(henka_scene_document_set_object(doc,&candidate)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_save_file(doc,".",path)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    MESH_DOC_CHECK(henka_scene_document_save_file(loaded,".",round)==HENKA_SUCCESS&&test_scene_document_files_equal(path,round));
    MESH_DOC_CHECK(test_scene_document_patch_u32(path,4L,36U));
    MESH_DOC_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_ERROR_INVALID_ARGUMENT);
    MESH_DOC_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    MESH_DOC_CHECK(test_scene_document_patch_u32(path,4L,35U));
    MESH_DOC_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_ERROR_INVALID_ARGUMENT);
    MESH_DOC_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    /* v37 must coexist with actual v36 light profiles, without dropping
     * either independently authored authority on decode/re-encode. */
    henka_scene_light_desc light={HENKA_SCENE_LIGHT_SPOT,{0,1,0},{0,0,-1},{1,1,1},10,50,.94f,.85f,true,{0}};
    light.upper_cutoff=(henka_scene_spot_cutoff){true,{0,1,0},-.02f,.01f};
    uint32_t light_id=UINT32_MAX;
    MESH_DOC_CHECK(henka_scene_document_add_light(doc,light,&light_id)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_save_file(doc,".",path)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_SUCCESS);
    MESH_DOC_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
    MESH_DOC_CHECK(henka_scene_document_save_file(loaded,".",round)==HENKA_SUCCESS&&test_scene_document_files_equal(path,round));
    {
        henka_scene_environment_desc env = henka_scene_environment_default();
        env.cloud_geometry = HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL;
        env.clouds = henka_scene_cloud_default();
        MESH_DOC_CHECK(henka_scene_document_set_environment(doc,env)==HENKA_SUCCESS);
        MESH_DOC_CHECK(henka_scene_document_save_file(doc,".",path)==HENKA_SUCCESS);
        MESH_DOC_CHECK(henka_scene_document_load_file(loaded,".",path)==HENKA_SUCCESS);
        MESH_DOC_CHECK(henka_scene_document_content_equal(doc,loaded,&equal)==HENKA_SUCCESS&&equal);
        MESH_DOC_CHECK(henka_scene_document_save_file(loaded,".",round)==HENKA_SUCCESS&&test_scene_document_files_equal(path,round));
    }
    pass=true;
done_mesh:
    henka_scene_document_destroy(loaded);henka_scene_document_destroy(doc);
    (void)remove(path);(void)remove(round);
    return pass&&henka_memory_get_allocation_count()==baseline;
#undef MESH_DOC_CHECK
}
static bool test_scene_document_cloud_geometry(void)
{
    const char* path = "test-cloud-geometry.hscene";
    const char* round = "test-cloud-geometry-round.hscene";
    const char* legacy = "test-cloud-geometry-planar.hscene";
    const size_t baseline = henka_memory_get_allocation_count();
    henka_scene_document *doc = NULL, *loaded = NULL;
    henka_scene_environment_desc env = henka_scene_environment_default(), observed;
    bool equal = false, pass = false;
    FILE* file = NULL;
    unsigned char version[4];
    long length = 0L;
    /* No objects, extended lights or profiles. v38 appends the mode before
     * the name, then an empty light count, precipitation and profile count. */
    const long tail_bytes = 4L + 2L + (long)strlen(HENKA_SCENE_DOCUMENT_DEFAULT_NAME) + 4L + 48L + 4L;
#define CLOUD_CHECK(c) do { if (!(c)) { fprintf(stderr,"cloud geometry document line %d: %s\n",__LINE__,#c); goto done_cloud; } } while(0)
    CLOUD_CHECK(henka_scene_document_create(&doc) == HENKA_SUCCESS);
    CLOUD_CHECK(henka_scene_document_create(&loaded) == HENKA_SUCCESS);
    env.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    env.clouds = henka_scene_cloud_default();
    env.clouds.enabled = true;
    CLOUD_CHECK(env.cloud_geometry == HENKA_SCENE_CLOUD_GEOMETRY_PLANAR);
    CLOUD_CHECK(henka_scene_document_set_environment(doc, env) == HENKA_SUCCESS);
    CLOUD_CHECK(henka_scene_document_save_file(doc, ".", legacy) == HENKA_SUCCESS);
    file = test_scene_document_open_file(legacy, "rb");
    CLOUD_CHECK(file != NULL && fseek(file, 4L, SEEK_SET) == 0 &&
        fread(version, 1U, sizeof(version), file) == sizeof(version) && version[0] == 28U);
    { const int closed = fclose(file); file = NULL; CLOUD_CHECK(closed == 0); }
    env.cloud_geometry = HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL;
    CLOUD_CHECK(henka_scene_document_set_environment(doc, env) == HENKA_SUCCESS);
    CLOUD_CHECK(henka_scene_document_save_file(doc, ".", path) == HENKA_SUCCESS);
    file = test_scene_document_open_file(path, "rb");
    CLOUD_CHECK(file != NULL && fseek(file, 4L, SEEK_SET) == 0 &&
        fread(version, 1U, sizeof(version), file) == sizeof(version) && version[0] == 38U &&
        fseek(file, 0L, SEEK_END) == 0 && (length = ftell(file)) > tail_bytes);
    { const int closed = fclose(file); file = NULL; CLOUD_CHECK(closed == 0); }
    CLOUD_CHECK(henka_scene_document_load_file(loaded, ".", path) == HENKA_SUCCESS);
    CLOUD_CHECK(henka_scene_document_get_environment(loaded, &observed) == HENKA_SUCCESS &&
        observed.cloud_geometry == HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL);
    CLOUD_CHECK(henka_scene_document_content_equal(doc, loaded, &equal) == HENKA_SUCCESS && equal);
    CLOUD_CHECK(henka_scene_document_save_file(loaded, ".", round) == HENKA_SUCCESS &&
        test_scene_document_files_equal(path, round));
    CLOUD_CHECK(test_scene_document_patch_u32_and_checksum(path, length - tail_bytes, 2U));
    CLOUD_CHECK(henka_scene_document_load_file(loaded, ".", path) == HENKA_ERROR_INVALID_ARGUMENT);
    CLOUD_CHECK(henka_scene_document_content_equal(doc, loaded, &equal) == HENKA_SUCCESS && equal);
    CLOUD_CHECK(henka_scene_document_save_file(doc, ".", path) == HENKA_SUCCESS);
    /* base-height is the fourth field in the 48-byte cloud block, then
     * four-byte lunar fraction, before the four-byte cloud mode. */
    CLOUD_CHECK(test_scene_document_patch_u32_and_checksum(path, length - tail_bytes - 40L,
        UINT32_C(0xc0000000)));
    CLOUD_CHECK(henka_scene_document_load_file(loaded, ".", path) == HENKA_ERROR_INVALID_ARGUMENT);
    CLOUD_CHECK(henka_scene_document_content_equal(doc, loaded, &equal) == HENKA_SUCCESS && equal);
    env.clouds.base_height = -2.0f;
    CLOUD_CHECK(henka_scene_document_set_environment(doc, env) == HENKA_ERROR_INVALID_ARGUMENT);
    CLOUD_CHECK(henka_scene_document_content_equal(doc, loaded, &equal) == HENKA_SUCCESS && equal);
    CLOUD_CHECK(henka_scene_document_load_file(loaded, ".", legacy) == HENKA_SUCCESS);
    CLOUD_CHECK(henka_scene_document_get_environment(loaded, &observed) == HENKA_SUCCESS &&
        observed.cloud_geometry == HENKA_SCENE_CLOUD_GEOMETRY_PLANAR);
    CLOUD_CHECK(henka_scene_document_save_file(loaded, ".", round) == HENKA_SUCCESS &&
        test_scene_document_files_equal(legacy, round));
    CLOUD_CHECK(henka_scene_document_content_equal(doc, loaded, &equal) == HENKA_SUCCESS && !equal);
    pass = true;
done_cloud:
    if (file != NULL) (void)fclose(file);
    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(doc);
    (void)remove(path); (void)remove(round); (void)remove(legacy);
    return pass && henka_memory_get_allocation_count() == baseline;
#undef CLOUD_CHECK
}

static bool test_scene_document_dynamic_inventory(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene_document *doc=NULL,*copy=NULL;
    bool ok=false,equal=false;
    henka_scene_document_id id=0;
    henka_scene_document_object object=henka_scene_document_object_default();
    unsigned growth_failures=0;
    const char* path="build/test_tmp/dynamic-scene-inventory.hscene";
    if(henka_scene_document_create(&doc)!=HENKA_SUCCESS||
       henka_scene_document_create(&copy)!=HENKA_SUCCESS)goto done;
    for(unsigned i=0;i<1200U;++i)
    {
        const size_t before=henka_scene_document_get_object_count(doc);
        henka_memory_test_fail_after(0U);
        henka_result r=henka_scene_document_add_object(doc,&object,&id);
        henka_memory_test_disable_failures();
        if(r==HENKA_ERROR_OUT_OF_MEMORY)
        {
            ++growth_failures;
            if(henka_scene_document_get_object_count(doc)!=before)goto done;
            r=henka_scene_document_add_object(doc,&object,&id);
        }
        if(r!=HENKA_SUCCESS||id!=(uint64_t)i+1U)goto done;
    }
    if(!growth_failures||henka_scene_document_get_object_count(doc)!=1200U||
       henka_scene_document_validate(doc)!=HENKA_SUCCESS)goto done;
    henka_memory_test_fail_after(1U);
    henka_result r=henka_scene_document_copy(copy,doc);
    henka_memory_test_disable_failures();
    if(r!=HENKA_ERROR_OUT_OF_MEMORY||henka_scene_document_get_object_count(copy)!=0U||
       henka_scene_document_copy(copy,doc)!=HENKA_SUCCESS||
       henka_scene_document_content_equal(doc,copy,&equal)!=HENKA_SUCCESS||!equal||
       henka_scene_document_save_file(doc,".",path)!=HENKA_SUCCESS||
       henka_scene_document_clear(copy)!=HENKA_SUCCESS||
       henka_scene_document_load_file(copy,".",path)!=HENKA_SUCCESS||
       henka_scene_document_content_equal(doc,copy,&equal)!=HENKA_SUCCESS||!equal||
       henka_scene_document_remove_object(doc,1200U)!=HENKA_SUCCESS||
       henka_scene_document_get_object_count(copy)!=1200U||
       henka_scene_document_clear(doc)!=HENKA_SUCCESS||
       henka_scene_document_add_object(doc,&object,&id)!=HENKA_SUCCESS||id!=1U)goto done;
    ok=true;
done:
    henka_memory_test_disable_failures();
    henka_scene_document_destroy(doc);henka_scene_document_destroy(copy);
    (void)remove(path);
    if(!ok)fprintf(stderr,"Dynamic scene object inventory or transactional growth failed.\n");
    return ok&&henka_memory_get_allocation_count()==baseline;
}

static bool test_scene_document_particle_scatter(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const char* path="scene-particle-scatter-roundtrip.hscene";
    henka_scene_document *d=NULL,*copy=NULL;
    assert(henka_scene_document_create(&d)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&copy)==HENKA_SUCCESS);
    henka_scene_document_object object=henka_scene_document_object_default();
    object.renderer.material_override=true;
    object.renderer.material_type=HENKA_MATERIAL_TYPE_PARTICLE_SCATTER;
    object.renderer.alpha_mode=HENKA_MATERIAL_ALPHA_BLENDED;
    object.renderer.double_sided=true;
    object.renderer.cast_shadows=false;
    object.renderer.specular_factor=0.0f;
    henka_scene_document_id id=0;
    assert(henka_scene_document_add_object(d,&object,&id)==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(d,id,&object)==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(d,".",path)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(copy,".",path)==HENKA_SUCCESS);
    bool equal=false;
    assert(henka_scene_document_content_equal(d,copy,&equal)==HENKA_SUCCESS&&equal);
    henka_scene_document_object invalid=object;
    invalid.renderer.cast_shadows=true;
    assert(henka_scene_document_set_object(d,&invalid)!=HENKA_SUCCESS);
    invalid=object;invalid.renderer.emissive_strength=1.0f;
    assert(henka_scene_document_set_object(d,&invalid)!=HENKA_SUCCESS);
    invalid=object;invalid.renderer.material_type=HENKA_MATERIAL_TYPE_PROCEDURAL_RESERVED;
    assert(henka_scene_document_set_object(d,&invalid)!=HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(d,copy,&equal)==HENKA_SUCCESS&&equal);
    henka_scene_document_destroy(copy);henka_scene_document_destroy(d);
    assert(remove(path)==0 && henka_memory_get_allocation_count()==baseline);
    return true;
}

static void test_scene_document_parent_pose_admission(void)
{
    henka_scene_document* document = NULL;
    henka_scene* scene = NULL;
    henka_scene_document_object parent = henka_scene_document_object_default();
    henka_scene_document_object child = henka_scene_document_object_default();
    henka_scene_document_object observed;
    henka_scene_document_id parent_id = 0U, child_id = 99U;
    assert(henka_scene_document_create(&document) == HENKA_SUCCESS);
    assert(henka_scene_create(&scene) == HENKA_SUCCESS);
    (void)snprintf(parent.name,sizeof(parent.name),"Parent scale test");
    (void)snprintf(child.name,sizeof(child.name),"Child scale test");
    parent.transform.scale = (henka_vec3){2.0f,1.0f,2.0f};
    assert(henka_scene_document_add_object(document,&parent,&parent_id)==HENKA_SUCCESS);
    const henka_entity runtime_parent=henka_scene_create_entity(scene);
    const henka_entity runtime_child=henka_scene_create_entity(scene);
    assert(runtime_parent!=HENKA_INVALID_ENTITY && runtime_child!=HENKA_INVALID_ENTITY);
    assert(henka_scene_set_entity_transform(scene,runtime_parent,parent.transform)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_parent(scene,runtime_child,runtime_parent,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_ERROR_INVALID_ARGUMENT);
    child.parent_id=parent_id;
    assert(henka_scene_document_add_object(document,&child,&child_id)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(child_id==99U && henka_scene_document_get_object_count(document)==1U);
    assert(henka_scene_document_get_object(document,parent_id,&parent)==HENKA_SUCCESS);
    parent.transform.scale=(henka_vec3){-2.0f,2.0f,2.0f};
    assert(henka_scene_document_set_object(document,&parent)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_transform(scene,runtime_parent,parent.transform)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_parent(scene,runtime_child,runtime_parent,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    child.transform.scale=(henka_vec3){3.0f,1.0f,2.0f}; /* nonuniform leaf remains valid */
    assert(henka_scene_document_add_object(document,&child,&child_id)==HENKA_SUCCESS);
    assert(child_id==parent_id+1U);
    parent.transform.scale=(henka_vec3){2.0f,1.0f,2.0f};
    assert(henka_scene_document_set_object(document,&parent)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_scene_document_get_object(document,parent_id,&observed)==HENKA_SUCCESS);
    assert(observed.transform.scale.x==-2.0f && observed.transform.scale.y==2.0f);
    assert(henka_scene_document_get_object(document,child_id,&observed)==HENKA_SUCCESS);
    assert(observed.parent_id==parent_id && observed.transform.scale.x==3.0f);
    /* A historically serialized nonuniform parent remains readable, but
     * Save must not replace a valid scene until the parent is repaired. */
    {
        const char* historical_path="build/test_tmp/scene_document_parent_pose_legacy.hscene";
        const char* target_path="build/test_tmp/scene_document_parent_pose_target.hscene";
        henka_scene_document* historical=NULL;
        henka_scene_document* target=NULL;
        assert(henka_scene_document_create(&historical)==HENKA_SUCCESS);
        assert(henka_scene_document_create(&target)==HENKA_SUCCESS);
        assert(henka_scene_document_save_file(document,".",historical_path)==HENKA_SUCCESS);
        assert(henka_scene_document_save_file(document,".",target_path)==HENKA_SUCCESS);
        assert(test_scene_document_patch_u32_and_checksum(historical_path,
            40L+2L*(long)sizeof(uint64_t)+(long)sizeof(uint32_t)+(long)sizeof(uint16_t)+
            (long)strlen(parent.name)+8L*(long)sizeof(uint32_t),UINT32_C(0x3f800000)));
        assert(henka_scene_document_load_file(historical,".",historical_path)==HENKA_SUCCESS);
        assert(henka_scene_document_get_object(historical,parent_id,&observed)==HENKA_SUCCESS);
        assert(observed.transform.scale.x==-2.0f && observed.transform.scale.y==1.0f);
        assert(henka_scene_document_save_file(historical,".",target_path)==HENKA_ERROR_INVALID_ARGUMENT);
        assert(henka_scene_document_load_file(target,".",target_path)==HENKA_SUCCESS);
        assert(henka_scene_document_get_object(target,parent_id,&observed)==HENKA_SUCCESS);
        assert(observed.transform.scale.y==2.0f);
        assert(henka_scene_document_get_object(historical,parent_id,&observed)==HENKA_SUCCESS);
        observed.transform.scale.y=2.0f;
        assert(henka_scene_document_set_object(historical,&observed)==HENKA_SUCCESS);
        assert(henka_scene_document_save_file(historical,".",historical_path)==HENKA_SUCCESS);
        assert(henka_scene_document_load_file(target,".",historical_path)==HENKA_SUCCESS);
        assert(henka_scene_document_get_object(target,parent_id,&observed)==HENKA_SUCCESS);
        assert(observed.transform.scale.x==-2.0f && observed.transform.scale.y==2.0f);
        henka_scene_document_destroy(target);
        henka_scene_document_destroy(historical);
        assert(remove(historical_path)==0);
        assert(remove(target_path)==0);
    }
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
}

int main(void)
{
    test_scene_document_parent_pose_admission();
    if(!test_scene_document_particle_scatter())return 1;
    if(!test_scene_document_dynamic_inventory())return 1;
    if(!test_scene_document_oriented_box())return 1;
    if(!test_scene_document_hinged_door())return 1;
    if(!test_explicit_material_value_admission())return 1;
    if(!test_native_static_mesh_document())return 1;
    if(!test_scene_document_extended_lights())return 1;
    if(!test_scene_document_spot_cutoff())return 1;
    if(!test_scene_document_precipitation())return 1;
    if(!test_scene_document_interaction_proxy())return 1;
    const char* first_path = "build/test_tmp/scene_document_slice_b.hscene";
    const char* second_path = "build/test_tmp/scene_document_slice_b_copy.hscene";
    const char* malformed_path = "build/test_tmp/scene_document_malformed.hscene";
    const char* legacy_path = "build/test_tmp/scene_document_legacy_v1.hscene";
    const char* v2_path = "build/test_tmp/scene_document_legacy_v2.hscene";
    const char* v3_path = "build/test_tmp/scene_document_legacy_v3.hscene";
    const char* v4_path = "build/test_tmp/scene_document_legacy_v4.hscene";
    const char* v5_path = "build/test_tmp/scene_document_legacy_v5.hscene";
    const char* v6_path = "build/test_tmp/scene_document_legacy_v6.hscene";
    const char* v7_path = "build/test_tmp/scene_document_legacy_v7.hscene";
    const char* v8_path = "build/test_tmp/scene_document_legacy_v8.hscene";
    const char* v9_path = "build/test_tmp/scene_document_legacy_v9.hscene";
    const char* v10_path = "build/test_tmp/scene_document_legacy_v10.hscene";
    const char* v11_path = "build/test_tmp/scene_document_legacy_v11.hscene";
    const char* v12_path = "build/test_tmp/scene_document_legacy_v12.hscene";
    const char* v13_path = "build/test_tmp/scene_document_legacy_v13.hscene";
    const char* v14_path = "build/test_tmp/scene_document_legacy_v14.hscene";
    const char* v15_path = "build/test_tmp/scene_document_legacy_v15.hscene";
    const char* v16_path = "build/test_tmp/scene_document_legacy_v16.hscene";
    const char* v17_path = "build/test_tmp/scene_document_legacy_v17.hscene";
    const char* malformed_resources_path =
        "build/test_tmp/scene_document_malformed_resources.hscene";
    const char* camera_path = "build/test_tmp/scene_document_camera.hscene";
    const unsigned char malformed_data[] = {'H', 'S', 'C', 'N', 1U};
    henka_scene_document* document = NULL;
    henka_scene_document* loaded = NULL;
    henka_scene_document* exhausted = NULL;
    henka_scene_document* camera_document = NULL;
    henka_scene_document_object object;
    henka_scene_document_object loaded_object;
    henka_scene_document_object invalid_object;
    henka_scene_document_object maximum_id_object;
    henka_scene_document_object recycled_id_object;
    henka_scene_document_behavior behavior;
    henka_scene_document_behavior loaded_behavior;
    henka_audio_listener authored_listener = henka_audio_listener_default();
    henka_audio_listener loaded_listener;
    henka_scene_environment_desc loaded_environment;
    henka_scene_render_settings loaded_render_settings;
    henka_scene_render_resources authored_render_resources;
    henka_scene_render_resources loaded_render_resources;
    henka_camera authored_camera;
    henka_camera loaded_camera;
    henka_scene_document_id first_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id added_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id duplicate_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_behavior_id behavior_id = HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID;
    char inspection[HENKA_SCENE_DOCUMENT_MAX_INSPECTION_BYTES];
    char scene_name[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    size_t index;
    size_t inspection_size = 0U;
    int result = 1;

    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_document_create(&loaded) != HENKA_SUCCESS ||
        henka_scene_document_create(&exhausted) != HENKA_SUCCESS ||
        henka_scene_document_create(&camera_document) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (!test_scene_document_exclusive_temporary())
    {
        fprintf(stderr, "scene document temporary ownership regression failed\n");
        goto cleanup;
    }
    if (!test_scene_document_sprite2d())
    {
        fprintf(stderr, "sprite2d document regression failed\n");
        goto cleanup;
    }
    if (!test_scene_document_passive_animation2d())
    {
        fprintf(stderr,"passive animation2d document regression failed\n");
        goto cleanup;
    }
    if (!test_scene_document_particle2d())
    {
        fprintf(stderr,"particle2d document regression failed\n");
        goto cleanup;
    }
    if (!test_scene_document_light2d())
    {
        fprintf(stderr,"light2d document regression failed\n");
        goto cleanup;
    }
    if (!test_scene_document_player2d())
    {
        fprintf(stderr,"player2d document regression failed\n");
        goto cleanup;
    }
    if (!test_scene_document_tilemap2d())
    {
        fprintf(stderr,"tilemap2d document regression failed\n");
        goto cleanup;
    }
    if (!test_scene_document_name_api())
    {
        fprintf(stderr, "scene document scene-name API test failed\n");
        goto cleanup;
    }
    {
        henka_scene_environment_desc weather = henka_scene_environment_default();
        bool equal = false;
        weather.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
        weather.clouds = henka_scene_cloud_default();
        weather.clouds.enabled = true;
        weather.clouds.wind = (henka_vec2){-4.0f, 6.0f};
        weather.clouds.offset = (henka_vec2){255.5f, 3.0f};
        weather.aerial_perspective_density = 0.001f;
        weather.moon_dark_fraction = 0.75f;
        if (henka_scene_document_set_environment(document, weather) != HENKA_SUCCESS ||
            henka_scene_document_save_file(document, ".", first_path) != HENKA_SUCCESS ||
            henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
            henka_scene_document_content_equal(document, loaded, &equal) != HENKA_SUCCESS ||
            !equal ||
            henka_scene_document_get_environment(loaded, &loaded_environment) != HENKA_SUCCESS ||
            !loaded_environment.clouds.enabled ||
            loaded_environment.clouds.wind.x != -4.0f ||
            loaded_environment.clouds.offset.x != 255.5f ||
            loaded_environment.aerial_perspective_density != 0.001f ||
            loaded_environment.moon_dark_fraction != 0.75f)
        {
            fprintf(stderr, "weather round trip failed\n");
            goto cleanup;
        }
        weather.moon_dark_fraction = NAN;
        if (henka_scene_document_set_environment(document, weather) != HENKA_ERROR_INVALID_ARGUMENT ||
            henka_scene_document_content_equal(document, loaded, &equal) != HENKA_SUCCESS || !equal)
            goto cleanup;
        weather.moon_dark_fraction = 0.75f;
        weather.clouds.coverage = NAN;
        if (henka_scene_document_set_environment(document, weather) != HENKA_ERROR_INVALID_ARGUMENT ||
            henka_scene_document_content_equal(document, loaded, &equal) != HENKA_SUCCESS || !equal)
        {
            fprintf(stderr, "invalid weather changed authored state\n");
            goto cleanup;
        }
        if (!test_scene_document_write_v16_or_v17_fixture(first_path, v17_path, 18U) ||
            henka_scene_document_load_file(loaded, ".", v17_path) != HENKA_SUCCESS ||
            henka_scene_document_get_environment(loaded, &loaded_environment) != HENKA_SUCCESS ||
            loaded_environment.moon_dark_fraction != 0.0f || !loaded_environment.clouds.enabled ||
            loaded_environment.aerial_perspective_density != 0.001f)
        {
            fprintf(stderr, "v18 phase default failed\n");
            goto cleanup;
        }
        if (!test_scene_document_write_v16_or_v17_fixture(first_path, v17_path, 17U) ||
            henka_scene_document_load_file(loaded, ".", v17_path) != HENKA_SUCCESS ||
            henka_scene_document_get_environment(loaded, &loaded_environment) != HENKA_SUCCESS ||
            loaded_environment.clouds.enabled || loaded_environment.clouds.coverage != 0.0f ||
            loaded_environment.aerial_perspective_density != 0.0f ||
            loaded_environment.moon_dark_fraction != 0.0f ||
            loaded_environment.mode != HENKA_SCENE_ENVIRONMENT_PROCEDURAL)
        {
            fprintf(stderr, "v17 weather defaults failed\n");
            goto cleanup;
        }
        /* Keep a valid destination and exercise checksum-valid malformed
         * input, not just rejection of a broken checksum. */
        if (henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
            !test_scene_document_patch_weather_value(first_path, 0U, 2U) ||
            henka_scene_document_load_file(loaded, ".", first_path) != HENKA_ERROR_INVALID_ARGUMENT ||
            henka_scene_document_content_equal(document, loaded, &equal) != HENKA_SUCCESS || !equal ||
            henka_scene_document_save_file(document, ".", first_path) != HENKA_SUCCESS ||
            !test_scene_document_patch_weather_value(first_path, 1U, UINT32_C(0x7FC00000)) ||
            henka_scene_document_load_file(loaded, ".", first_path) != HENKA_ERROR_INVALID_ARGUMENT ||
            henka_scene_document_content_equal(document, loaded, &equal) != HENKA_SUCCESS || !equal ||
            henka_scene_document_save_file(document, ".", first_path) != HENKA_SUCCESS ||
            !test_scene_document_patch_weather_value(first_path, 12U, UINT32_C(0x40000000)) ||
            henka_scene_document_load_file(loaded, ".", first_path) != HENKA_ERROR_INVALID_ARGUMENT ||
            henka_scene_document_content_equal(document, loaded, &equal) != HENKA_SUCCESS || !equal)
        {
            fprintf(stderr, "malformed weather load changed destination\n");
            goto cleanup;
        }
        if (henka_scene_document_clear(document) != HENKA_SUCCESS ||
            henka_scene_document_clear(loaded) != HENKA_SUCCESS)
            goto cleanup;
    }
    if (!test_scene_document_cloud_geometry())
        goto cleanup;
    test_scene_document_content_equality();
    test_scene_document_save_propagates_path_errors();
    test_scene_document_load_propagates_path_errors();
    test_scene_document_prefab_provenance_round_trip();
    test_scene_document_prefab_transform_override_round_trip();
    authored_listener.position = (henka_vec3){4.0f, 2.0f, -6.0f};
    authored_listener.forward = (henka_vec3){0.0f, -0.25f, -1.0f};
    authored_listener.up = (henka_vec3){0.0f, 1.0f, -0.1f};
    if (henka_scene_document_set_audio_listener(document, authored_listener) != HENKA_SUCCESS ||
        henka_scene_document_get_audio_listener(document, &loaded_listener) != HENKA_SUCCESS ||
        loaded_listener.position.x != authored_listener.position.x ||
        loaded_listener.forward.y != authored_listener.forward.y ||
        loaded_listener.up.z != authored_listener.up.z)
    {
        goto cleanup;
    }
    authored_render_resources = henka_scene_render_resources_default();
    authored_render_resources.local_light_active[1] = true;
    authored_render_resources.local_lights[1] = (henka_scene_light_desc){
        HENKA_SCENE_LIGHT_POINT,
        {1.0f, 2.0f, 3.0f},
        {0.0f, -1.0f, -1.0f},
        {0.8f, 0.7f, 0.6f},
        12.0f,
        10.0f,
        0.0f,
        0.0f,
        true, {0}};
    authored_render_resources.reflection_probe_active[3] = true;
    authored_render_resources.reflection_probes[3] = (henka_scene_reflection_probe_desc){
        {-2.0f, 1.0f, 4.0f},
        {3.0f, 4.0f, 5.0f},
        0.65f,
        true,
        true};
    if (henka_scene_document_set_render_resources(
            document, authored_render_resources) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    loaded_listener.forward = (henka_vec3){0.0f, 0.0f, 0.0f};
    if (henka_scene_document_set_audio_listener(document, loaded_listener) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_scene_document_get_audio_listener(document, &loaded_listener) != HENKA_SUCCESS ||
        loaded_listener.position.x != authored_listener.position.x ||
        loaded_listener.forward.y != authored_listener.forward.y ||
        loaded_listener.up.z != authored_listener.up.z)
    {
        goto cleanup;
    }
    for (index = 0U; index < 256U; ++index)
    {
        int written;
        object = henka_scene_document_object_default();
        written = snprintf(object.name, sizeof(object.name), "object_%zu", index);
        if (written <= 0 || (size_t)written >= sizeof(object.name))
        {
            goto cleanup;
        }
        object.transform.position.x = (float)index;
        object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
        object.source.primitive = index % 2U == 0U
            ? HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX
            : HENKA_SCENE_DOCUMENT_PRIMITIVE_SPHERE;
        object.source.primitive_dimensions = (henka_vec3){1.0f, 2.0f, 3.0f};
        object.interaction.enabled = index % 3U == 0U;
        object.interaction.max_distance = 12.0f;
        (void)snprintf(object.interaction.prompt, sizeof(object.interaction.prompt), "Use object %zu", index);
        if (index == 0U)
        {
            object.audio.enabled = true;
            object.audio.looping = true;
            object.audio.spatial = true;
            object.audio.bus = HENKA_AUDIO_BUS_AMBIENCE;
            object.audio.gain = 0.75f;
            object.audio.pitch = 1.25f;
            object.audio.min_distance = 2.0f;
            object.audio.max_distance = 40.0f;
            (void)snprintf(
                object.audio.clip_path,
                sizeof(object.audio.clip_path),
                "audio/scene_wind.wav");
            object.character_controller.enabled = true;
            object.character_controller.radius = 0.45f;
            object.character_controller.half_height = 0.5f;
            object.character_controller.max_speed = 2.0f;
            object.character_controller.jump_speed = 4.0f;
            object.character_controller.acceleration = 3.0f;
            object.character_controller.deceleration = 5.0f;
            object.character_controller.air_control = 0.75f;
            object.character_controller.slope_limit_degrees = 42.0f;
            object.renderer.material_override = true;
            object.renderer.material_type = HENKA_MATERIAL_TYPE_UNLIT;
            object.renderer.base_color_uv_set = 1;
            object.renderer.normal_uv_set = 1;
            object.renderer.metallic_roughness_uv_set = 1;
            object.renderer.occlusion_uv_set = 1;
            object.renderer.emissive_uv_set = 1;
            object.renderer.transmission_uv_set = 1;
            object.renderer.thickness_uv_set = 1;
            object.renderer.specular_factor = 0.72f;
            object.renderer.specular_color = (henka_vec3){0.21f, 0.32f, 0.43f};
            object.renderer.ior = 1.31f;
            object.renderer.transmission = 0.24f;
            object.renderer.thickness = 0.73f;
            object.renderer.attenuation_distance = 12.5f;
            object.renderer.attenuation_color = (henka_vec3){0.41f, 0.52f, 0.63f};
            object.renderer.subsurface = 0.17f;
            object.renderer.subsurface_color = (henka_vec3){0.64f, 0.35f, 0.26f};
            object.renderer.normal_scale = 0.83f;
            object.renderer.occlusion_strength = 0.74f;
            object.renderer.clearcoat = 0.36f;
            object.renderer.clearcoat_roughness = 0.29f;
            object.renderer.alpha_cutoff = 0.41f;
            object.renderer.alpha_mode = HENKA_MATERIAL_ALPHA_BLENDED;
            object.renderer.use_texture = true;
            object.renderer.use_lighting = false;
            object.renderer.depth_test = false;
            object.renderer.double_sided = true;
            object.renderer.cast_shadows = false;
            object.renderer.receive_shadows = false;
            object.renderer.sheen_color = (henka_vec3){0.18f, 0.27f, 0.39f};
            object.renderer.sheen_roughness = 0.48f;
        }
        if (henka_scene_document_add_object(document, &object, &added_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        if (index == 0U)
        {
            const henka_scene_document_id original_id = added_id;
            first_id = added_id;
            if (henka_scene_document_duplicate_object(document, original_id, &duplicate_id) != HENKA_SUCCESS ||
                duplicate_id == original_id)
            {
                goto cleanup;
            }
        }
    }
    behavior = henka_scene_document_behavior_default();
    behavior.language = HENKA_SCRIPT_LANGUAGE_LUA;
    (void)snprintf(behavior.asset_path, sizeof(behavior.asset_path), "scripts/rotate.lua");
    if (henka_scene_document_add_behavior(document, first_id, &behavior, &behavior_id) != HENKA_SUCCESS ||
        behavior_id == HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID ||
        henka_scene_document_get_behavior_count(document, first_id) != 1U ||
        henka_scene_document_get_behavior_at(
            document,
            first_id,
            0U,
            &loaded_behavior) != HENKA_SUCCESS ||
        loaded_behavior.id != behavior_id ||
        henka_scene_document_get_behavior_at(
            document,
            first_id,
            1U,
            &loaded_behavior) == HENKA_SUCCESS ||
        henka_scene_document_add_behavior(
            document,
            first_id,
            &(henka_scene_document_behavior){
                HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID,
                true,
                HENKA_SCRIPT_LANGUAGE_HENKASCRIPT,
                "scripts/rotate.lua"},
            &behavior_id) == HENKA_SUCCESS ||
        henka_scene_document_get_object_count(document) != 257U ||
        henka_scene_document_validate(document) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene document test failed during behavior validation\n");
        goto cleanup;
    }
    if (henka_scene_document_save_file(document, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_save_file(document, ".", second_path) != HENKA_SUCCESS ||
        !test_scene_document_write_v3_to_v8_fixture(v3_path, 3U))
    {
        fprintf(stderr, "scene document test failed writing deterministic fixtures\n");
        goto cleanup;
    }
    if (!test_scene_document_files_equal(first_path, second_path) ||
        !test_scene_document_patch_u32(second_path, 4L, UINT32_C(4)))
    {
        fprintf(stderr, "scene document test failed comparing or patching deterministic files\n");
        goto cleanup;
    }
    if (henka_scene_document_format_inspection(
            document, inspection, sizeof(inspection), &inspection_size) != HENKA_SUCCESS ||
        inspection_size == 0U ||
        strstr(inspection, "HSCN version=28 name=Untitled Scene objects=257") == NULL)
    {
        fprintf(stderr, "scene document test failed inspecting saved document metadata\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v16_or_v17_fixture(first_path, v16_path, 16U))
    {
        fprintf(stderr, "scene document test failed creating v16 compatibility fixture\n");
        goto cleanup;
    }
    if (henka_scene_document_load_file(loaded, ".", v16_path) != HENKA_SUCCESS ||
        henka_scene_document_get_name(loaded, scene_name, sizeof(scene_name)) != HENKA_SUCCESS ||
        strcmp(scene_name, HENKA_SCENE_DOCUMENT_DEFAULT_NAME) != 0)
    {
        fprintf(stderr, "scene document test failed migrating v16 scene name\n");
        goto cleanup;
    }
    if (henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_get_render_resources(loaded, &loaded_render_resources) != HENKA_SUCCESS ||
        !loaded_render_resources.local_light_active[1] ||
        loaded_render_resources.local_lights[1].position.x != 1.0f ||
        loaded_render_resources.local_lights[1].direction.y != -1.0f / sqrtf(2.0f) ||
        !loaded_render_resources.reflection_probe_active[3] ||
        loaded_render_resources.reflection_probes[3].influence != 0.65f)
    {
        fprintf(stderr, "scene document test failed loading current render resources\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v13_fixture(first_path, v13_path))
    {
        fprintf(stderr, "scene document test failed creating the v13 compatibility fixture\n");
        goto cleanup;
    }
    if (henka_scene_document_load_file(loaded, ".", v13_path) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene document test failed loading the v13 compatibility fixture\n");
        goto cleanup;
    }
    if (henka_scene_document_get_object_count(loaded) != 257U ||
        henka_scene_document_get_render_resources(loaded, &loaded_render_resources) != HENKA_SUCCESS ||
        !loaded_render_resources.local_light_active[1] ||
        !loaded_render_resources.reflection_probe_active[3])
    {
        fprintf(stderr, "scene document test failed checking v13 compatibility data\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v12_fixture(first_path, v12_path) ||
        henka_scene_document_load_file(loaded, ".", v12_path) != HENKA_SUCCESS ||
        henka_scene_document_get_render_resources(loaded, &loaded_render_resources) != HENKA_SUCCESS ||
        !loaded_render_resources.local_light_active[1] ||
        !loaded_render_resources.reflection_probe_active[3])
    {
        fprintf(stderr, "scene document test failed during v12 resource compatibility load\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v11_fixture(first_path, v11_path) ||
        henka_scene_document_load_file(loaded, ".", v11_path) != HENKA_SUCCESS ||
        henka_scene_document_get_render_resources(loaded, &loaded_render_resources) != HENKA_SUCCESS ||
        loaded_render_resources.local_light_active[0] ||
        loaded_render_resources.local_light_active[1] ||
        loaded_render_resources.reflection_probe_active[3])
    {
        fprintf(stderr, "scene document test failed during v11 resource compatibility load\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v14_fixture(first_path, v14_path) ||
        henka_scene_document_load_file(loaded, ".", v14_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded, first_id, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.source.prefab_instance_root_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        loaded_object.source.prefab_source_id != HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        loaded_object.source.prefab_source_revision != 0U)
    {
        fprintf(stderr, "scene document test failed during v14 prefab migration\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v15_fixture(
            "build/test_tmp/scene_document_prefab_provenance.hscene",
            v15_path) ||
        henka_scene_document_load_file(loaded, ".", v15_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object_at(loaded, 1U, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.source.prefab_instance_root_id != loaded_object.parent_id ||
        loaded_object.source.prefab_source_id != UINT64_C(42) ||
        loaded_object.source.prefab_source_revision != UINT64_C(9) ||
        loaded_object.source.prefab_local_transform_override ||
        loaded_object.source.prefab_local_transform.position.x != 0.0f ||
        loaded_object.source.prefab_local_transform.scale.x != 1.0f)
    {
        fprintf(stderr, "scene document test failed during v15 prefab compatibility load\n");
        goto cleanup;
    }
    if (henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_save_file(document, ".", malformed_resources_path) != HENKA_SUCCESS ||
        !test_scene_document_patch_render_resource_u32(
            malformed_resources_path,
            28U,
            0U) ||
        henka_scene_document_load_file(loaded, ".", malformed_resources_path) == HENKA_SUCCESS ||
        henka_scene_document_get_render_resources(loaded, &loaded_render_resources) != HENKA_SUCCESS ||
        !loaded_render_resources.local_light_active[1] ||
        loaded_render_resources.local_lights[1].range != 10.0f)
    {
        fprintf(stderr, "scene document test failed during malformed resource retention\n");
        goto cleanup;
    }
    {
        const float tiny_direction = -5.0e-7f;
        uint32_t tiny_bits;
        memcpy(&tiny_bits, &tiny_direction, sizeof(tiny_bits));
        /* The saved light must meet the same magnitude rule as authoring.
         * A rejected load cannot replace the previously loaded document. */
        if (henka_scene_document_save_file(document, ".", malformed_resources_path) != HENKA_SUCCESS ||
            !test_scene_document_patch_render_resource_u32(malformed_resources_path, 22U, tiny_bits) ||
            !test_scene_document_patch_render_resource_u32(malformed_resources_path, 23U, 0U) ||
            henka_scene_document_load_file(loaded, ".", malformed_resources_path) == HENKA_SUCCESS ||
            henka_scene_document_get_render_resources(loaded, &loaded_render_resources) != HENKA_SUCCESS ||
            loaded_render_resources.local_lights[1].direction.y != -1.0f / sqrtf(2.0f))
        {
            fprintf(stderr, "scene document test failed during tiny light direction retention\n");
            goto cleanup;
        }
    }
    if (!test_scene_document_write_v10_fixture(first_path, v10_path) ||
        henka_scene_document_load_file(loaded, ".", v10_path) != HENKA_SUCCESS ||
        henka_scene_document_get_render_settings(
            loaded,
            &loaded_render_settings) != HENKA_SUCCESS ||
        loaded_render_settings.light_intensity != 3.0f ||
        loaded_render_settings.fog.enabled)
    {
        fprintf(stderr, "scene document test failed during v10 compatibility load\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v9_fixture(first_path, v9_path) ||
        henka_scene_document_load_file(loaded, ".", v9_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object_count(loaded) != 257U ||
        henka_scene_document_get_environment(loaded, &loaded_environment) != HENKA_SUCCESS ||
        loaded_environment.mode != HENKA_SCENE_ENVIRONMENT_GRADIENT ||
        loaded_environment.intensity != 1.5f ||
        loaded_environment.hdr_texture != NULL)
    {
        fprintf(stderr, "scene document test failed during v9 compatibility load\n");
        goto cleanup;
    }
    if (henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
        !test_scene_document_patch_v10_environment_mode(second_path, 99U) ||
        henka_scene_document_load_file(loaded, ".", second_path) == HENKA_SUCCESS ||
        henka_scene_document_get_object_count(loaded) != 257U ||
        henka_scene_document_get_environment(loaded, &loaded_environment) != HENKA_SUCCESS ||
        loaded_environment.mode != HENKA_SCENE_ENVIRONMENT_GRADIENT ||
        loaded_environment.intensity != 1.5f)
    {
        fprintf(stderr, "scene document test failed during malformed v10 environment retention\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v3_to_v8_fixture(v5_path, 5U) ||
        henka_scene_document_load_file(loaded, ".", v5_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object_at(loaded, 0U, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        henka_scene_document_save_file(document, ".", first_path) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene document test failed during v5 compatibility load\n");
        goto cleanup;
    }
    if (henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object_count(loaded) != 257U ||
        henka_scene_document_get_object(loaded, first_id, &loaded_object) != HENKA_SUCCESS ||
        strcmp(loaded_object.name, "object_0") != 0 ||
        loaded_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE ||
        !loaded_object.audio.enabled ||
        !loaded_object.audio.looping ||
        !loaded_object.audio.spatial ||
        loaded_object.audio.bus != HENKA_AUDIO_BUS_AMBIENCE ||
        loaded_object.audio.gain != 0.75f ||
        loaded_object.audio.pitch != 1.25f ||
        loaded_object.audio.min_distance != 2.0f ||
        loaded_object.audio.max_distance != 40.0f ||
        strcmp(loaded_object.audio.clip_path, "audio/scene_wind.wav") != 0 ||
        !loaded_object.character_controller.enabled ||
        loaded_object.character_controller.radius != 0.45f ||
        loaded_object.character_controller.half_height != 0.5f ||
        loaded_object.character_controller.max_speed != 2.0f ||
        loaded_object.character_controller.jump_speed != 4.0f ||
        loaded_object.character_controller.acceleration != 3.0f ||
        loaded_object.character_controller.deceleration != 5.0f ||
        loaded_object.character_controller.air_control != 0.75f ||
        loaded_object.character_controller.slope_limit_degrees != 42.0f ||
        loaded_object.renderer.material_type != HENKA_MATERIAL_TYPE_UNLIT ||
        loaded_object.renderer.base_color_uv_set != 1 ||
        loaded_object.renderer.normal_uv_set != 1 ||
        loaded_object.renderer.metallic_roughness_uv_set != 1 ||
        loaded_object.renderer.occlusion_uv_set != 1 ||
        loaded_object.renderer.emissive_uv_set != 1 ||
        loaded_object.renderer.transmission_uv_set != 1 ||
        loaded_object.renderer.thickness_uv_set != 1 ||
        loaded_object.renderer.specular_factor != 0.72f ||
        loaded_object.renderer.specular_color.x != 0.21f ||
        loaded_object.renderer.specular_color.y != 0.32f ||
        loaded_object.renderer.specular_color.z != 0.43f ||
        loaded_object.renderer.ior != 1.31f ||
        loaded_object.renderer.transmission != 0.24f ||
        loaded_object.renderer.thickness != 0.73f ||
        loaded_object.renderer.attenuation_distance != 12.5f ||
        loaded_object.renderer.attenuation_color.x != 0.41f ||
        loaded_object.renderer.attenuation_color.y != 0.52f ||
        loaded_object.renderer.attenuation_color.z != 0.63f ||
        loaded_object.renderer.subsurface != 0.17f ||
        loaded_object.renderer.subsurface_color.x != 0.64f ||
        loaded_object.renderer.subsurface_color.y != 0.35f ||
        loaded_object.renderer.subsurface_color.z != 0.26f ||
        loaded_object.renderer.normal_scale != 0.83f ||
        loaded_object.renderer.occlusion_strength != 0.74f ||
        loaded_object.renderer.clearcoat != 0.36f ||
        loaded_object.renderer.clearcoat_roughness != 0.29f ||
        loaded_object.renderer.alpha_cutoff != 0.41f ||
        loaded_object.renderer.alpha_mode != HENKA_MATERIAL_ALPHA_BLENDED ||
        !loaded_object.renderer.use_texture ||
        loaded_object.renderer.use_lighting ||
        loaded_object.renderer.depth_test ||
        !loaded_object.renderer.double_sided ||
        loaded_object.renderer.cast_shadows ||
        loaded_object.renderer.receive_shadows ||
        loaded_object.renderer.sheen_color.x != 0.18f ||
        loaded_object.renderer.sheen_color.y != 0.27f ||
        loaded_object.renderer.sheen_color.z != 0.39f ||
        loaded_object.renderer.sheen_roughness != 0.48f ||
        henka_scene_document_get_audio_listener(loaded, &loaded_listener) != HENKA_SUCCESS ||
        loaded_listener.position.x != authored_listener.position.x ||
        loaded_listener.position.y != authored_listener.position.y ||
        loaded_listener.position.z != authored_listener.position.z ||
        loaded_listener.forward.y != authored_listener.forward.y ||
        loaded_listener.up.z != authored_listener.up.z ||
        henka_scene_document_get_behavior_count(loaded, first_id) != 1U ||
        henka_scene_document_get_behavior(
            loaded,
            first_id,
            behavior_id,
            &loaded_behavior) != HENKA_SUCCESS ||
        loaded_behavior.language != HENKA_SCRIPT_LANGUAGE_LUA ||
        strcmp(loaded_behavior.asset_path, "scripts/rotate.lua") != 0)
    {
        fprintf(stderr, "scene document test failed during round-trip load\n");
        goto cleanup;
    }
    invalid_object = loaded_object;
    invalid_object.character_controller.radius = 0.0f;
    invalid_object.physics.enabled = true;
    if (henka_scene_document_set_object(loaded, &invalid_object) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_scene_document_get_object(loaded, first_id, &invalid_object) != HENKA_SUCCESS ||
        !invalid_object.character_controller.enabled ||
        invalid_object.character_controller.radius != 0.45f ||
        invalid_object.physics.enabled)
    {
        fprintf(stderr, "scene document test failed during invalid controller transaction\n");
        goto cleanup;
    }
    if (henka_scene_document_get_object(loaded, duplicate_id, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        fprintf(stderr, "scene document test failed during root hierarchy migration\n");
        goto cleanup;
    }
    loaded_object.parent_id = first_id;
    if (henka_scene_document_set_object(loaded, &loaded_object) != HENKA_SUCCESS ||
        henka_scene_document_validate(loaded) != HENKA_SUCCESS ||
        henka_scene_document_save_file(loaded, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded, duplicate_id, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.parent_id != first_id)
    {
        fprintf(stderr, "scene document test failed during parent hierarchy round-trip\n");
        goto cleanup;
    }
    if (!test_scene_document_patch_u64_and_checksum(first_path, 48L, duplicate_id) ||
        henka_scene_document_load_file(loaded, ".", first_path) == HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded, duplicate_id, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.parent_id != first_id ||
        henka_scene_document_save_file(loaded, ".", first_path) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene document test failed during malformed hierarchy retention\n");
        goto cleanup;
    }
    loaded_object.parent_id = UINT64_C(999999999);
    if (henka_scene_document_set_object(loaded, &loaded_object) == HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded, duplicate_id, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.parent_id != first_id ||
        henka_scene_document_get_object(loaded, first_id, &object) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene document test failed during invalid parent rejection\n");
        goto cleanup;
    }
    object.parent_id = duplicate_id;
    if (henka_scene_document_set_object(loaded, &object) == HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded, first_id, &object) != HENKA_SUCCESS ||
        object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        henka_scene_document_remove_object(loaded, first_id) == HENKA_SUCCESS)
    {
        fprintf(stderr, "scene document test failed during hierarchy cycle/removal checks\n");
        goto cleanup;
    }
    loaded_behavior.enabled = false;
    if (henka_scene_document_set_behavior(loaded, first_id, &loaded_behavior) != HENKA_SUCCESS ||
        henka_scene_document_get_behavior(loaded, first_id, behavior_id, &loaded_behavior) != HENKA_SUCCESS ||
        loaded_behavior.enabled ||
        henka_scene_document_remove_behavior(loaded, first_id, behavior_id) != HENKA_SUCCESS ||
        henka_scene_document_get_behavior_count(loaded, first_id) != 0U)
    {
        fprintf(stderr, "scene document test failed during behavior mutation\n");
        goto cleanup;
    }
    if (!test_scene_document_write_legacy_fixture(legacy_path) ||
        henka_scene_document_load_file(loaded, ".", legacy_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object_count(loaded) != 1U ||
        henka_scene_document_get_object_at(loaded, 0U, &loaded_object) != HENKA_SUCCESS ||
        strcmp(loaded_object.name, "legacy") != 0 ||
        henka_scene_document_get_audio_listener(loaded, &loaded_listener) != HENKA_SUCCESS ||
        loaded_listener.position.x != 0.0f ||
        loaded_listener.forward.z != -1.0f ||
        loaded_listener.up.y != 1.0f ||
        henka_scene_document_get_behavior_count(loaded, loaded_object.id) != 0U ||
        henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object_count(loaded) != 257U)
    {
        fprintf(stderr, "scene document test failed during v1 migration\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v3_to_v8_fixture(v4_path, 4U) ||
        henka_scene_document_load_file(loaded, ".", v4_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded, first_id, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.audio.streaming)
    {
        fprintf(stderr, "scene document test failed during v4 migration\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v3_to_v8_fixture(v6_path, 6U) ||
        henka_scene_document_load_file(loaded, ".", v6_path) != HENKA_SUCCESS ||
        henka_scene_document_has_camera(loaded) ||
        henka_scene_document_get_camera(loaded, &(henka_camera){0}) == HENKA_SUCCESS)
    {
        fprintf(stderr, "scene document test failed during v6 compatibility load\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v3_to_v8_fixture(v7_path, 7U) ||
        henka_scene_document_load_file(loaded, ".", v7_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object_at(loaded, 0U, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.character_controller.enabled ||
        henka_scene_document_has_camera(loaded))
    {
        fprintf(stderr, "scene document test failed during v7 compatibility load\n");
        goto cleanup;
    }
    {
        const henka_scene_document_object default_object =
            henka_scene_document_object_default();
        henka_result v8_result;
        henka_result v8_object_result;
        bool v8_fixture_result = test_scene_document_write_v3_to_v8_fixture(v8_path, 8U);
        loaded_object = default_object;
        v8_result = v8_fixture_result
            ? henka_scene_document_load_file(loaded, ".", v8_path)
            : HENKA_ERROR_INVALID_ARGUMENT;
        v8_object_result = v8_result == HENKA_SUCCESS
            ? henka_scene_document_get_object_at(loaded, 0U, &loaded_object)
            : HENKA_ERROR_INVALID_ARGUMENT;
        if (!v8_fixture_result || v8_result != HENKA_SUCCESS ||
            v8_object_result != HENKA_SUCCESS ||
            loaded_object.character_controller.enabled ||
            loaded_object.character_controller.radius != default_object.character_controller.radius ||
            loaded_object.renderer.material_type != HENKA_MATERIAL_TYPE_LIT ||
            loaded_object.renderer.specular_factor != 1.0f ||
            !loaded_object.renderer.use_lighting)
        {
            fprintf(stderr, "scene document test failed during v8 compatibility load\n");
            goto cleanup;
        }
    }
    authored_camera = henka_camera_create_perspective(
        55.0f * HENKA_DEG_TO_RAD,
        16.0f / 9.0f,
        0.2f,
        800.0f);
    authored_camera.position = (henka_vec3){2.0f, 3.0f, 9.0f};
    authored_camera.yaw_radians = -0.4f;
    authored_camera.pitch_radians = 0.2f;
    authored_camera.roll_radians = 0.05f;
    if (henka_scene_document_set_camera(camera_document, &authored_camera) != HENKA_SUCCESS ||
        henka_scene_document_save_file(camera_document, ".", camera_path) != HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded, ".", camera_path) != HENKA_SUCCESS ||
        !henka_scene_document_has_camera(loaded) ||
        henka_scene_document_get_camera(loaded, &loaded_camera) != HENKA_SUCCESS ||
        loaded_camera.position.x != authored_camera.position.x ||
        loaded_camera.yaw_radians != authored_camera.yaw_radians ||
        loaded_camera.projection_mode != authored_camera.projection_mode ||
        !test_scene_document_patch_u32_and_checksum(camera_path, 76L, 2U) ||
        henka_scene_document_load_file(loaded, ".", camera_path) == HENKA_SUCCESS ||
        henka_scene_document_get_camera(loaded, &loaded_camera) != HENKA_SUCCESS ||
        loaded_camera.position.x != authored_camera.position.x)
    {
        fprintf(stderr, "scene document test failed during camera validation/retention\n");
        goto cleanup;
    }
    if (henka_scene_document_load_file(loaded, ".", v3_path) != HENKA_SUCCESS ||
        henka_scene_document_get_audio_listener(loaded, &loaded_listener) != HENKA_SUCCESS ||
        loaded_listener.position.x != 0.0f ||
        loaded_listener.forward.z != -1.0f ||
        loaded_listener.up.y != 1.0f)
    {
        fprintf(stderr, "scene document test failed during v3 migration\n");
        goto cleanup;
    }
    if (!test_scene_document_write_v2_fixture(v2_path) ||
        henka_scene_document_load_file(loaded, ".", v2_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object_count(loaded) != 1U ||
        henka_scene_document_get_object_at(loaded, 0U, &loaded_object) != HENKA_SUCCESS ||
        strcmp(loaded_object.name, "v2") != 0 ||
        loaded_object.audio.enabled ||
        loaded_object.audio.clip_path[0] != '\0' ||
        henka_scene_document_get_audio_listener(loaded, &loaded_listener) != HENKA_SUCCESS ||
        loaded_listener.position.x != 0.0f ||
        loaded_listener.forward.z != -1.0f ||
        loaded_listener.up.y != 1.0f ||
        henka_scene_document_get_behavior_count(loaded, loaded_object.id) != 0U)
    {
        fprintf(stderr, "scene document test failed during v2 migration\n");
        goto cleanup;
    }
    if (henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_save_file(document, ".", "../escape.hscene") != HENKA_ERROR_INVALID_ARGUMENT ||
        !test_scene_document_write_bytes(malformed_path, malformed_data, sizeof(malformed_data)) ||
        henka_scene_document_load_file(loaded, ".", malformed_path) == HENKA_SUCCESS ||
        henka_scene_document_get_object_count(loaded) != 257U)
    {
        fprintf(stderr, "scene document test failed during confinement/malformed retention\n");
        goto cleanup;
    }
    if (!test_scene_document_patch_u32(first_path, 36L, UINT32_C(1)) ||
        henka_scene_document_load_file(loaded, ".", first_path) == HENKA_SUCCESS ||
        henka_scene_document_get_object_count(loaded) != 257U ||
        !test_scene_document_patch_u32(second_path, 48L, UINT32_C(0x80000000)) ||
        henka_scene_document_load_file(loaded, ".", second_path) == HENKA_SUCCESS ||
        henka_scene_document_get_object_count(loaded) != 257U)
    {
        fprintf(stderr, "scene document test failed during corrupted-header retention\n");
        goto cleanup;
    }
    maximum_id_object = henka_scene_document_object_default();
    maximum_id_object.id = UINT64_MAX;
    recycled_id_object = henka_scene_document_object_default();
    recycled_id_object.id = UINT64_C(10000);
    if (henka_scene_document_add_object(exhausted, &maximum_id_object, &first_id) != HENKA_SUCCESS ||
        henka_scene_document_add_object(exhausted, &object, &duplicate_id) != HENKA_ERROR_LIMIT ||
        henka_scene_document_add_object(exhausted, &recycled_id_object, &duplicate_id) != HENKA_ERROR_LIMIT ||
        henka_scene_document_validate(exhausted) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene document test failed during ID exhaustion checks\n");
        goto cleanup;
    }
    if (henka_scene_document_get_object_at(document, 0U, &object) != HENKA_SUCCESS)
    {
        fprintf(stderr, "scene document test failed preparing streamed audio object\n");
        goto cleanup;
    }
    object.audio.streaming = true;
    if (henka_scene_document_set_object(document, &object) != HENKA_SUCCESS ||
        henka_scene_document_save_file(document, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded, ".", first_path) != HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded, object.id, &loaded_object) != HENKA_SUCCESS ||
        !loaded_object.audio.streaming ||
        henka_scene_document_format_inspection(
            loaded, inspection, sizeof(inspection), &inspection_size) != HENKA_SUCCESS ||
        strstr(inspection, "HSCN version=28 name=Untitled Scene") == NULL)
    {
        fprintf(stderr, "scene document test failed during streamed audio v7 round-trip\n");
        goto cleanup;
    }
    if (!test_scene_document_patch_u32(first_path, 4L, UINT32_C(4)) ||
        henka_scene_document_load_file(loaded, ".", first_path) == HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded, object.id, &loaded_object) != HENKA_SUCCESS ||
        !loaded_object.audio.streaming)
    {
        fprintf(stderr, "scene document test failed rejecting streamed v4 interpretation\n");
        goto cleanup;
    }
    result = 0;

cleanup:
    remove(camera_path);
    remove(v16_path);
    remove(v17_path);
    remove(v11_path);
    remove(malformed_resources_path);
    henka_scene_document_destroy(exhausted);
    henka_scene_document_destroy(camera_document);
    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(document);
    return result;
}

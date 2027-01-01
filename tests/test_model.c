#include "test_suite.h"

#include <stdint.h>
#include <stdlib.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL_opengl.h>

#include <henka/authoring_mesh.h>
#include <henka/authoring_modeling.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/mesh.h>
#include <henka/model.h>

#include "../engine/src/core/checked.h"
#include "../engine/src/henka_internal.h"
#include "../engine/src/assets/model_obj_internal.h"
#include "../engine/src/assets/model_gltf_internal.h"

static void henka_test_write_u32(unsigned char* destination, uint32_t value)
{
    destination[0] = (unsigned char)(value & 0xffU);
    destination[1] = (unsigned char)((value >> 8U) & 0xffU);
    destination[2] = (unsigned char)((value >> 16U) & 0xffU);
    destination[3] = (unsigned char)((value >> 24U) & 0xffU);
}

static uint32_t henka_test_read_u32_le(const unsigned char* source)
{
    return (uint32_t)source[0] |
        ((uint32_t)source[1] << 8U) |
        ((uint32_t)source[2] << 16U) |
        ((uint32_t)source[3] << 24U);
}

static bool henka_test_read_bmp_pixel_rgb(
    const char* path,
    uint32_t x,
    uint32_t y,
    unsigned char out_rgb[3])
{
    FILE* file = NULL;
    unsigned char header[54];
    unsigned char bgr[3];
    uint32_t width;
    int32_t signed_height;
    uint32_t height;
    size_t row_stride=0U,row_bytes=0U,column_offset=0U,row_offset=0U;
    size_t pixel_offset=0U;
    bool success = false;

    if (path == NULL || out_rgb == NULL)
    {
        return false;
    }
#if defined(_WIN32)
    if (fopen_s(&file, path, "rb") != 0)
    {
        file = NULL;
    }
#else
    file = fopen(path, "rb");
#endif
    if (file == NULL)
    {
        return false;
    }
    if (fread(header, 1U, sizeof(header), file) != sizeof(header) ||
        header[0] != 'B' || header[1] != 'M' ||
        henka_test_read_u32_le(&header[10]) != sizeof(header) ||
        henka_test_read_u32_le(&header[28]) != 24U)
    {
        goto cleanup;
    }
    width = henka_test_read_u32_le(&header[18]);
    signed_height = (int32_t)henka_test_read_u32_le(&header[22]);
    if (signed_height >= 0 || signed_height == INT32_MIN || width == 0U)
    {
        goto cleanup;
    }
    height = (uint32_t)(-signed_height);
    if (x >= width || y >= height ||
        !henka_checked_size_multiply((size_t)width,3U,&row_bytes) ||
        !henka_checked_size_add(row_bytes,3U,&row_stride))
    {
        goto cleanup;
    }
    row_stride &= ~(size_t)3U;
    if (!henka_checked_size_multiply((size_t)y,row_stride,&row_offset) ||
        !henka_checked_size_multiply((size_t)x,3U,&column_offset) ||
        !henka_checked_size_add(sizeof(header),row_offset,&pixel_offset) ||
        !henka_checked_size_add(pixel_offset,column_offset,&pixel_offset))
    {
        goto cleanup;
    }
    if (pixel_offset > LONG_MAX || fseek(file, (long)pixel_offset, SEEK_SET) != 0 ||
        fread(bgr, 1U, sizeof(bgr), file) != sizeof(bgr))
    {
        goto cleanup;
    }
    out_rgb[0] = bgr[2];
    out_rgb[1] = bgr[1];
    out_rgb[2] = bgr[0];
    success = true;

cleanup:
    (void)fclose(file);
    return success;
}

static bool henka_test_write_f32_le(
    unsigned char* destination,
    size_t capacity,
    size_t* offset,
    float value)
{
    unsigned char host_bytes[sizeof(float)];
    uint16_t endian_marker = 1U;

    if (destination == NULL || offset == NULL || sizeof(float) != 4U ||
        *offset > capacity || capacity - *offset < sizeof(float)) return false;
    memcpy(host_bytes, &value, sizeof(host_bytes));
    if (*(const unsigned char*)&endian_marker == 1U)
    {
        memcpy(destination + *offset, host_bytes, sizeof(host_bytes));
    }
    else
    {
        size_t index;
        for (index = 0U; index < sizeof(host_bytes); ++index)
            destination[*offset + index] = host_bytes[sizeof(host_bytes) - index - 1U];
    }
    *offset += sizeof(host_bytes);
    return true;
}

static bool henka_test_write_file(const char* path, const void* data, size_t size)
{
    FILE* file = NULL;
    bool success;

    if (path == NULL || (data == NULL && size > 0U)) return false;
#if defined(_WIN32)
    if (fopen_s(&file, path, "wb") != 0) file = NULL;
#else
    file = fopen(path, "wb");
#endif
    if (file == NULL) return false;
    success = fwrite(data, 1U, size, file) == size;
    if (fclose(file) != 0) success = false;
    return success;
}

static bool henka_test_append_text(
    char* destination,
    size_t capacity,
    size_t* offset,
    const char* text)
{
    size_t length;

    if (destination == NULL || offset == NULL || text == NULL || *offset > capacity) return false;
    length = strlen(text);
    if (length >= capacity - *offset) return false;
    memcpy(destination + *offset, text, length);
    *offset += length;
    destination[*offset] = '\0';
    return true;
}

static bool henka_test_build_gltf_with_buffer_count(
    char* destination,
    size_t capacity,
    size_t buffer_count,
    size_t* out_size)
{
    static const char* position_data_uri =
        "data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA";
    static const char* empty_data_uri = "data:application/octet-stream;base64,";
    size_t offset = 0U;
    size_t index;
    char suffix[256];
    int suffix_written;

    if (destination == NULL || out_size == NULL || buffer_count == 0U) return false;
    destination[0] = '\0';
    if (!henka_test_append_text(destination, capacity, &offset,
        "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[")) return false;
    for (index = 0U; index < buffer_count; ++index)
    {
        char buffer_entry[192];
        int written = snprintf(
            buffer_entry,
            sizeof(buffer_entry),
            "%s{\"uri\":\"%s\",\"byteLength\":%u}",
            index == 0U ? "" : ",",
            index == buffer_count - 1U ? position_data_uri : empty_data_uri,
            index == buffer_count - 1U ? 36U : 0U);
        if (written < 0 || (size_t)written >= sizeof(buffer_entry) ||
            !henka_test_append_text(destination, capacity, &offset, buffer_entry)) return false;
    }
    suffix_written = snprintf(suffix, sizeof(suffix),
        "],\"bufferViews\":[{\"buffer\":%zu,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}",
        buffer_count - 1U);
    if (suffix_written < 0 || (size_t)suffix_written >= sizeof(suffix) ||
        !henka_test_append_text(destination, capacity, &offset, suffix)) return false;
    *out_size = offset;
    return true;
}

static bool henka_test_build_gltf_with_view_accessor_counts(
    char* destination,
    size_t capacity,
    size_t view_count,
    size_t accessor_count,
    size_t* out_size)
{
    static const char* position_data_uri =
        "data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA";
    size_t offset = 0U;
    size_t index;
    char suffix[128];
    int suffix_written;

    if (destination == NULL || out_size == NULL || view_count == 0U || accessor_count == 0U) return false;
    destination[0] = '\0';
    if (!henka_test_append_text(
        destination,
        capacity,
        &offset,
        "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"uri\":\"")) return false;
    if (!henka_test_append_text(destination, capacity, &offset, position_data_uri) ||
        !henka_test_append_text(destination, capacity, &offset,
            "\",\"byteLength\":36}],\"bufferViews\":[")) return false;
    for (index = 0U; index < view_count; ++index)
    {
        char view_entry[96];
        int written = snprintf(
            view_entry,
            sizeof(view_entry),
            "%s{\"buffer\":0,\"byteLength\":%u}",
            index == 0U ? "" : ",",
            index == view_count - 1U ? 36U : 0U);
        if (written < 0 || (size_t)written >= sizeof(view_entry) ||
            !henka_test_append_text(destination, capacity, &offset, view_entry)) return false;
    }
    if (!henka_test_append_text(destination, capacity, &offset, "],\"accessors\":[")) return false;
    for (index = 0U; index < accessor_count; ++index)
    {
        char accessor_entry[128];
        int written;
        if (index == accessor_count - 1U)
            written = snprintf(accessor_entry, sizeof(accessor_entry),
                "%s{\"bufferView\":%zu,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}",
                index == 0U ? "" : ",", view_count - 1U);
        else
            written = snprintf(accessor_entry, sizeof(accessor_entry),
                "%s{\"componentType\":5126,\"count\":0,\"type\":\"SCALAR\"}",
                index == 0U ? "" : ",");
        if (written < 0 || (size_t)written >= sizeof(accessor_entry) ||
            !henka_test_append_text(destination, capacity, &offset, accessor_entry)) return false;
    }
    suffix_written = snprintf(suffix, sizeof(suffix),
        "],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":%zu}}]}]}",
        accessor_count - 1U);
    if (suffix_written < 0 || (size_t)suffix_written >= sizeof(suffix) ||
        !henka_test_append_text(destination, capacity, &offset, suffix)) return false;
    *out_size = offset;
    return true;
}

static void henka_test_gltf_boundary_table_and_buffer_cleanup(void)
{
    char gltf[32768];
    size_t gltf_size;
    size_t allocations_before;
    henka_model_data model;
    henka_result result;
    static const char* malformed_later_buffer =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":["
        "{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36},"
        "{\"uri\":\"data:application/octet-stream;base64,!\",\"byteLength\":0}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";

    HENKA_TEST_ASSERT(henka_test_build_gltf_with_buffer_count(
        gltf, sizeof(gltf), 256U, &gltf_size));
    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        gltf, gltf_size, "256-buffer-table.gltf", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    henka_model_data_destroy(&model);

    HENKA_TEST_ASSERT(henka_test_build_gltf_with_buffer_count(
        gltf, sizeof(gltf), 257U, &gltf_size));
    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        gltf, gltf_size, "257-buffer-table.gltf", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);
    henka_model_data_destroy(&model);

    allocations_before = henka_memory_get_allocation_count();
    memset(&model, 0, sizeof(model));
    result = henka_model_data_load_gltf_from_memory(
        malformed_later_buffer,
        strlen(malformed_later_buffer),
        "malformed-later-buffer.gltf",
        &model);
    HENKA_TEST_ASSERT(result != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);
    henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);

    HENKA_TEST_ASSERT(henka_test_build_gltf_with_view_accessor_counts(
        gltf, sizeof(gltf), 256U, 256U, &gltf_size));
    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        gltf, gltf_size, "256-view-accessor-tables.gltf", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    henka_model_data_destroy(&model);

    HENKA_TEST_ASSERT(henka_test_build_gltf_with_view_accessor_counts(
        gltf, sizeof(gltf), 257U, 256U, &gltf_size));
    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        gltf, gltf_size, "257-buffer-view-table.gltf", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);
    henka_model_data_destroy(&model);

    HENKA_TEST_ASSERT(henka_test_build_gltf_with_view_accessor_counts(
        gltf, sizeof(gltf), 256U, 257U, &gltf_size));
    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        gltf, gltf_size, "257-accessor-table.gltf", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);
    henka_model_data_destroy(&model);
}

static void henka_test_gltf_all_primitives_are_consumed(void)
{
    static const char prefix[] =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[";
    static const char primitive[] = "{\"attributes\":{\"POSITION\":0}}";
    static const char suffix[] = "]}]}";
    static const char invalid_suffix[] = ",{\"attributes\":{\"POSITION\":9}}]}]}";
    char gltf[16384];
    size_t offset = 0U;
    size_t index;
    size_t suffix_offset;
    size_t allocations_before = henka_memory_get_allocation_count();
    henka_model_data model = {0};
    henka_model_vertex* previous_vertices;
    uint32_t* previous_indices;

    gltf[0] = '\0';
    HENKA_TEST_ASSERT(henka_test_append_text(gltf, sizeof(gltf), &offset, prefix));
    for (index = 0U; index < 300U; ++index)
    {
        if (index != 0U)
            HENKA_TEST_ASSERT(henka_test_append_text(gltf, sizeof(gltf), &offset, ","));
        HENKA_TEST_ASSERT(henka_test_append_text(gltf, sizeof(gltf), &offset, primitive));
    }
    suffix_offset = offset;
    HENKA_TEST_ASSERT(henka_test_append_text(gltf, sizeof(gltf), &offset, suffix));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        gltf, offset, "300-primitives.gltf", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 900U && model.index_count == 900U);
    previous_vertices = model.vertices;
    previous_indices = model.indices;

    offset = suffix_offset;
    gltf[offset] = '\0';
    HENKA_TEST_ASSERT(henka_test_append_text(gltf, sizeof(gltf), &offset, invalid_suffix));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        gltf, offset, "301st-invalid-primitive.gltf", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == previous_vertices && model.indices == previous_indices);
    HENKA_TEST_ASSERT(model.vertex_count == 900U && model.index_count == 900U);
    henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);
}

static void henka_test_gltf_exact_index_decoding(void)
{
    const unsigned char odd_large[] = {1U, 0U, 0U, 1U};
    const unsigned char maximum[] = {255U, 255U, 255U, 255U};
    const unsigned char short_index[] = {1U, 1U};
    size_t index = 0U;

    HENKA_TEST_ASSERT(henka_gltf_decode_index(odd_large, sizeof(odd_large),
        5125, 16777218U, &index));
    HENKA_TEST_ASSERT(index == 16777217U);
    HENKA_TEST_ASSERT(!henka_gltf_decode_index(odd_large, sizeof(odd_large),
        5125, 16777217U, &index));
    HENKA_TEST_ASSERT(index == 16777217U);
    HENKA_TEST_ASSERT(henka_gltf_decode_index(short_index, sizeof(short_index),
        5123, 258U, &index) && index == 257U);
    HENKA_TEST_ASSERT(henka_gltf_decode_index(short_index, sizeof(short_index),
        5121, 2U, &index) && index == 1U);
    HENKA_TEST_ASSERT(!henka_gltf_decode_index(short_index, sizeof(short_index),
        5125, 1000U, &index));
    HENKA_TEST_ASSERT(!henka_gltf_decode_index(maximum, sizeof(maximum),
        5125, (size_t)UINT32_MAX, &index));
    HENKA_TEST_ASSERT(index == 1U);
#if SIZE_MAX > UINT32_MAX
    HENKA_TEST_ASSERT(henka_gltf_decode_index(maximum, sizeof(maximum),
        5125, (size_t)UINT32_MAX + 1U, &index));
    HENKA_TEST_ASSERT(index == (size_t)UINT32_MAX);
#endif
}

static void henka_test_gltf_large_embedded_buffer(void)
{
    static const char prefix[] =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,";
    static const char suffix[] =
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":6180}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":6144,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    char gltf[10000];
    size_t offset = 0U;
    size_t allocations_before = henka_memory_get_allocation_count();
    henka_model_data model = {0};

    gltf[0] = '\0';
    HENKA_TEST_ASSERT(henka_test_append_text(gltf, sizeof(gltf), &offset, prefix));
    memset(gltf + offset, 'A', 8192U);
    offset += 8192U;
    gltf[offset] = '\0';
    HENKA_TEST_ASSERT(henka_test_append_text(gltf, sizeof(gltf), &offset, suffix));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        gltf, offset, "large-data-uri.gltf", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);
    if (model.vertices != NULL && model.vertex_count == 3U)
    {
        HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[1].position.x, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[2].position.y, 1.0f, 0.0001f);
    }
    henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);
}

static void henka_test_gltf_large_glb_source(void)
{
    static const char json[] =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"byteLength\":67108900}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":67108864,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    const size_t binary_prefix = 67108864U;
    const size_t binary_size = binary_prefix + 36U;
    const size_t json_size = sizeof(json) - 1U;
    const size_t json_padded = (json_size + 3U) & ~((size_t)3U);
    const size_t total_size = 28U + json_padded + binary_size;
    const float positions[] = {0.0f,0.0f,0.0f,1.0f,0.0f,0.0f,0.0f,1.0f,0.0f};
    unsigned char* glb = henka_calloc(1U, total_size);
    unsigned char* binary;
    size_t offset = binary_prefix;
    size_t index;
    henka_model_data model = {0};
    henka_model_vertex* previous_vertices;

    HENKA_TEST_ASSERT(glb != NULL);
    if (glb == NULL) return;
    memcpy(glb, "glTF", 4U);
    henka_test_write_u32(glb + 4U, 2U);
    henka_test_write_u32(glb + 8U, (uint32_t)total_size);
    henka_test_write_u32(glb + 12U, (uint32_t)json_padded);
    henka_test_write_u32(glb + 16U, 0x4E4F534AU);
    memset(glb + 20U, ' ', json_padded);
    memcpy(glb + 20U, json, json_size);
    henka_test_write_u32(glb + 20U + json_padded, (uint32_t)binary_size);
    henka_test_write_u32(glb + 24U + json_padded, 0x004E4942U);
    binary = glb + 28U + json_padded;
    for (index = 0U; index < sizeof(positions) / sizeof(positions[0]); ++index)
        HENKA_TEST_ASSERT(henka_test_write_f32_le(binary, binary_size, &offset, positions[index]));

    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        glb, total_size, "large-glb-source.glb", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);
    previous_vertices = model.vertices;
    henka_test_write_u32(glb + 8U, (uint32_t)(total_size - 4U));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        glb, total_size, "large-malformed-glb.glb", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == previous_vertices && model.vertex_count == 3U);
    henka_model_data_destroy(&model);
    henka_free(glb);
}

static void henka_test_gltf_expandable_hierarchy(void)
{
    enum { node_count = 600, scene_count = 300, table_count = 300 };
    const size_t capacity = 131072U;
    char* json = henka_malloc(capacity);
    size_t offset = 0U;
    size_t node_start;
    size_t index;
    henka_model_scene_data scene = {0};
    henka_model_scene_node* previous_nodes;
    size_t allocations_before;

    HENKA_TEST_ASSERT(json != NULL);
    if (json == NULL) return;
    allocations_before = henka_memory_get_allocation_count();
    json[0] = '\0';
    HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset,
        "{\"asset\":{\"version\":\"2.0\"},\"extensions\":{\"KHR_lights_punctual\":{\"lights\":["));
    for (index = 0U; index < table_count; ++index)
        HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset,
            index == 0U ? "{\"type\":\"point\"}" : ",{\"type\":\"point\"}"));
    HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset, "]}},\"cameras\":["));
    for (index = 0U; index < table_count; ++index)
        HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset,
            index == 0U ? "{\"type\":\"perspective\",\"perspective\":{\"yfov\":1,\"znear\":0.1}}" :
                ",{\"type\":\"perspective\",\"perspective\":{\"yfov\":1,\"znear\":0.1}}"));
    HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset, "],\"nodes\":["));
    node_start = offset;
    /* Reverse parent ordering forces the first matrix evaluation to walk the
     * entire deep chain. Each local transform contributes exactly one unit. */
    for (index = 0U; index < node_count; ++index)
    {
        char entry[160];
        int written;
        if (index == 0U)
            written = snprintf(entry, sizeof(entry),
                "{\"translation\":[1,0,0],\"camera\":299,\"extensions\":{\"KHR_lights_punctual\":{\"light\":299}}}");
        else
            written = snprintf(entry, sizeof(entry),
                ",{\"translation\":[1,0,0],\"children\":[%zu]}", index - 1U);
        HENKA_TEST_ASSERT(written > 0 && (size_t)written < sizeof(entry));
        HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset, entry));
    }
    HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset, "],\"scenes\":["));
    for (index = 0U; index < scene_count; ++index)
        HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset,
            index == 0U ? "{\"nodes\":[599]}" : ",{\"nodes\":[599]}"));
    HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset, "],\"scene\":299}"));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        json, offset, "large-hierarchy.gltf", &scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.node_count == node_count && scene.scene_count == scene_count);
    HENKA_TEST_ASSERT(scene.camera_count == table_count && scene.light_count == table_count);
    HENKA_TEST_ASSERT(scene.scene_root_node_count == scene_count && scene.active_scene_index == 299U);
    if (scene.nodes != NULL && scene.node_count == node_count)
    {
        HENKA_TEST_ASSERT(scene.nodes[0].parent_index == 1 && scene.nodes[599].parent_index == -1);
        HENKA_TEST_ASSERT(scene.nodes[0].camera_index == 299 && scene.nodes[0].light_index == 299);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.nodes[0].world_transform.position.x, 600.0f, 0.001f);
    }
    HENKA_TEST_ASSERT(henka_model_scene_data_set_active_scene(&scene, 299U) == HENKA_SUCCESS);
    previous_nodes = scene.nodes;
    offset = node_start;
    json[offset] = '\0';
    for (index = 0U; index < node_count; ++index)
    {
        char entry[96];
        const int written = snprintf(entry, sizeof(entry),
            "%s{\"children\":[%zu]}", index == 0U ? "" : ",",
            index == 0U ? (size_t)node_count - 1U : index - 1U);
        HENKA_TEST_ASSERT(written > 0 && (size_t)written < sizeof(entry));
        HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset, entry));
    }
    HENKA_TEST_ASSERT(henka_test_append_text(json, capacity, &offset, "]}"));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        json, offset, "large-cycle.gltf", &scene) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.nodes == previous_nodes && scene.node_count == node_count);
    henka_model_scene_data_destroy(&scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);
    henka_free(json);
}

static void henka_test_gltf_many_scene_primitives(void)
{
    enum { count = 300 };
    char source[32768];
    size_t offset = 0U;
    size_t index;
    size_t baseline = henka_memory_get_allocation_count();
    henka_model_scene_data scene = {0};
    henka_model_scene_primitive* previous;
    source[0] = '\0';
    HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset,
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":["));
    for (index = 0U; index < count; ++index)
        HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset,
            index == 0U ? "{}" : ",{}"));
    HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset,
        "],\"meshes\":[{\"primitives\":["));
    for (index = 0U; index < count; ++index)
    {
        char entry[96];
        const int written = snprintf(entry, sizeof(entry),
            "%s{\"attributes\":{\"POSITION\":0},\"material\":%zu}", index == 0U ? "" : ",", index);
        HENKA_TEST_ASSERT(written > 0 && (size_t)written < sizeof(entry));
        HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset, entry));
    }
    HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset,
        "]}],\"nodes\":[{\"mesh\":0}]}"));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        source, offset, "many-primitives.gltf", &scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.primitive_count == count && scene.material_count == count);
    if (scene.primitive_count == count)
        for (index = 0U; index < count; ++index)
            HENKA_TEST_ASSERT(scene.primitives[index].mesh_index == 0U &&
                scene.primitives[index].index_count == 3U &&
                scene.primitives[index].material_index == (int)index && scene.material_present[index]);
    previous = scene.primitives;
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        source, offset - 1U, "truncated-primitives.gltf", &scene) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.primitives == previous && scene.primitive_count == count);
    henka_model_scene_data_destroy(&scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == baseline);
}

static void henka_test_model_rejects_unsafe_bounds(void)
{
    static const char* unsupported_gltf_extension =
        "{\"asset\":{\"version\":\"2.0\"},\"extensionsUsed\":[\"KHR_draco_mesh_compression\"]}";
    static const char* malformed_gltf_trailing_comma =
        "{\"asset\":{\"version\":\"2.0\",},\"buffers\":[]}";
    static const char* noncanonical_gltf_base64_padding =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAB==\",\"byteLength\":37}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* nonterminal_gltf_base64_padding =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAB==AAAA\",\"byteLength\":40}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* out_of_range_unused_accessor =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":0,\"byteOffset\":36,\"componentType\":5126,\"count\":1,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* non_finite_obj =
        "v nan 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "f 1 2 3\n";
    static const char* overflow_index_obj =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "f 999999999999999999999 2 3\n";
    size_t oversized_length;
    char* oversized_source;
    henka_model_data model;

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(
            unsupported_gltf_extension,
            strlen(unsupported_gltf_extension),
            "unsupported-extension.gltf",
            &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(
            noncanonical_gltf_base64_padding,
            strlen(noncanonical_gltf_base64_padding),
            "noncanonical-base64-padding.gltf",
            &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(
            nonterminal_gltf_base64_padding,
            strlen(nonterminal_gltf_base64_padding),
            "nonterminal-base64-padding.gltf",
            &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(
            out_of_range_unused_accessor,
            strlen(out_of_range_unused_accessor),
            "out-of-range-unused-accessor.gltf",
            &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(
            malformed_gltf_trailing_comma,
            strlen(malformed_gltf_trailing_comma),
            "malformed-trailing-comma.gltf",
            &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_obj_from_memory(non_finite_obj, "non_finite_obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_obj_from_memory(overflow_index_obj, "overflow_index_obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    oversized_length = 16777217U; /* Historical source quota; comments alone remain invalid. */
    oversized_source = henka_malloc(oversized_length + 1U);
    HENKA_TEST_ASSERT(oversized_source != NULL);
    memset(oversized_source, '#', oversized_length);
    oversized_source[oversized_length] = '\0';

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_obj_from_memory(oversized_source, "oversized_obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);
    henka_free(oversized_source);
}

static void henka_test_model_load_failure_preserves_destination(void)
{
    static const char* valid_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* invalid_gltf = "{\"asset\":{\"version\":\"2.0\",}}";
    static const char* valid_obj =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "f 1 2 3\n";
    static const char* invalid_obj =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "f 1 2 3\n";
    static const char* valid_scene =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"nodes\":[{\"name\":\"preserved-node\"}]}";
    static const char* invalid_scene = "{\"asset\":{\"version\":\"2.0\",}}";
    henka_model_data model;
    henka_model_data snapshot;
    henka_model_scene_data scene;
    henka_model_scene_data scene_snapshot;
    bool preserved;

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(valid_obj, "transactional.obj", &model) == HENKA_SUCCESS);
    snapshot = model;
    preserved = henka_model_data_load_obj_from_memory(invalid_obj, "transactional-invalid.obj", &model) != HENKA_SUCCESS &&
        model.vertices == snapshot.vertices && model.vertex_count == snapshot.vertex_count &&
        model.indices == snapshot.indices && model.index_count == snapshot.index_count;
    if (!preserved)
    {
        model.vertices = snapshot.vertices;
        model.vertex_count = snapshot.vertex_count;
        model.indices = snapshot.indices;
        model.index_count = snapshot.index_count;
    }
    henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(preserved);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        valid_gltf, strlen(valid_gltf), "transactional.gltf", &model) == HENKA_SUCCESS);
    snapshot = model;
    preserved = henka_model_data_load_gltf_from_memory(
        invalid_gltf, strlen(invalid_gltf), "transactional-invalid.gltf", &model) != HENKA_SUCCESS &&
        model.vertices == snapshot.vertices && model.vertex_count == snapshot.vertex_count &&
        model.indices == snapshot.indices && model.index_count == snapshot.index_count;
    if (!preserved) model = snapshot;
    henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(preserved);

    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        valid_scene, strlen(valid_scene), "transactional-scene.gltf", &scene) == HENKA_SUCCESS);
    scene_snapshot = scene;
    preserved = henka_model_scene_data_load_gltf_from_memory(
        invalid_scene, strlen(invalid_scene), "transactional-invalid-scene.gltf", &scene) != HENKA_SUCCESS &&
        scene.node_count == scene_snapshot.node_count && scene.nodes[0].name == scene_snapshot.nodes[0].name &&
        scene.scene_count == scene_snapshot.scene_count &&
        scene.active_scene_index == scene_snapshot.active_scene_index;
    if (!preserved) scene = scene_snapshot;
    henka_model_scene_data_destroy(&scene);
    HENKA_TEST_ASSERT(preserved);
}

static void henka_test_gltf_material_defaults(void)
{
    static const char* prefix =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\","
        "\"min\":[0,0,0],\"max\":[1,1,0]}],\"materials\":[";
    static const char* suffix =
        "],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}],"
        "\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
    static const struct
    {
        const char* json;
        float metallic, roughness, strength, red;
    } cases[] = {
        {"{}", 1.0f, 1.0f, 1.0f, 0.0f},
        {"{\"pbrMetallicRoughness\":{}}", 1.0f, 1.0f, 1.0f, 0.0f},
        {"{\"pbrMetallicRoughness\":{\"metallicFactor\":0.25}}", 0.25f, 1.0f, 1.0f, 0.0f},
        {"{\"pbrMetallicRoughness\":{\"roughnessFactor\":0.75}}", 1.0f, 0.75f, 1.0f, 0.0f},
        {"{\"pbrMetallicRoughness\":{\"metallicFactor\":0,\"roughnessFactor\":0.5},"
         "\"emissiveFactor\":[1,0,0]}", 0.0f, 0.5f, 1.0f, 1.0f},
        {"{\"emissiveFactor\":[1,0,0],\"extensions\":{\"KHR_materials_emissive_strength\":"
         "{\"emissiveStrength\":2}}}", 1.0f, 1.0f, 2.0f, 1.0f},
        {"{\"emissiveFactor\":[1,0,0],\"extensions\":{\"KHR_materials_emissive_strength\":"
         "{\"emissiveStrength\":0}}}", 1.0f, 1.0f, 0.0f, 1.0f}
    };
    const size_t allocations_before = henka_memory_get_allocation_count();
    size_t index;
    for (index = 0U; index < sizeof(cases) / sizeof(cases[0]); ++index)
    {
        char json[2048];
        henka_model_data model = {0};
        henka_model_scene_data scene = {0};
        const int count = snprintf(json, sizeof(json), "%s%s%s",
            prefix, cases[index].json, suffix);
        HENKA_TEST_ASSERT(count > 0 && (size_t)count < sizeof(json));
        HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
            json, (size_t)count, "defaults.gltf", &model) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(model.has_material);
        HENKA_TEST_ASSERT(model.material_source.material.metallic == cases[index].metallic);
        HENKA_TEST_ASSERT(model.material_source.material.roughness == cases[index].roughness);
        HENKA_TEST_ASSERT(model.material_source.material.emissive_strength == cases[index].strength);
        HENKA_TEST_ASSERT(model.material_source.material.emissive_color.x == cases[index].red);
        henka_model_data_destroy(&model);
        HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
            json, (size_t)count, "defaults.gltf", &scene) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(scene.material_count == 1U && scene.material_present[0]);
        HENKA_TEST_ASSERT(scene.materials[0].material.metallic == cases[index].metallic);
        HENKA_TEST_ASSERT(scene.materials[0].material.roughness == cases[index].roughness);
        HENKA_TEST_ASSERT(scene.materials[0].material.emissive_strength == cases[index].strength);
        HENKA_TEST_ASSERT(scene.materials[0].material.emissive_color.x == cases[index].red);
        henka_model_scene_data_destroy(&scene);
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);
    }
    HENKA_TEST_ASSERT(henka_material_default().metallic == 0.0f);
    HENKA_TEST_ASSERT(henka_material_default().roughness == 0.5f);
    HENKA_TEST_ASSERT(henka_material_default().emissive_strength == 0.0f);
}

static void henka_test_gltf_rejects_extra_material_vector_components(void)
{
    static const char* extra_base_color_component =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,1,1,1,0]}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    static const char* extra_emissive_component =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[{\"emissiveFactor\":[0,0,0,1]}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    henka_model_data model;
    henka_result result;

    memset(&model, 0, sizeof(model));
    result = henka_model_data_load_gltf_from_memory(
        extra_base_color_component,
        strlen(extra_base_color_component),
        "extra-base-color-component.gltf",
        &model);
    if (result == HENKA_SUCCESS) henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(result != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    memset(&model, 0, sizeof(model));
    result = henka_model_data_load_gltf_from_memory(
        extra_emissive_component,
        strlen(extra_emissive_component),
        "extra-emissive-component.gltf",
        &model);
    if (result == HENKA_SUCCESS) henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(result != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);
}

static void henka_test_gltf_rejects_material_values_outside_engine_range(void)
{
    static const char* invalid_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"roughnessFactor\":0.0}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    henka_model_data model;
    henka_result result;

    memset(&model, 0, sizeof(model));
    result = henka_model_data_load_gltf_from_memory(
        invalid_gltf,
        strlen(invalid_gltf),
        "invalid-material-range.gltf",
        &model);
    if (result == HENKA_SUCCESS) henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(result != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);
}

static void henka_test_gltf_rejects_invalid_accessor_boolean(void)
{
    static const char* invalid_normalized_type =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"normalized\":\"false\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    henka_model_data model;
    henka_result result;

    memset(&model, 0, sizeof(model));
    result = henka_model_data_load_gltf_from_memory(
        invalid_normalized_type,
        strlen(invalid_normalized_type),
        "invalid-normalized-type.gltf",
        &model);
    if (result == HENKA_SUCCESS) henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(result != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);
}

static void henka_test_gltf_rejects_invalid_tangent_handedness(void)
{
    static const float positions[] =
    {
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f
    };
    static const float tangents[] =
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f, 0.0f
    };
    const size_t position_byte_length = sizeof(positions);
    const size_t tangent_byte_offset = sizeof(positions);
    const size_t tangent_byte_length = sizeof(tangents);
    unsigned char buffer[sizeof(positions) + sizeof(tangents)];
    char gltf[768];
    size_t buffer_size = 0U;
    size_t index;
    int gltf_length;
    const char* buffer_path = "build/test_tmp/invalid-tangent-handedness.bin";
    const char* gltf_path = "build/test_tmp/invalid-tangent-handedness.gltf";
    henka_model_data model;

    _Static_assert(sizeof(float) == 4U, "glTF fixture requires 32-bit float");
    HENKA_TEST_ASSERT(position_byte_length == 36U);
    HENKA_TEST_ASSERT(tangent_byte_offset == 36U);
    HENKA_TEST_ASSERT(tangent_byte_length == 48U);
    for (index = 0U; index < sizeof(positions) / sizeof(positions[0]); ++index)
        HENKA_TEST_ASSERT(henka_test_write_f32_le(
            buffer, sizeof(buffer), &buffer_size, positions[index]));
    for (index = 0U; index < sizeof(tangents) / sizeof(tangents[0]); ++index)
        HENKA_TEST_ASSERT(henka_test_write_f32_le(
            buffer, sizeof(buffer), &buffer_size, tangents[index]));
    HENKA_TEST_ASSERT(buffer_size == sizeof(buffer));
    gltf_length = snprintf(
        gltf, sizeof(gltf),
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"invalid-tangent-handedness.bin\",\"byteLength\":%zu}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%zu},"
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"TANGENT\":1}}]}]}",
        sizeof(buffer), position_byte_length, tangent_byte_offset, tangent_byte_length);
    HENKA_TEST_ASSERT(gltf_length > 0 && (size_t)gltf_length < sizeof(gltf));
    HENKA_TEST_ASSERT(henka_test_write_file(buffer_path, buffer, sizeof(buffer)));
    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, gltf, (size_t)gltf_length));
    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf(gltf_path, &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);
    henka_model_data_destroy(&model);
    (void)remove(buffer_path);
    (void)remove(gltf_path);
}

static void henka_test_obj_file_rejects_embedded_nul(void)
{
    static const char valid_obj[] =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n";
    static const char embedded_nul_obj[] =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n"
        "\0"
        "v 0 0 0\n";
    const char* path = "build/test_tmp/obj-embedded-nul.obj";
    henka_model_data model = {0};

    HENKA_TEST_ASSERT(henka_test_write_file(path, valid_obj, sizeof(valid_obj) - 1U));
    HENKA_TEST_ASSERT(henka_model_data_load_obj(path, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    HENKA_TEST_ASSERT(model.index_count == 3U);
    henka_model_data_destroy(&model);

    HENKA_TEST_ASSERT(henka_test_write_file(path, embedded_nul_obj, sizeof(embedded_nul_obj) - 1U));
    HENKA_TEST_ASSERT(henka_model_data_load_obj(path, &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);
    (void)remove(path);
}

/* Cross the old source, line and record quotas with real valid geometry,
 * then reject a malformed tail without replacing the previously loaded model. */
static void henka_test_obj_expandable_polygon(void)
{
    enum { corners = 192 };
    char source[16384];
    size_t offset = 0U;
    size_t face_offset;
    size_t index;
    size_t allocations_before = henka_memory_get_allocation_count();
    henka_model_data model = {0};
    henka_model_vertex* previous_vertices;
    uint32_t* previous_indices;
    double area = 0.0;
    const double pi = 3.14159265358979323846;

    source[0] = '\0';
    for (index = 0U; index < corners; ++index)
    {
        const double angle = 2.0 * pi * (double)index / (double)corners;
        char line[128];
        const int written = snprintf(line, sizeof(line), "v %.9f %.9f 0\n",
            100.0 * cos(angle), 100.0 * sin(angle));
        HENKA_TEST_ASSERT(written > 0 && (size_t)written < sizeof(line));
        HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset, line));
    }
    face_offset = offset;
    HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset, "f"));
    for (index = 0U; index < corners; ++index)
    {
        char token[32];
        const int written = snprintf(token, sizeof(token), " %zu", index + 1U);
        HENKA_TEST_ASSERT(written > 0 && (size_t)written < sizeof(token));
        HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset, token));
    }
    HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset, "\n"));
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(source, "large-polygon.obj", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U * (corners - 2U));
    HENKA_TEST_ASSERT(model.index_count == model.vertex_count);
    if (model.vertices != NULL)
    {
        for (index = 0U; index + 2U < model.vertex_count; index += 3U)
        {
            const henka_vec3 a = model.vertices[index].position;
            const henka_vec3 b = model.vertices[index + 1U].position;
            const henka_vec3 c = model.vertices[index + 2U].position;
            const double cross = ((double)b.x - a.x) * ((double)c.y - a.y) -
                ((double)b.y - a.y) * ((double)c.x - a.x);
            HENKA_TEST_ASSERT(cross > 0.0);
            area += 0.5 * cross;
        }
    }
    HENKA_TEST_ASSERT(fabs(area - 0.5 * corners * 10000.0 * sin(2.0 * pi / corners)) < 0.1);
    previous_vertices = model.vertices;
    previous_indices = model.indices;
    /* A repeated nonadjacent corner creates an invalid large boundary. */
    offset = face_offset;
    source[offset] = '\0';
    HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset, "f"));
    for (index = 0U; index < corners; ++index)
    {
        char token[32];
        const size_t corner = index == corners / 2U ? 1U : index + 1U;
        const int written = snprintf(token, sizeof(token), " %zu", corner);
        HENKA_TEST_ASSERT(written > 0 && (size_t)written < sizeof(token));
        HENKA_TEST_ASSERT(henka_test_append_text(source, sizeof(source), &offset, token));
    }
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(source, "large-invalid-polygon.obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == previous_vertices && model.indices == previous_indices);
    henka_model_data_destroy(&model);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before);
}

static void henka_test_obj_large_source_and_records(void)
{
    static const char position[] = "v 0 0 0\n";
    static const char triangle[] =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1000002 1000003 1000004\n";
    static const char invalid_tail[] = "f 1000002 1000003 2000000\n";
    const char* path = "build/test_tmp/obj-large-source.obj";
    const size_t repeats = 1000001U;
    const size_t comment_length = 9000000U;
    const size_t length = comment_length + 1U +
        repeats * (sizeof(position) - 1U) + sizeof(triangle) - 1U;
    char* source = henka_malloc(length + sizeof(invalid_tail));
    char* cursor;
    henka_model_data model = {0};
    henka_model_vertex* previous_vertices;
    uint32_t* previous_indices;
    size_t index;

    HENKA_TEST_ASSERT(source != NULL);
    if (source == NULL)
    {
        return;
    }
    memset(source, '#', comment_length);
    source[comment_length] = '\n';
    cursor = source + comment_length + 1U;
    for (index = 0U; index < repeats; ++index)
    {
        memcpy(cursor, position, sizeof(position) - 1U);
        cursor += sizeof(position) - 1U;
    }
    memcpy(cursor, triangle, sizeof(triangle));

    HENKA_TEST_ASSERT(length > 16777216U);
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(
        source, "large-memory.obj", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);
    henka_model_data_destroy(&model);

    HENKA_TEST_ASSERT(henka_test_write_file(path, source, length));
    HENKA_TEST_ASSERT(henka_model_data_load_obj(path, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);
    previous_vertices = model.vertices;
    previous_indices = model.indices;
    memcpy(source + length, invalid_tail, sizeof(invalid_tail));
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(
        source, "large-invalid-tail.obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == previous_vertices && model.indices == previous_indices);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);

    henka_model_data_destroy(&model);
    henka_free(source);
    (void)remove(path);
}

static void henka_test_obj_utf8_bom_import(void)
{
    static const char bom_obj[] =
        "\xEF\xBB\xBF"
        "v 0 0 0\r\n"
        "v 1 0 0\r\n"
        "v 0 1 0\r\n"
        "f 1 2 3\r\n";
    static const char misplaced_bom_obj[] =
        "v 0 0 0\n"
        "\xEF\xBB\xBF"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n";
    const char* path = "build/test_tmp/obj-utf8-bom.obj";
    henka_model_data model = {0};

    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(
        bom_obj, "utf8-bom-memory.obj", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);
    henka_model_data_destroy(&model);

    HENKA_TEST_ASSERT(henka_test_write_file(path, bom_obj, sizeof(bom_obj) - 1U));
    HENKA_TEST_ASSERT(henka_model_data_load_obj(path, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U && model.index_count == 3U);
    henka_model_data_destroy(&model);

    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(
        misplaced_bom_obj, "misplaced-utf8-bom.obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);
    (void)remove(path);
}

static void henka_test_gltf_external_buffer_file_load(void)
{
    enum { position_count = 3U, position_component_count = 3U, position_component_type = 5126 };
    static const float positions[position_count * position_component_count] =
    {
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f
    };
    const size_t position_byte_offset = 0U;
    const size_t position_byte_stride = 0U;
    const size_t position_byte_length = position_count * position_component_count * sizeof(float);
    unsigned char position_buffer[sizeof(positions)];
    char valid_gltf[512];
    char traversal_gltf[512];
    size_t position_buffer_size = 0U;
    int valid_gltf_length;
    int traversal_gltf_length;
    size_t index;
    const char* buffer_path = "build/test_tmp/external-buffer.bin";
    const char* valid_path = "build/test_tmp/external-buffer.gltf";
    const char* traversal_path = "build/test_tmp/external-buffer-traversal.gltf";
    henka_model_data model;
    henka_result result;

    _Static_assert(sizeof(float) == 4U, "glTF fixture requires 32-bit float");
    HENKA_TEST_ASSERT(position_byte_length == 36U);
    HENKA_TEST_ASSERT(position_byte_offset == 0U);
    HENKA_TEST_ASSERT(position_byte_stride == 0U);
    for (index = 0U; index < sizeof(positions) / sizeof(positions[0]); ++index)
        HENKA_TEST_ASSERT(henka_test_write_f32_le(
            position_buffer, sizeof(position_buffer), &position_buffer_size, positions[index]));
    HENKA_TEST_ASSERT(position_buffer_size == 36U);
    valid_gltf_length = snprintf(
        valid_gltf, sizeof(valid_gltf),
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"external-buffer.bin\",\"byteLength\":%zu}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":%d,\"count\":%zu,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}",
        position_byte_length, position_byte_offset, position_byte_length,
        position_component_type, (size_t)position_count);
    traversal_gltf_length = snprintf(
        traversal_gltf, sizeof(traversal_gltf),
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"../external-buffer.bin\",\"byteLength\":%zu}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":%d,\"count\":%zu,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}",
        position_byte_length, position_byte_offset, position_byte_length,
        position_component_type, (size_t)position_count);
    HENKA_TEST_ASSERT(valid_gltf_length > 0 && (size_t)valid_gltf_length < sizeof(valid_gltf));
    HENKA_TEST_ASSERT(traversal_gltf_length > 0 && (size_t)traversal_gltf_length < sizeof(traversal_gltf));
    HENKA_TEST_ASSERT(henka_test_write_file(buffer_path, position_buffer, position_buffer_size));
    HENKA_TEST_ASSERT(henka_test_write_file(valid_path, valid_gltf, (size_t)valid_gltf_length));
    memset(&model, 0, sizeof(model));
    result = henka_model_data_load_gltf(valid_path, &model);
    HENKA_TEST_ASSERT(result == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    HENKA_TEST_ASSERT(model.index_count == 3U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[1].position.x, 1.0f, 0.0001f);
    henka_model_data_destroy(&model);

    HENKA_TEST_ASSERT(henka_test_write_file(traversal_path, traversal_gltf, (size_t)traversal_gltf_length));
    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf(traversal_path, &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);
    henka_model_data_destroy(&model);
    (void)remove(buffer_path);
    (void)remove(valid_path);
    (void)remove(traversal_path);
}

static void henka_test_gltf_external_interleaved_position_file_load(void)
{
    enum { position_count = 3U, position_component_count = 3U, position_stride_floats = 4U };
    static const float interleaved_positions[position_count * position_stride_floats] =
    {
        0.0f, 0.0f, 0.0f, 11.0f,
        1.0f, 0.0f, 0.0f, 22.0f,
        0.0f, 1.0f, 0.0f, 33.0f
    };
    const size_t position_byte_length = sizeof(interleaved_positions);
    const size_t position_byte_stride = position_stride_floats * sizeof(float);
    unsigned char position_buffer[sizeof(interleaved_positions)];
    char gltf[512];
    size_t position_buffer_size = 0U;
    size_t index;
    int gltf_length;
    const char* buffer_path = "build/test_tmp/external-interleaved-buffer.bin";
    const char* gltf_path = "build/test_tmp/external-interleaved-buffer.gltf";
    henka_model_data model;

    _Static_assert(sizeof(float) == 4U, "glTF fixture requires 32-bit float");
    HENKA_TEST_ASSERT(position_byte_length == 48U);
    HENKA_TEST_ASSERT(position_byte_stride == 16U);
    for (index = 0U; index < sizeof(interleaved_positions) / sizeof(interleaved_positions[0]); ++index)
        HENKA_TEST_ASSERT(henka_test_write_f32_le(
            position_buffer, sizeof(position_buffer), &position_buffer_size, interleaved_positions[index]));
    HENKA_TEST_ASSERT(position_buffer_size == position_byte_length);
    gltf_length = snprintf(
        gltf, sizeof(gltf),
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"external-interleaved-buffer.bin\",\"byteLength\":%zu}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%zu,\"byteStride\":%zu}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":%u,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}",
        position_byte_length, position_byte_length, position_byte_stride, position_count);
    HENKA_TEST_ASSERT(gltf_length > 0 && (size_t)gltf_length < sizeof(gltf));
    HENKA_TEST_ASSERT(henka_test_write_file(buffer_path, position_buffer, position_buffer_size));
    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, gltf, (size_t)gltf_length));

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf(gltf_path, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == position_count);
    HENKA_TEST_ASSERT(model.index_count == position_count);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].position.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[1].position.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[2].position.y, 1.0f, 0.0001f);
    henka_model_data_destroy(&model);
    (void)remove(buffer_path);
    (void)remove(gltf_path);
}

static void henka_test_gltf_external_image_file_load(void)
{
    enum { position_count = 3U, position_component_count = 3U, position_component_type = 5126 };
    static const float positions[position_count * position_component_count] =
    {
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f
    };
    static const unsigned char one_pixel_png[] =
    {
        0x89U, 0x50U, 0x4EU, 0x47U, 0x0DU, 0x0AU, 0x1AU, 0x0AU,
        0x00U, 0x00U, 0x00U, 0x0DU, 0x49U, 0x48U, 0x44U, 0x52U,
        0x00U, 0x00U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U, 0x01U,
        0x08U, 0x04U, 0x00U, 0x00U, 0x00U, 0xB5U, 0x1CU, 0x0CU,
        0x02U, 0x00U, 0x00U, 0x00U, 0x0BU, 0x49U, 0x44U, 0x41U,
        0x54U, 0x78U, 0xDAU, 0x63U, 0x64U, 0xF8U, 0x0FU, 0x00U,
        0x01U, 0x05U, 0x01U, 0x01U, 0x27U, 0x18U, 0xE3U, 0x66U,
        0x00U, 0x00U, 0x00U, 0x00U, 0x49U, 0x45U, 0x4EU, 0x44U,
        0xAEU, 0x42U, 0x60U, 0x82U
    };
    const size_t position_byte_length = sizeof(positions);
    unsigned char position_buffer[sizeof(positions)];
    char gltf[1024];
    size_t position_buffer_size = 0U;
    size_t index;
    int gltf_length;
    const char* buffer_path = "build/test_tmp/external-image-buffer.bin";
    const char* image_path = "build/test_tmp/external-image.png";
    const char* gltf_path = "build/test_tmp/external-image.gltf";
    henka_model_data model;

    _Static_assert(sizeof(float) == 4U, "glTF fixture requires 32-bit float");
    HENKA_TEST_ASSERT(position_byte_length == 36U);
    for (index = 0U; index < sizeof(positions) / sizeof(positions[0]); ++index)
        HENKA_TEST_ASSERT(henka_test_write_f32_le(
            position_buffer, sizeof(position_buffer), &position_buffer_size, positions[index]));
    HENKA_TEST_ASSERT(position_buffer_size == position_byte_length);
    gltf_length = snprintf(
        gltf, sizeof(gltf),
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"external-image-buffer.bin\",\"byteLength\":%zu}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%zu}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":%d,\"count\":%zu,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"external-image.png\"}],"
        "\"textures\":[{\"source\":0}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}",
        position_byte_length, position_byte_length, position_component_type,
        (size_t)position_count);
    HENKA_TEST_ASSERT(gltf_length > 0 && (size_t)gltf_length < sizeof(gltf));
    HENKA_TEST_ASSERT(henka_test_write_file(buffer_path, position_buffer, position_buffer_size));
    HENKA_TEST_ASSERT(henka_test_write_file(image_path, one_pixel_png, sizeof(one_pixel_png)));
    HENKA_TEST_ASSERT(henka_test_write_file(gltf_path, gltf, (size_t)gltf_length));

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf(gltf_path, &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == position_count);
    HENKA_TEST_ASSERT(model.index_count == position_count);
    HENKA_TEST_ASSERT(model.has_material);
    HENKA_TEST_ASSERT(strcmp(model.material_source.base_color_uri, "external-image.png") == 0);
    HENKA_TEST_ASSERT(model.material_source.base_color_embedded_data == NULL);
    HENKA_TEST_ASSERT(model.material_source.base_color_embedded_size == 0U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[2].position.y, 1.0f, 0.0001f);
    henka_model_data_destroy(&model);
    (void)remove(buffer_path);
    (void)remove(image_path);
    (void)remove(gltf_path);
}

static void henka_test_authoring_mesh_renderer_bridge(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_authoring_mesh* source = NULL;
    henka_authoring_mesh_desc desc = {3U, 3U, 1U, 3U};
    henka_authoring_mesh_desc box_desc = {64U, 128U, 64U, 8U};
    henka_authoring_mesh_desc large_face_desc = {64U, 128U, 16U, 40U};
    henka_authoring_vertex_id vertices[40];
    henka_authoring_vertex_id face_vertices[] = {1U, 2U, 3U};
    henka_authoring_face_id face_id;
    henka_texture_residency_diagnostics residency;
    henka_mesh* mesh = NULL;

    config.application_name = "Henka Authoring Renderer Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.texture_residency_budget_bytes = 4096U;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_get_texture_residency_diagnostics(
        henka_engine_get_asset_manager(engine), &residency) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(residency.budget_bytes == 4096U);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 4U, &vertices[0]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 4U, &vertices[1]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 1.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 4U, &vertices[2]) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, face_vertices, 3U, 4U, true, &face_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(face_id == 1U);
    HENKA_TEST_ASSERT(henka_mesh_create_from_authoring_mesh(engine, source, &mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(mesh != NULL);
    henka_mesh_destroy(mesh);
    mesh = NULL;
    henka_authoring_mesh_destroy(source);
    source = NULL;

    /* The authoring evaluator intentionally exposes stable non-authoritative
     * tangent metadata.  Axis-aligned box faces must still cross the public
     * bridge; the renderer derives a usable tangent when that metadata is not
     * a valid orthogonal basis for the evaluated normal. */
    HENKA_TEST_ASSERT(henka_authoring_mesh_create_box(
        &box_desc, 2.0f, 2.0f, 2.0f, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_mesh_create_from_authoring_mesh(engine, source, &mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(mesh != NULL);
    henka_mesh_destroy(mesh);
    mesh = NULL;
    henka_authoring_mesh_destroy(source);
    source = NULL;

    HENKA_TEST_ASSERT(henka_authoring_mesh_create(
        &large_face_desc, &source) == HENKA_SUCCESS);
    {
        henka_authoring_vertex_id large_vertices[40];
        for (size_t index = 0U; index < 40U; ++index)
        {
            const float angle = 6.2831853071795864769f * (float)index / 40.0f;
            const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
            HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
                source, position, (henka_vec2){position.x, position.y}, 9U,
                &large_vertices[index]) == HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
            source, large_vertices, 40U, 9U, true, &face_id) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
        HENKA_TEST_ASSERT(henka_mesh_create_from_authoring_mesh(
            engine, source, &mesh) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(mesh != NULL);
    }
    henka_mesh_destroy(mesh);
    mesh = NULL;
    henka_authoring_mesh_destroy(source);
    source = NULL;
    henka_engine_destroy(engine);
    engine = NULL;
}

static bool henka_test_transparent_lod_sections_are_scheduled(
    henka_engine* engine,
    henka_asset_manager* manager,
    henka_shader* shader,
    henka_mesh* base_mesh)
{
    const henka_authoring_mesh_desc desc = {3U, 3U, 1U, 3U};
    const henka_vec3 positions[3] = {
        {-0.5f, -0.5f, 0.0f}, {0.5f, -0.5f, 0.0f}, {0.0f, 0.5f, 0.0f}};
    henka_material material = henka_material_default();
    henka_material_asset* material_asset = NULL;
    henka_authoring_mesh* source = NULL;
    henka_mesh* lod_mesh = NULL;
    henka_scene* scene = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_authoring_vertex_id vertices[3];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot_id material_slot = HENKA_AUTHORING_INVALID_ID;
    henka_scene_lod_desc lod = {0};
    henka_camera camera;
    uint32_t draw_calls = 0U;
    bool frame_started = false;
    bool passed = false;

    if (engine == NULL || manager == NULL || shader == NULL || base_mesh == NULL)
    {
        return false;
    }
    material.shader = shader;
    material.name = "Runtime Transparent LOD Section";
    material.type = HENKA_MATERIAL_TYPE_UNLIT;
    material.use_lighting = false;
    material.alpha_mode = HENKA_MATERIAL_ALPHA_BLENDED;
    material.base_color = (henka_vec4){0.25f, 0.75f, 0.95f, 0.5f};
    if (henka_assets_adopt_runtime_material(
            manager,
            "materials/runtime/transparent-lod.material",
            &material,
            &material_asset) != HENKA_SUCCESS ||
        material_asset == NULL ||
        henka_authoring_mesh_create(&desc, &source) != HENKA_SUCCESS || source == NULL)
    {
        goto cleanup;
    }
    for (size_t index = 0U; index < 3U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                source, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            source, vertices, 3U, 73U, false, &face_id) != HENKA_SUCCESS ||
        face_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_add_material_slot(
            source, "materials/runtime/transparent-lod.material", &material_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_region_material_slot(
            source, 73U, material_slot) != HENKA_SUCCESS ||
        henka_mesh_create_from_authoring_mesh(engine, source, &lod_mesh) != HENKA_SUCCESS ||
        lod_mesh == NULL || henka_scene_create(&scene) != HENKA_SUCCESS || scene == NULL)
    {
        goto cleanup;
    }
    entity = henka_scene_create_entity_named(scene, "Transparent LOD Test");
    if (entity == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_mesh(scene, entity, base_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    lod.level_count = 1U;
    lod.meshes[0] = lod_mesh;
    lod.max_distances[0] = 10.0f;
    if (henka_scene_set_entity_lod(scene, entity, lod) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 4.0f / 3.0f, 0.1f, 100.0f);
    camera.position = (henka_vec3){0.0f, 0.0f, 4.0f};
    if (!henka_camera_look_at(&camera, (henka_vec3){0.0f, 0.0f, 0.0f}) ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        henka_engine_set_viewport_shading_mode(
            engine, HENKA_VIEWPORT_SHADING_RENDERED) != HENKA_SUCCESS ||
        henka_renderer_begin_frame(engine->renderer) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    frame_started = true;
    henka_renderer_clear_frame(engine->renderer);
    if (henka_renderer_draw_scene(engine->renderer, scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    henka_opengl_renderer_get_scene_diagnostics(
        engine->renderer,
        &draw_calls,
        NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
        NULL, NULL, NULL, NULL);
    if (henka_renderer_end_frame(engine->renderer) != HENKA_SUCCESS)
    {
        frame_started = false;
        goto cleanup;
    }
    frame_started = false;
    passed = draw_calls == 1U;

cleanup:
    if (frame_started)
    {
        (void)henka_renderer_abort_frame(engine->renderer);
    }
    henka_scene_destroy(scene);
    henka_mesh_destroy(lod_mesh);
    henka_authoring_mesh_destroy(source);
    return passed;
}

static void henka_test_authoring_mesh_material_regions_reach_runtime_sections(void)
{
    const char* capture_path = "build/test_tmp/authoring-material-regions.bmp";
    const char* authoring_path = "build/test_tmp/authoring-material-regions.hams";
    henka_engine_config config = {0};
    const henka_authoring_mesh_desc desc = {6U, 6U, 2U, 3U};
    const henka_vec3 positions[6] = {
        {-1.0f, 0.0f, 0.0f}, {-0.5f, 0.0f, 0.0f}, {-0.75f, 0.5f, 0.0f},
        {0.5f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.75f, 0.5f, 0.0f}};
    const henka_authoring_mesh_desc missing_desc = {3U, 3U, 1U, 3U};
    henka_engine* engine = NULL;
    henka_asset_manager* manager = NULL;
    henka_shader* shader = NULL;
    henka_material_asset* red_asset = NULL;
    henka_material_asset* blue_asset = NULL;
    henka_material red_material;
    henka_material blue_material;
    henka_authoring_mesh* source = NULL;
    henka_authoring_mesh* reopened_source = NULL;
    henka_authoring_mesh* missing_source = NULL;
    henka_mesh* mesh = NULL;
    henka_mesh* missing_mesh = NULL;
    henka_scene* scene = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_entity second_entity = HENKA_INVALID_ENTITY;
    henka_camera camera;
    uint32_t point_light_index = UINT32_MAX;
    const henka_scene_light_desc point_light = {
        HENKA_SCENE_LIGHT_POINT,
        {0.0f, 2.0f, 2.0f},
        {0.0f, -1.0f, -1.0f},
        {1.0f, 1.0f, 1.0f},
        12.0f,
        12.0f,
        1.0f,
        0.5f,
        true, {0}};
    const bool shadow_state_casts[3][2] = {
        {false, false},
        {true, false},
        {true, true}};
    uint64_t directional_shadow_draw_calls[3] = {0U, 0U, 0U};
    uint64_t point_shadow_draw_calls[3] = {0U, 0U, 0U};
    henka_authoring_vertex_id vertices[6];
    henka_authoring_vertex_id missing_vertices[3];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot_id red_slot = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot_id blue_slot = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot_id missing_slot = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot_id observed_slot = HENKA_AUTHORING_INVALID_ID;
    uint32_t draw_calls = 0U;
    uint32_t instanced_draw_calls = 0U;
    uint32_t instanced_entities = 0U;
    unsigned char left_pixel[3] = {0U, 0U, 0U};
    unsigned char right_pixel[3] = {0U, 0U, 0U};
    bool frame_started = false;
    bool passed = false;
    const char* stage = "engine create";

    config.application_name = "Henka Multi-Region Material Runtime Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS || engine == NULL)
    {
        goto cleanup;
    }
    manager = henka_engine_get_asset_manager(engine);
    if (manager == NULL || henka_assets_load_shader(
            manager,
            "assets/shaders/basic_lit.vert",
            "assets/shaders/basic_lit.frag",
            &shader) != HENKA_SUCCESS || shader == NULL)
    {
        stage = "load shared material shader";
        goto cleanup;
    }

    red_material = henka_material_default();
    red_material.shader = shader;
    red_material.name = "Runtime Red Slot";
    red_material.type = HENKA_MATERIAL_TYPE_UNLIT;
    red_material.use_lighting = false;
    red_material.base_color = (henka_vec4){0.85f, 0.12f, 0.08f, 1.0f};
    blue_material = henka_material_default();
    blue_material.shader = shader;
    blue_material.name = "Runtime Blue Slot";
    blue_material.type = HENKA_MATERIAL_TYPE_UNLIT;
    blue_material.use_lighting = false;
    blue_material.base_color = (henka_vec4){0.08f, 0.22f, 0.9f, 1.0f};
    red_material.cast_shadows = true;
    blue_material.cast_shadows = false;
    if (henka_assets_adopt_runtime_material(
            manager, "materials/paint/red.material", &red_material, &red_asset) != HENKA_SUCCESS ||
        henka_assets_adopt_runtime_material(
            manager, "materials/metal/blue.material", &blue_material, &blue_asset) != HENKA_SUCCESS ||
        red_asset == NULL || blue_asset == NULL || red_asset == blue_asset)
    {
        stage = "adopt distinct manager-owned materials";
        goto cleanup;
    }

    stage = "create two-region authored source";
    if (henka_authoring_mesh_create(&desc, &source) != HENKA_SUCCESS || source == NULL)
    {
        goto cleanup;
    }
    for (size_t index = 0U; index < 6U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                source, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            stage = "add source vertices";
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            source, &vertices[0], 3U, 29U, false, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            source, &vertices[3], 3U, 17U, false, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_material_slot(
            source, "materials/paint/red.material", &red_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_material_slot(
            source, "materials/metal/blue.material", &blue_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_region_material_slot(source, 17U, red_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_region_material_slot(source, 29U, blue_slot) != HENKA_SUCCESS)
    {
        stage = "assign distinct materials to stable regions";
        goto cleanup;
    }

    stage = "save and reopen canonical region material bindings";
    if (henka_authoring_mesh_save_file(source, authoring_path) != HENKA_SUCCESS ||
        henka_authoring_mesh_load_file_new(authoring_path, &reopened_source) != HENKA_SUCCESS ||
        reopened_source == NULL ||
        henka_authoring_mesh_get_region_material_slot(
            reopened_source, 17U, &observed_slot) != HENKA_SUCCESS || observed_slot != red_slot ||
        henka_authoring_mesh_get_region_material_slot(
            reopened_source, 29U, &observed_slot) != HENKA_SUCCESS || observed_slot != blue_slot)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(source);
    source = reopened_source;
    reopened_source = NULL;

    stage = "materialize runtime draw sections";
    if (henka_mesh_create_from_authoring_mesh(engine, source, &mesh) != HENKA_SUCCESS ||
        mesh == NULL || mesh->part_count != 1U || mesh->parts[0].draw_section_count != 2U ||
        mesh->parts[0].draw_sections == NULL ||
        mesh->parts[0].draw_sections[0].material_slot_id != red_slot ||
        mesh->parts[0].draw_sections[0].first_index != 0U ||
        mesh->parts[0].draw_sections[0].index_count != 3U ||
        mesh->parts[0].draw_sections[0].material_asset != red_asset ||
        mesh->parts[0].draw_sections[1].material_slot_id != blue_slot ||
        mesh->parts[0].draw_sections[1].first_index != 3U ||
        mesh->parts[0].draw_sections[1].index_count != 3U ||
        mesh->parts[0].draw_sections[1].material_asset != blue_asset)
    {
        stage = "runtime section identities and ranges match canonical bindings";
        goto cleanup;
    }

    stage = "render distinct region materials through the scene renderer";
    if (henka_scene_create(&scene) != HENKA_SUCCESS || scene == NULL ||
        (entity = henka_scene_create_entity_named(scene, "Two Material Region Test")) == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_mesh(scene, entity, mesh) != HENKA_SUCCESS ||
        henka_scene_set_entity_material(scene, entity, red_material) != HENKA_SUCCESS ||
        (second_entity = henka_scene_create_entity_named(scene, "Second Two Material Region Test")) ==
            HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_mesh(scene, second_entity, mesh) != HENKA_SUCCESS ||
        henka_scene_set_entity_material(scene, second_entity, red_material) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    camera = henka_camera_create_perspective(60.0f * HENKA_DEG_TO_RAD, 4.0f / 3.0f, 0.1f, 100.0f);
    camera.position = (henka_vec3){0.0f, 0.0f, 4.0f};
    stage = "schedule blended material sections selected through an LOD mesh";
    if (!henka_test_transparent_lod_sections_are_scheduled(engine, manager, shader, mesh))
    {
        goto cleanup;
    }
    if (!henka_camera_look_at(&camera, (henka_vec3){0.0f, 0.0f, 0.0f}) ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        henka_engine_set_viewport_shading_mode(
            engine, HENKA_VIEWPORT_SHADING_MATERIAL_PREVIEW) != HENKA_SUCCESS ||
        henka_engine_request_frame_capture(engine, capture_path) != HENKA_SUCCESS ||
        henka_renderer_begin_frame(engine->renderer) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    frame_started = true;
    henka_renderer_clear_frame(engine->renderer);
    if (henka_renderer_draw_scene(engine->renderer, scene) != HENKA_SUCCESS)
    {
        stage = "draw material-bound scene";
        goto cleanup;
    }
    henka_opengl_renderer_get_scene_diagnostics(
        engine->renderer,
        &draw_calls,
        NULL, NULL, NULL, NULL, NULL, NULL, NULL,
        &instanced_draw_calls, &instanced_entities,
        NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    if (draw_calls != 4U || instanced_draw_calls != 0U || instanced_entities != 0U)
    {
        stage = "renderer draws both material regions for both entities without cross-section instancing";
        goto cleanup;
    }
    if (henka_renderer_end_frame(engine->renderer) != HENKA_SUCCESS)
    {
        frame_started = false;
        stage = "finish material-bound scene frame";
        goto cleanup;
    }
    frame_started = false;
    if (!henka_test_read_bmp_pixel_rgb(capture_path, 121U, 112U, left_pixel) ||
        !henka_test_read_bmp_pixel_rgb(capture_path, 199U, 112U, right_pixel) ||
        left_pixel[2] <= left_pixel[0] + 40U || left_pixel[2] <= left_pixel[1] + 20U ||
        right_pixel[0] <= right_pixel[2] + 40U || right_pixel[0] <= right_pixel[1] + 20U)
    {
        stage = "frame capture shows blue and red assigned to their respective regions";
        goto cleanup;
    }

    stage = "add point light for per-region shadow coverage";
    if (henka_scene_add_light(scene, point_light, &point_light_index) != HENKA_SUCCESS ||
        point_light_index >= HENKA_SCENE_MAX_LOCAL_LIGHTS)
    {
        goto cleanup;
    }
    stage = "select Rendered mode for per-region shadow coverage";
    if (henka_engine_set_viewport_shading_mode(engine, HENKA_VIEWPORT_SHADING_RENDERED) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    stage = "preserve later entities when section materials span opaque and transparent passes";
    blue_asset->material.alpha_mode = HENKA_MATERIAL_ALPHA_BLENDED;
    if (henka_renderer_begin_frame(engine->renderer) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    frame_started = true;
    henka_renderer_clear_frame(engine->renderer);
    if (henka_renderer_draw_scene(engine->renderer, scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    henka_opengl_renderer_get_scene_diagnostics(
        engine->renderer,
        &draw_calls,
        NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
        NULL, NULL, NULL, NULL);
    if (henka_renderer_end_frame(engine->renderer) != HENKA_SUCCESS)
    {
        frame_started = false;
        goto cleanup;
    }
    frame_started = false;
    blue_asset->material.alpha_mode = HENKA_MATERIAL_ALPHA_OPAQUE;
    if (draw_calls != 4U)
    {
        stage = "both entities contribute both material regions across opaque and transparent passes";
        goto cleanup;
    }

    for (size_t shadow_state_index = 0U; shadow_state_index < 3U; ++shadow_state_index)
    {
        red_asset->material.cast_shadows = shadow_state_casts[shadow_state_index][0];
        blue_asset->material.cast_shadows = shadow_state_casts[shadow_state_index][1];
        if (henka_renderer_begin_frame(engine->renderer) != HENKA_SUCCESS)
        {
            stage = "begin material-region shadow frame";
            goto cleanup;
        }
        frame_started = true;
        henka_renderer_clear_frame(engine->renderer);
        if (henka_renderer_draw_scene(engine->renderer, scene) != HENKA_SUCCESS)
        {
            stage = "render material-region shadow frame";
            goto cleanup;
        }
        henka_opengl_renderer_get_shadow_draw_diagnostics(
            engine->renderer,
            &directional_shadow_draw_calls[shadow_state_index],
            &point_shadow_draw_calls[shadow_state_index]);
        if (henka_renderer_end_frame(engine->renderer) != HENKA_SUCCESS)
        {
            frame_started = false;
            stage = "finish material-region shadow frame";
            goto cleanup;
        }
        frame_started = false;
    }
    if (directional_shadow_draw_calls[0] != 0U || point_shadow_draw_calls[0] != 0U ||
        directional_shadow_draw_calls[1] == 0U || point_shadow_draw_calls[1] == 0U ||
        directional_shadow_draw_calls[2] != directional_shadow_draw_calls[1] * 2U ||
        point_shadow_draw_calls[2] != point_shadow_draw_calls[1] * 2U)
    {
        fprintf(stderr,
            "per-region shadow GL draw calls (none/one/both): directional %llu/%llu/%llu; point %llu/%llu/%llu\n",
            (unsigned long long)directional_shadow_draw_calls[0],
            (unsigned long long)directional_shadow_draw_calls[1],
            (unsigned long long)directional_shadow_draw_calls[2],
            (unsigned long long)point_shadow_draw_calls[0],
            (unsigned long long)point_shadow_draw_calls[1],
            (unsigned long long)point_shadow_draw_calls[2]);
        stage = "directional and point shadow passes draw only enabled material regions";
        goto cleanup;
    }

    stage = "reject unresolved referenced material without changing authored ownership";
    if (henka_authoring_mesh_create(&missing_desc, &missing_source) != HENKA_SUCCESS ||
        missing_source == NULL ||
        henka_authoring_mesh_add_vertex(
            missing_source, (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f}, 0U, &missing_vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            missing_source, (henka_vec3){1.0f, 0.0f, 0.0f},
            (henka_vec2){1.0f, 0.0f}, 0U, &missing_vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            missing_source, (henka_vec3){0.0f, 1.0f, 0.0f},
            (henka_vec2){0.0f, 1.0f}, 0U, &missing_vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            missing_source, missing_vertices, 3U, 41U, false, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_material_slot(
            missing_source, "materials/missing/gold.material", &missing_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_region_material_slot(
            missing_source, 41U, missing_slot) != HENKA_SUCCESS ||
        henka_mesh_create_from_authoring_mesh(engine, missing_source, &missing_mesh) != HENKA_ERROR_UNKNOWN ||
        missing_mesh != NULL ||
        henka_authoring_mesh_get_region_material_slot(
            missing_source, 41U, &observed_slot) != HENKA_SUCCESS ||
        observed_slot != missing_slot)
    {
        goto cleanup;
    }
    passed = true;

cleanup:
    (void)remove(capture_path);
    (void)remove(authoring_path);
    if (frame_started)
    {
        (void)henka_renderer_abort_frame(engine->renderer);
    }
    henka_mesh_destroy(missing_mesh);
    henka_scene_destroy(scene);
    henka_mesh_destroy(mesh);
    henka_authoring_mesh_destroy(missing_source);
    henka_authoring_mesh_destroy(reopened_source);
    henka_authoring_mesh_destroy(source);
    henka_engine_destroy(engine);
    if (!passed)
    {
        fprintf(stderr, "multi-region runtime material test failed at: %s\n", stage);
        ++g_henka_test_failures;
    }
}

static void henka_test_mesh_creation_preserves_nonempty_output(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_mesh* mesh = NULL;
    henka_mesh* original = NULL;
    bool passed = true;

    config.application_name = "Henka Mesh Output Ownership Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_mesh_create_cube(engine, &mesh) != HENKA_SUCCESS)
    {
        passed = false;
        goto cleanup;
    }
    original = mesh;

    if (henka_mesh_create_cube(engine, &mesh) != HENKA_ERROR_INVALID_ARGUMENT ||
        mesh != original ||
        henka_mesh_create_from_model_data(engine, NULL, &mesh) != HENKA_ERROR_INVALID_ARGUMENT ||
        mesh != original ||
        henka_mesh_create_from_obj(engine, NULL, &mesh) != HENKA_ERROR_INVALID_ARGUMENT ||
        mesh != original ||
        henka_mesh_create_from_gltf(engine, NULL, &mesh) != HENKA_ERROR_INVALID_ARGUMENT ||
        mesh != original)
    {
        passed = false;
    }

cleanup:
    if (mesh != NULL && mesh != original)
    {
        henka_mesh_destroy(mesh);
    }
    if (original != NULL)
    {
        henka_mesh_destroy(original);
    }
    henka_engine_destroy(engine);
    if (!passed)
    {
        fprintf(stderr, "mesh creation must reject a non-empty output slot\n");
        ++g_henka_test_failures;
    }
}

static void henka_test_loose_authoring_renderer_bridge(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_authoring_mesh* source = NULL;
    henka_authoring_mesh_desc desc = {4U, 2U, 1U, 4U};
    henka_authoring_vertex_id first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge = HENKA_AUTHORING_INVALID_ID;
    henka_mesh* mesh = NULL;

    config.application_name = "Henka Loose Authoring Renderer Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){-1.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U, &first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U, &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, first, second, false, &edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(edge != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(henka_mesh_create_from_authoring_mesh(engine, source, &mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(mesh != NULL && mesh->primitive == HENKA_MESH_PRIMITIVE_LINES);
    henka_mesh_destroy(mesh);
    mesh = NULL;
    henka_authoring_mesh_destroy(source);
    source = NULL;

    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
        source, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.5f, 0.5f}, 0U, &first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_mesh_create_from_authoring_mesh(engine, source, &mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(mesh != NULL && mesh->primitive == HENKA_MESH_PRIMITIVE_POINTS);
    henka_mesh_destroy(mesh);
    henka_authoring_mesh_destroy(source);
    henka_engine_destroy(engine);
}

static void henka_test_mixed_loose_authoring_renderer_bridge(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_authoring_mesh* source = NULL;
    henka_authoring_mesh_desc desc = {12U, 8U, 4U, 4U};
    henka_authoring_vertex_id removed=HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id vertices[6];
    henka_authoring_vertex_id face_vertices[] = {1U, 2U, 3U};
    henka_authoring_edge_id edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id face = HENKA_AUTHORING_INVALID_ID;
    henka_mesh* mesh = NULL;

    config.application_name = "Henka Mixed Loose Authoring Renderer Bridge Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_create(&desc, &source) == HENKA_SUCCESS);
    /* Leave an actual hole before all retained vertices. Opaque logical IDs
     * must not be confused with physical slots during classification. */
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(source,(henka_vec3){99,99,99},
        (henka_vec2){0,0},0U,&removed)==HENKA_SUCCESS);
    for (size_t index = 0U; index < 6U; ++index)
    {
        HENKA_TEST_ASSERT(henka_authoring_mesh_add_vertex(
            source,
            index == 0U ? (henka_vec3){0.0f, 0.0f, 0.0f} :
                index == 1U ? (henka_vec3){1.0f, 0.0f, 0.0f} :
                index == 2U ? (henka_vec3){0.0f, 1.0f, 0.0f} :
                (henka_vec3){(float)index, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f},
            0U,
                &vertices[index]) == HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_authoring_mesh_remove_vertex(source,removed)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_validate(source));
    face_vertices[0] = vertices[0];
    face_vertices[1] = vertices[1];
    face_vertices[2] = vertices[2];
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_face(
        source, face_vertices, 3U, 0U, true, &face) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_authoring_mesh_add_edge(
        source, vertices[3], vertices[4], false, &edge) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(edge != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(face != HENKA_AUTHORING_INVALID_ID);
    HENKA_TEST_ASSERT(henka_mesh_create_from_authoring_mesh(engine, source, &mesh) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(mesh != NULL && mesh->part_count == 3U);
    HENKA_TEST_ASSERT(mesh->parts[0].primitive == HENKA_MESH_PRIMITIVE_TRIANGLES);
    HENKA_TEST_ASSERT(mesh->parts[1].primitive == HENKA_MESH_PRIMITIVE_LINES);
    HENKA_TEST_ASSERT(mesh->parts[2].primitive == HENKA_MESH_PRIMITIVE_POINTS);
    HENKA_TEST_ASSERT(mesh->parts[0].index_count == 3);
    HENKA_TEST_ASSERT(mesh->parts[1].index_count == 2);
    HENKA_TEST_ASSERT(mesh->parts[2].index_count == 1);
    henka_mesh_destroy(mesh);
    henka_authoring_mesh_destroy(source);
    henka_engine_destroy(engine);
}

static void henka_test_gltf_mixed_normal_primitives_preserve_imported_normals(void)
{
    static const char* mixed_normals_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAgD8"
        "AAAAAAAAAAAAAgD8AAAAAAAAAAAAAgD8AAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":72}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36},"
        "{\"buffer\":0,\"byteOffset\":36,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":["
        "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1}},"
        "{\"attributes\":{\"POSITION\":0}}]}]}";
    henka_model_data model;

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        mixed_normals_gltf,
        strlen(mixed_normals_gltf),
        "mixed-normal-primitives.gltf",
        &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 6U);
    HENKA_TEST_ASSERT(model.index_count == 6U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].normal.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].normal.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].normal.z, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[3].normal.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[3].normal.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[3].normal.z, 1.0f, 0.0001f);
    henka_model_data_destroy(&model);
}

static void henka_test_gltf_scene_import(void)
{
    static const char* scene_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"materials\":[{\"name\":\"Scene Material\",\"pbrMetallicRoughness\":{\"metallicFactor\":0.7},"
        "\"extensions\":{\"KHR_materials_volume\":{\"thicknessFactor\":0.6,\"attenuationDistance\":2.5,\"attenuationColor\":[0.7,0.8,0.9]}}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0},"
        "{\"attributes\":{\"POSITION\":0},\"material\":0}]}],"
        "\"cameras\":[{\"name\":\"Main Camera\",\"type\":\"perspective\",\"perspective\":{\"yfov\":1.0,\"znear\":0.1,\"zfar\":100.0}}],"
        "\"extensions\":{\"KHR_lights_punctual\":{\"lights\":[{\"name\":\"Key\",\"type\":\"point\",\"intensity\":2.0}]}},"
        "\"nodes\":[{\"name\":\"Root\",\"mesh\":0,\"camera\":0,\"children\":[1],\"extensions\":{\"KHR_lights_punctual\":{\"light\":0}}},"
        "{\"name\":\"Child\",\"mesh\":0,\"translation\":[2.0,0.0,0.0]}],"
        "\"scenes\":[{\"nodes\":[0]}],\"scene\":0}";
    static const char* matrix_scene_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
        "\"nodes\":[{\"name\":\"Matrix Root\",\"mesh\":0,\"matrix\":["
        "1.4142135,1.4142135,0.0,0.0,-1.0606602,1.0606602,0.0,0.0,"
        "0.0,0.0,3.0,0.0,4.0,5.0,6.0,1.0]}],"
        "\"scenes\":[{\"nodes\":[0]},{\"nodes\":[0]}],\"scene\":1}";
    static const char* camera_only_scene_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"cameras\":[{\"name\":\"Preview Camera\",\"type\":\"perspective\","
        "\"perspective\":{\"yfov\":0.8,\"aspectRatio\":1.5,\"znear\":0.1,\"zfar\":50.0}}],"
        "\"nodes\":[{\"name\":\"Camera Node\",\"camera\":0}],"
        "\"scenes\":[{\"nodes\":[0]}]}";
    static const char* zero_range_scene_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"extensions\":{\"KHR_lights_punctual\":{\"lights\":["
        "{\"type\":\"point\",\"range\":0.0}]}},"
        "\"nodes\":[{\"extensions\":{\"KHR_lights_punctual\":{\"light\":0}}}],"
        "\"scenes\":[{\"nodes\":[0]}]}";
    static const char* unrepresentable_orthographic_scene_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"cameras\":[{\"name\":\"Oversized Camera\",\"type\":\"orthographic\","
        "\"orthographic\":{\"xmag\":1.0,\"ymag\":2.0e38,\"znear\":0.1,\"zfar\":50.0}}],"
        "\"nodes\":[{\"name\":\"Camera Node\",\"camera\":0}],"
        "\"scenes\":[{\"nodes\":[0]}]}";
    henka_model_scene_data scene;
    char* invalid_scene;
    char* selected_roots;
    char* root_value;
    char* zfar_value;
    char* light_intensity_value;
    char* node_camera_value;
    size_t scene_length;
    size_t allocations_before_scene;

    allocations_before_scene = henka_memory_get_allocation_count();
    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        scene_gltf, strlen(scene_gltf), "scene.gltf", &scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.primitive_count == 2U);
    HENKA_TEST_ASSERT(scene.primitives[0].material_index == 0);
    HENKA_TEST_ASSERT(scene.primitives[1].material_index == 0);
    HENKA_TEST_ASSERT(scene.material_count == 1U);
    HENKA_TEST_ASSERT(scene.material_present[0]);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.materials[0].material.thickness, 0.6f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.materials[0].material.attenuation_distance, 2.5f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.materials[0].material.attenuation_color.z, 0.9f, 0.0001f);
    HENKA_TEST_ASSERT(scene.node_count == 2U);
    HENKA_TEST_ASSERT(scene.nodes[1].parent_index == 0);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.nodes[1].world_matrix.m[12], 2.0f, 0.0001f);
    HENKA_TEST_ASSERT(scene.scene_count == 1U);
    HENKA_TEST_ASSERT(scene.active_scene_index == 0U);
    HENKA_TEST_ASSERT(scene.scene_root_counts[0] == 1U);
    HENKA_TEST_ASSERT(scene.camera_count == 1U);
    HENKA_TEST_ASSERT(scene.cameras[0].camera.projection_mode == HENKA_CAMERA_PROJECTION_PERSPECTIVE);
    HENKA_TEST_ASSERT(scene.light_count == 1U);
    HENKA_TEST_ASSERT(scene.lights[0].type == HENKA_MODEL_SCENE_LIGHT_POINT);
    henka_model_scene_data_destroy(&scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before_scene);

    allocations_before_scene = henka_memory_get_allocation_count();
    scene_length = strlen(scene_gltf);
    invalid_scene = henka_malloc(scene_length + 1U);
    HENKA_TEST_ASSERT(invalid_scene != NULL);
    memcpy(invalid_scene, scene_gltf, scene_length + 1U);
    zfar_value = strstr(invalid_scene, "\"zfar\":100.0");
    HENKA_TEST_ASSERT(zfar_value != NULL);
    zfar_value[strlen("\"zfar\":")] = '0';
    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        invalid_scene, scene_length, "invalid-camera.gltf", &scene) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.node_count == 0U);
    henka_model_scene_data_destroy(&scene);
    henka_free(invalid_scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before_scene);

    allocations_before_scene = henka_memory_get_allocation_count();
    invalid_scene = henka_malloc(scene_length + 1U);
    HENKA_TEST_ASSERT(invalid_scene != NULL);
    memcpy(invalid_scene, scene_gltf, scene_length + 1U);
    light_intensity_value = strstr(invalid_scene, "\"intensity\":2.0");
    HENKA_TEST_ASSERT(light_intensity_value != NULL);
    light_intensity_value[strlen("\"intensity\":")] = 'n';
    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        invalid_scene, scene_length, "invalid-light.gltf", &scene) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.node_count == 0U);
    henka_model_scene_data_destroy(&scene);
    henka_free(invalid_scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before_scene);

    allocations_before_scene = henka_memory_get_allocation_count();
    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        zero_range_scene_gltf, strlen(zero_range_scene_gltf), "zero-range-light.gltf", &scene) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.node_count == 0U);
    HENKA_TEST_ASSERT(scene.light_count == 0U);
    henka_model_scene_data_destroy(&scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before_scene);

    allocations_before_scene = henka_memory_get_allocation_count();
    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        unrepresentable_orthographic_scene_gltf,
        strlen(unrepresentable_orthographic_scene_gltf),
        "unrepresentable-orthographic.gltf",
        &scene) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.camera_count == 0U);
    HENKA_TEST_ASSERT(scene.node_count == 0U);
    henka_model_scene_data_destroy(&scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before_scene);

    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        matrix_scene_gltf, strlen(matrix_scene_gltf), "matrix-scene.gltf", &scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.scene_count == 2U);
    HENKA_TEST_ASSERT(scene.active_scene_index == 1U);
    HENKA_TEST_ASSERT(henka_model_scene_data_set_active_scene(&scene, 2U) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.active_scene_index == 1U);
    HENKA_TEST_ASSERT(henka_model_scene_data_set_active_scene(&scene, 0U) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.active_scene_index == 0U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.nodes[0].local_transform.position.x, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.nodes[0].local_transform.position.y, 5.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.nodes[0].local_transform.position.z, 6.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.nodes[0].local_transform.scale.x, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.nodes[0].local_transform.scale.y, 1.5f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(scene.nodes[0].local_transform.scale.z, 3.0f, 0.0001f);
    {
        henka_mat4 reconstructed = henka_transform_to_mat4(scene.nodes[0].local_transform);
        size_t matrix_index;
        for (matrix_index = 0U; matrix_index < 16U; ++matrix_index)
            HENKA_TEST_ASSERT_FLOAT_CLOSE(
                reconstructed.m[matrix_index], scene.nodes[0].local_matrix.m[matrix_index], 0.0002f);
    }
    henka_model_scene_data_destroy(&scene);

    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        camera_only_scene_gltf, strlen(camera_only_scene_gltf), "camera-only.gltf", &scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.primitive_count == 0U);
    HENKA_TEST_ASSERT(scene.camera_count == 1U);
    HENKA_TEST_ASSERT(scene.node_count == 1U);
    HENKA_TEST_ASSERT(scene.nodes[0].camera_index == 0);
    HENKA_TEST_ASSERT(scene.scene_count == 1U);
    HENKA_TEST_ASSERT(scene.scene_root_counts[0] == 1U);
    henka_model_scene_data_destroy(&scene);

    allocations_before_scene = henka_memory_get_allocation_count();
    invalid_scene = henka_malloc(strlen(camera_only_scene_gltf) + 1U);
    HENKA_TEST_ASSERT(invalid_scene != NULL);
    memcpy(invalid_scene, camera_only_scene_gltf, strlen(camera_only_scene_gltf) + 1U);
    node_camera_value = strstr(invalid_scene, "\"camera\":0");
    HENKA_TEST_ASSERT(node_camera_value != NULL);
    node_camera_value[strlen("\"camera\":")] = '-';
    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        invalid_scene, strlen(camera_only_scene_gltf), "invalid-node.gltf", &scene) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.node_count == 0U);
    henka_model_scene_data_destroy(&scene);
    henka_free(invalid_scene);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == allocations_before_scene);

    scene_length = strlen(scene_gltf);
    invalid_scene = henka_malloc(scene_length + 1U);
    HENKA_TEST_ASSERT(invalid_scene != NULL);
    memcpy(invalid_scene, scene_gltf, scene_length + 1U);
    selected_roots = strstr(invalid_scene, "\"scenes\":[{\"nodes\":[0]}");
    HENKA_TEST_ASSERT(selected_roots != NULL);
    root_value = strstr(selected_roots, "[0]");
    HENKA_TEST_ASSERT(root_value != NULL);
    root_value[1] = '1';
    memset(&scene, 0, sizeof(scene));
    HENKA_TEST_ASSERT(henka_model_scene_data_load_gltf_from_memory(
        invalid_scene, scene_length, "scene-child-root.gltf", &scene) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(scene.node_count == 0U);
    henka_model_scene_data_destroy(&scene);
    henka_free(invalid_scene);
}

static void henka_test_obj_projected_segment_intersection_scale(void)
{
    const henka_model_vertex a = {.position = {-0.00018f, 0.0f, 0.0f}};
    const henka_model_vertex b = {.position = {0.00018f, 0.0f, 0.0f}};
    const henka_model_vertex c = {.position = {0.0f, -0.00018f, 0.0f}};
    const henka_model_vertex d = {.position = {0.0f, 0.00018f, 0.0f}};
    const henka_model_vertex e = {.position = {-0.00018f, 0.001f, 0.0f}};
    const henka_model_vertex f = {.position = {0.00018f, 0.001f, 0.0f}};

    HENKA_TEST_ASSERT(
        henka_obj_projected_segments_intersect(&a, &b, &c, &d, 2));
    HENKA_TEST_ASSERT(
        !henka_obj_projected_segments_intersect(&a, &b, &e, &f, 2));
}

static void henka_test_gltf_triangle_strip_and_fan_import(void)
{
    static const char* triangle_strip =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAACAPwAAgD8AAAAAAAECAw==\",\"byteLength\":52}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":48,\"byteLength\":4}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5121,\"count\":4,\"type\":\"SCALAR\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"mode\":5}]}]}";
    static const char* triangle_fan =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAACAPwAAgD8AAAAAAAAAAAAAgD8AAAAAAAECAw==\",\"byteLength\":52}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":48,\"byteLength\":4}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5121,\"count\":4,\"type\":\"SCALAR\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"mode\":6}]}]}";
    static const char* short_triangle_strip =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAACAPwAAgD8AAAAAAAECAw==\",\"byteLength\":52}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":48,\"byteLength\":2}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5121,\"count\":2,\"type\":\"SCALAR\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"mode\":5}]}]}";
    static const char* out_of_range_index_accessor =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":99,\"mode\":4}]}]}";
    static const char* unsupported_line_strip =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAACAPwAAgD8AAAAAAAECAw==\",\"byteLength\":52}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":48,\"byteLength\":4}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5121,\"count\":4,\"type\":\"SCALAR\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"mode\":3}]}]}";
    henka_model_data model;

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        triangle_strip, strlen(triangle_strip), "triangle-strip.gltf", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 6U && model.index_count == 6U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].position.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[1].position.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[2].position.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[3].position.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[4].position.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[5].position.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(model.vertices[0].normal.z > 0.99f);
    HENKA_TEST_ASSERT(model.vertices[3].normal.z > 0.99f);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        triangle_fan, strlen(triangle_fan), "triangle-fan.gltf", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 6U && model.index_count == 6U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].position.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[3].position.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[5].position.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(model.vertices[0].normal.z > 0.99f);
    HENKA_TEST_ASSERT(model.vertices[3].normal.z > 0.99f);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        short_triangle_strip,
        strlen(short_triangle_strip),
        "short-triangle-strip.gltf",
        &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        out_of_range_index_accessor,
        strlen(out_of_range_index_accessor),
        "out-of-range-index-accessor.gltf",
        &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        unsupported_line_strip,
        strlen(unsupported_line_strip),
        "unsupported-line-strip.gltf",
        &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);
}

/* Preserve the production material contract but compile without the explicit
 * native extension opt-in. This simulates a four-light legacy material. */
static bool henka_test_write_legacy_light_shader(const char* path,const char* capability_marker)
{
    FILE* file=NULL;
    char* source=NULL;
    bool ok=false;
    long length=0;
#if defined(_WIN32)
    if(fopen_s(&file,"assets/shaders/basic_lit.frag","rb")!=0)return false;
#else
    file=fopen("assets/shaders/basic_lit.frag","rb");
#endif
    if(!file)return false;
    if(fseek(file,0,SEEK_END)!=0||(length=ftell(file))<=0||fseek(file,0,SEEK_SET)!=0)goto done;
    source=henka_malloc((size_t)length+1U);
    if(!source||fread(source,1U,(size_t)length,file)!=(size_t)length)goto done;
    source[length]='\0';
    char* marker=strstr(source,capability_marker);
    if(!marker)goto done;
    /* A tab is equivalent GLSL whitespace but not the explicit opt-in. */
    marker[7]='\t';
    ok=henka_test_write_file(path,source,(size_t)length);
done:
    henka_free(source);
    fclose(file);
    return ok;
}

/* Actual native wall samples exercise opt-in angular profile without changing
 * ordinary point/circular illumination or the extended light slot ABI. */
static void henka_test_spot_cutoff_pixels(void)
{
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_mesh* mesh=NULL;
    henka_shader* shader=NULL;
    henka_shader* legacy=NULL;
    henka_entity entity=HENKA_INVALID_ENTITY;
    henka_material material=henka_material_default();
    henka_scene_render_settings settings={0};
    henka_scene_environment_desc environment={0};
    henka_camera camera=henka_camera_create_orthographic(4.8f,4.0f/3.0f,0.1f,100.0f);
    henka_scene_light_desc light={HENKA_SCENE_LIGHT_SPOT,{0,0,0},{0,0,-1},{1,1,1},100,10,.85f,.65f,true,{0}};
    henka_scene_light_desc dummy={HENKA_SCENE_LIGHT_POINT,{0,0,0},{0,0,-1},{1,1,1},0,10,1,.5f,true,{0}};
    const unsigned coords[4][2]={{160,70},{160,170},{110,120},{210,120}};
    unsigned char rgb[5][4][3]={{{0}}};
    float values[5][4]={{0}};
    uint32_t id=UINT32_MAX,dummy_id=UINT32_MAX;
    const char* capture="build/test_tmp/spot-cutoff-wall.bmp";
    const char* legacy_path="build/test_tmp/spot-cutoff-legacy.frag";
    const char* stage="create";
    bool frame=false,passed=false;
    const size_t before=henka_memory_get_allocation_count();
    config.application_name="Henka native angular spot cutoff";
    config.window_width=320;config.window_height=240;config.asset_base_path=".";
    config.window_start_hidden=true;
    if(henka_engine_create(&config,&engine)!=HENKA_SUCCESS ||
       henka_assets_load_shader(henka_engine_get_asset_manager(engine),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)!=HENKA_SUCCESS ||
       henka_scene_create(&scene)!=HENKA_SUCCESS ||
       henka_mesh_create_cube(engine,&mesh)!=HENKA_SUCCESS)goto done;
    material.shader=shader;material.base_color=(henka_vec4){1,1,1,1};
    material.use_lighting=true;material.cast_shadows=false;material.receive_shadows=false;
    material.metallic=0.0f;material.roughness=.7f;
    entity=henka_scene_create_entity_named(scene,"Optical wall");
    henka_transform wall=henka_transform_identity();
    wall.position.z=-3.0f;wall.scale=(henka_vec3){4.0f,4.0f,.1f};
    camera.position=(henka_vec3){0,0,5};
    stage="scene configuration";
    if(entity==HENKA_INVALID_ENTITY||!henka_camera_look_at(&camera,(henka_vec3){0,0,-3})||
       henka_scene_set_camera(scene,&camera)!=HENKA_SUCCESS||
       henka_scene_set_entity_transform(scene,entity,wall)!=HENKA_SUCCESS||
       henka_scene_set_entity_mesh(scene,entity,mesh)!=HENKA_SUCCESS||
       henka_scene_set_entity_material(scene,entity,material)!=HENKA_SUCCESS||
       henka_scene_get_render_settings(scene,&settings)!=HENKA_SUCCESS||
       henka_scene_get_environment(scene,&environment)!=HENKA_SUCCESS)goto done;
    settings.light_intensity=0;settings.ambient_color=(henka_vec3){0,0,0};
    environment.intensity=0;environment.sun.intensity=0;environment.moon.intensity=0;
    if(henka_scene_set_render_settings(scene,settings)!=HENKA_SUCCESS||
       henka_scene_set_environment(scene,environment)!=HENKA_SUCCESS||
       henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)!=HENKA_SUCCESS||
       henka_scene_add_light(scene,light,&id)!=HENKA_SUCCESS||id!=0)goto done;
    for(size_t pass=0;pass<5;++pass)
    {
        stage="profile mutation";
        if(pass==1U)light.upper_cutoff=(henka_scene_spot_cutoff){true,{0,1,0},-.05f,.05f};
        if(pass==2U)light.upper_cutoff.up=(henka_vec3){1,0,0};
        if(pass==3U)
        {
            if(henka_scene_remove_light(scene,id)!=HENKA_SUCCESS)goto done;
            for(uint32_t i=0;i<4;++i)if(henka_scene_add_light(scene,dummy,&dummy_id)!=HENKA_SUCCESS||dummy_id!=i)goto done;
            light.upper_cutoff.up=(henka_vec3){0,1,0};
            if(henka_scene_add_light(scene,light,&id)!=HENKA_SUCCESS||id!=4)goto done;
        }
        if(pass==4U)light.upper_cutoff=(henka_scene_spot_cutoff){0};
        if(pass!=0U && pass!=3U && henka_scene_update_light(scene,id,light)!=HENKA_SUCCESS)goto done;
        for(size_t sample=0;sample<3;++sample)
        {
            stage="draw optical wall";
            if(sample==2U&&henka_engine_request_frame_capture(engine,capture)!=HENKA_SUCCESS)goto done;
            if(henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
            frame=true;henka_renderer_clear_frame(engine->renderer);
            if(henka_renderer_draw_scene(engine->renderer,scene)!=HENKA_SUCCESS)goto done;
            if(henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
            frame=false;
        }
        stage="actual wall pixels";
        for(size_t i=0;i<4;++i)
        {
            if(!henka_test_read_bmp_pixel_rgb(capture,coords[i][0],coords[i][1],rgb[pass][i]))goto done;
            values[pass][i]=((float)rgb[pass][i][0]+(float)rgb[pass][i][1]+(float)rgb[pass][i][2])/3.0f;
        }
        fprintf(stderr,"spot cutoff pass %zu top %.1f bottom %.1f left %.1f right %.1f\n",
            pass,values[pass][0],values[pass][1],values[pass][2],values[pass][3]);
    }
    stage="independent optical angular holdouts";
    if(values[0][0]<40||values[0][1]<40||values[0][2]<40||values[0][3]<40||
       values[1][0]>values[0][0]*.25f||fabsf(values[1][1]-values[0][1])>3.0f||
       values[2][3]>values[0][3]*.25f||fabsf(values[2][2]-values[0][2])>3.0f||
       fabsf(values[3][0]-values[1][0])>3.0f||fabsf(values[3][1]-values[1][1])>3.0f||
       fabsf(values[4][0]-values[0][0])>3.0f||fabsf(values[4][1]-values[0][1])>3.0f)goto done;
    stage="custom material without profile contract must reject";
    if(!henka_test_write_legacy_light_shader(legacy_path,"#ifndef HENKA_SPOT_CUTOFF_CAPACITY")||
       henka_assets_load_shader(henka_engine_get_asset_manager(engine),"assets/shaders/basic_lit.vert",legacy_path,&legacy)!=HENKA_SUCCESS)goto done;
    light.upper_cutoff=(henka_scene_spot_cutoff){true,{0,1,0},-.05f,.05f};
    material.shader=legacy;
    if(henka_scene_update_light(scene,id,light)!=HENKA_SUCCESS||
       henka_scene_set_entity_material(scene,entity,material)!=HENKA_SUCCESS||
       henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=true;henka_renderer_clear_frame(engine->renderer);
    if(henka_renderer_draw_scene(engine->renderer,scene)!=HENKA_ERROR_LIMIT)goto done;
    if(henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=false;
    stage="native profile retained and rendering recovers";
    henka_scene_light_desc retained={0};
    material.shader=shader;
    if(henka_scene_get_light(scene,id,&retained)!=HENKA_SUCCESS||
       !retained.upper_cutoff.enabled||retained.upper_cutoff.fade_end_radians!=.05f||
       henka_scene_set_entity_material(scene,entity,material)!=HENKA_SUCCESS||
       henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=true;henka_renderer_clear_frame(engine->renderer);
    if(henka_renderer_draw_scene(engine->renderer,scene)!=HENKA_SUCCESS)goto done;
    if(henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=false;passed=true;
done:
    if(!passed)fprintf(stderr,"spot cutoff native wall failed: %s\n",stage);
    if(frame)(void)henka_renderer_end_frame(engine->renderer);
    if(scene)henka_scene_destroy(scene);
    if(mesh)henka_mesh_destroy(mesh);
    if(engine)henka_engine_destroy(engine);
    (void)remove(capture);(void)remove(legacy_path);
    HENKA_TEST_ASSERT(passed);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==before);
}

static void henka_test_extended_local_light_pixels(void)
{
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_mesh* mesh=NULL;
    henka_shader* shader=NULL;
    henka_shader* legacy=NULL;
    henka_entity entity=HENKA_INVALID_ENTITY;
    henka_material material=henka_material_default();
    henka_scene_render_settings settings={0};
    henka_scene_environment_desc environment={0};
    henka_camera camera=henka_camera_create_perspective(60.0f*HENKA_DEG_TO_RAD,4.0f/3.0f,0.1f,100.0f);
    henka_scene_light_desc light={HENKA_SCENE_LIGHT_POINT,{0.0f,0.0f,2.5f},{0.0f,0.0f,-1.0f},{1.0f,0.0f,0.0f},0.0f,10.0f,1.0f,0.5f,true, {0}};
    uint32_t ids[6]={0U};
    unsigned char pixels[4][3]={{0U}};
    henka_scene_light_entry* excess=NULL;
    const char* capture="build/test_tmp/extended-local-light.bmp";
    const char* legacy_path="build/test_tmp/extended-light-legacy.frag";
    const char* stage="create";
    bool frame=false,passed=false;
    const size_t before=henka_memory_get_allocation_count();
    config.application_name="Henka extended local light render test";
    config.window_width=320;config.window_height=240;config.asset_base_path=".";
    if(henka_engine_create(&config,&engine)!=HENKA_SUCCESS ||
       henka_assets_load_shader(henka_engine_get_asset_manager(engine),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)!=HENKA_SUCCESS ||
       henka_scene_create(&scene)!=HENKA_SUCCESS || henka_mesh_create_cube(engine,&mesh)!=HENKA_SUCCESS)goto done;
    material.shader=shader;material.base_color=(henka_vec4){1,1,1,1};
    material.use_lighting=true;material.cast_shadows=false;material.receive_shadows=false;
    material.metallic=0.0f;material.roughness=0.6f;
    entity=henka_scene_create_entity_named(scene,"Light witness");
    camera.position=(henka_vec3){0,0,4};
    stage="scene configuration";
    if(entity==HENKA_INVALID_ENTITY||!henka_camera_look_at(&camera,(henka_vec3){0,0,0})||
       henka_scene_set_camera(scene,&camera)!=HENKA_SUCCESS||
       henka_scene_set_entity_mesh(scene,entity,mesh)!=HENKA_SUCCESS||
       henka_scene_set_entity_material(scene,entity,material)!=HENKA_SUCCESS||
       henka_scene_get_render_settings(scene,&settings)!=HENKA_SUCCESS||
       henka_scene_get_environment(scene,&environment)!=HENKA_SUCCESS)goto done;
    settings.light_intensity=0;settings.ambient_color=(henka_vec3){0,0,0};
    environment.intensity=0;environment.sun.intensity=0;environment.moon.intensity=0;
    stage="zero ambient and directional source";
    if(henka_scene_set_render_settings(scene,settings)!=HENKA_SUCCESS||
       henka_scene_set_environment(scene,environment)!=HENKA_SUCCESS||
       henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)!=HENKA_SUCCESS)goto done;
    stage="stable slots";
    for(size_t i=0;i<6;i++)if(henka_scene_add_light(scene,light,&ids[i])!=HENKA_SUCCESS||ids[i]!=i)goto done;
    for(size_t pass=0;pass<4;pass++){
        stage="light mutations";
        if(pass==1U){light.intensity=20;if(henka_scene_update_light(scene,ids[4],light)!=HENKA_SUCCESS)goto done;}
        if(pass==2U){light.color=(henka_vec3){0,0,1};if(henka_scene_update_light(scene,ids[5],light)!=HENKA_SUCCESS)goto done;}
        if(pass==3U){light.enabled=false;if(henka_scene_update_light(scene,ids[4],light)!=HENKA_SUCCESS||henka_scene_update_light(scene,ids[5],light)!=HENKA_SUCCESS)goto done;}
        for(size_t sample=0;sample<2;sample++){
            stage="draw exact scene";
            if(sample==1U&&henka_engine_request_frame_capture(engine,capture)!=HENKA_SUCCESS)goto done;
            if(henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
            frame=true;henka_renderer_clear_frame(engine->renderer);
            if(henka_renderer_draw_scene(engine->renderer,scene)!=HENKA_SUCCESS)goto done;
            if(henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
            frame=false;
        }
        stage="read actual pixel";
        if(!henka_test_read_bmp_pixel_rgb(capture,160U,120U,pixels[pass]))goto done;
    }
    fprintf(stderr,"extended local light actual RGB: baseline %u,%u,%u; fifth %u,%u,%u; sixth %u,%u,%u; disabled %u,%u,%u\n",
        pixels[0][0],pixels[0][1],pixels[0][2],pixels[1][0],pixels[1][1],pixels[1][2],
        pixels[2][0],pixels[2][1],pixels[2][2],pixels[3][0],pixels[3][1],pixels[3][2]);
    stage="distinct fifth and sixth contribution then disabled recovery";
    if(pixels[1][0]<pixels[0][0]+30U||pixels[1][0]<pixels[1][2]+30U||
       pixels[2][2]<pixels[1][2]+30U||abs((int)pixels[3][0]-(int)pixels[0][0])>5||
       abs((int)pixels[3][2]-(int)pixels[0][2])>5)goto done;
    stage="shadow owner beyond inline slots";
    for(size_t i=0;i<4;i++){
        light.type=HENKA_SCENE_LIGHT_SPOT;light.enabled=true;light.intensity=0;
        if(henka_scene_update_light(scene,ids[i],light)!=HENKA_SUCCESS)goto done;
    }
    light.type=HENKA_SCENE_LIGHT_POINT;light.enabled=true;light.intensity=20;
    if(henka_scene_update_light(scene,ids[4],light)!=HENKA_SUCCESS)goto done;
    material.cast_shadows=true;material.receive_shadows=true;
    if(henka_scene_set_entity_material(scene,entity,material)!=HENKA_SUCCESS||
       henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=true;henka_renderer_clear_frame(engine->renderer);
    if(henka_renderer_draw_scene(engine->renderer,scene)!=HENKA_SUCCESS)goto done;
    uint64_t point_draws=0;
    henka_opengl_renderer_get_shadow_draw_diagnostics(engine->renderer,NULL,&point_draws);
    if(henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=false;
    if(point_draws==0U)goto done;
    stage="measured hardware rejection keeps authoritative authored lights";
    GLint capacity_bytes=0;glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE,&capacity_bytes);
    if(capacity_bytes<64)goto done;
    const size_t excess_count=(size_t)capacity_bytes/64U+1U;
    excess=henka_malloc(excess_count*sizeof(*excess));
    if(!excess)goto done;
    for(size_t i=0;i<excess_count;i++){
        excess[i].index=(uint32_t)(i+4U);excess[i].light=light;
    }
    if(henka_scene_set_extended_lights(scene,excess,excess_count)!=HENKA_SUCCESS||
       henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=true;
    if(henka_renderer_draw_scene(engine->renderer,scene)!=HENKA_ERROR_LIMIT||
       henka_scene_get_light_count(scene)!=excess_count+4U||
       henka_renderer_abort_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=false;
    stage="recover from refusal without discarding scene data automatically";
    if(henka_scene_set_extended_lights(scene,excess,1U)!=HENKA_SUCCESS||
       henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=true;henka_renderer_clear_frame(engine->renderer);
    if(henka_renderer_draw_scene(engine->renderer,scene)!=HENKA_SUCCESS||
       henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=false;
    stage="legacy shader rejects overflow rather than silently omitting authored light";
    if(!henka_test_write_legacy_light_shader(legacy_path,"#ifndef HENKA_EXTENDED_LIGHT_CAPACITY")||
       henka_assets_load_shader(henka_engine_get_asset_manager(engine),"assets/shaders/basic_lit.vert",legacy_path,&legacy)!=HENKA_SUCCESS)goto done;
    material.shader=legacy;
    if(henka_scene_set_entity_material(scene,entity,material)!=HENKA_SUCCESS||
       henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=true;
    if(henka_renderer_draw_scene(engine->renderer,scene)!=HENKA_ERROR_LIMIT||
       henka_scene_get_light_count(scene)!=5U||
       henka_renderer_abort_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=false;
    stage="legacy shader still renders four compact enabled lights";
    if(henka_scene_remove_light(scene,0U)!=HENKA_SUCCESS||
       henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=true;henka_renderer_clear_frame(engine->renderer);
    if(henka_renderer_draw_scene(engine->renderer,scene)!=HENKA_SUCCESS||
       henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS)goto done;
    frame=false;
    fprintf(stderr,"extended local light point shadow draws=%llu; measured capacity=%d bytes; explicit rejection + recovery PASS\n",
        (unsigned long long)point_draws,capacity_bytes);
    passed=true;
done:
    henka_free(excess);
    if(frame)(void)henka_renderer_abort_frame(engine->renderer);
    henka_scene_destroy(scene);henka_mesh_destroy(mesh);henka_engine_destroy(engine);
    (void)remove(capture);
    (void)remove(legacy_path);
    if(!passed)fprintf(stderr,"extended local light failed: %s\n",stage);
    HENKA_TEST_ASSERT(passed);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==before);
}

/* A real oblique point-lit receiver crosses the cube-face seam. Compare
 * the unchanged receiver against its own no-receive image, then enable
 * only the separate caster. A no-shadow workaround cannot pass the latter.
 * Near, tilted, mapped and grazing controls preserve ordinary rendering. */
static void henka_test_point_shadow_receiver_plane(void)
{
    const size_t before = henka_memory_get_allocation_count();
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_mesh* mesh = NULL;
    henka_shader* shader = NULL;
    henka_texture* normal = NULL;
    henka_scene_render_settings settings = {0};
    henka_scene_environment_desc environment = {0};
    henka_camera camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 4.0f / 3.0f, 0.1f, 100.0f);
    henka_material material = henka_material_default();
    henka_transform receiver_transform = henka_transform_identity();
    henka_transform caster_transform = henka_transform_identity();
    henka_texture_descriptor descriptor = henka_texture_descriptor_default_normal();
    const unsigned char normal_pixel[4] = {195U, 96U, 224U, 255U};
    henka_scene_light_desc light = {
        HENKA_SCENE_LIGHT_POINT, {-2.0f, 1.2f, 1.8f}, {0,0,-1},
        {1,1,1}, 8.0f, 12.0f, 1.0f, 0.5f, true, {0}};
    uint32_t light_id = 0U;
    henka_entity receiver = HENKA_INVALID_ENTITY;
    henka_entity caster = HENKA_INVALID_ENTITY;
    const char* captures[3] = {"build/test_tmp/point-receiver-reference.bmp",
        "build/test_tmp/point-receiver-self.bmp", "build/test_tmp/point-receiver-caster.bmp"};
    const char* stage = "create";
    bool frame = false, passed = false;
    config.application_name = "Henka point-shadow receiver plane";
    config.window_width = 320;
    config.window_height = 240;
    config.asset_base_path = ".";
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_assets_load_shader(henka_engine_get_asset_manager(engine),
            "assets/shaders/basic_lit.vert", "assets/shaders/basic_lit.frag", &shader) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_mesh_create_cube(engine, &mesh) != HENKA_SUCCESS ||
        henka_texture_create_from_rgba8_with_descriptor(
            engine, 1, 1, normal_pixel, &descriptor, &normal) != HENKA_SUCCESS ||
        henka_scene_get_render_settings(scene, &settings) != HENKA_SUCCESS ||
        henka_scene_get_environment(scene, &environment) != HENKA_SUCCESS) goto done;
    settings.light_intensity = 0;
    settings.ambient_color = (henka_vec3){0,0,0};
    environment.intensity = 0;
    environment.sun.intensity = 0;
    environment.moon.intensity = 0;
    camera.position = (henka_vec3){0,0,4};
    stage = "configure scene";
    if (!henka_camera_look_at(&camera, (henka_vec3){0,0,0}) ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        henka_scene_set_render_settings(scene, settings) != HENKA_SUCCESS ||
        henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        henka_engine_set_viewport_shading_mode(engine,
            HENKA_VIEWPORT_SHADING_RENDERED) != HENKA_SUCCESS) goto done;
    material.shader = shader;
    material.base_color = (henka_vec4){0.7f,0.7f,0.7f,1};
    material.use_lighting = true;
    material.cast_shadows = true;
    material.metallic = 0;
    material.roughness = 0.7f;
    receiver = henka_scene_create_entity_named(scene, "Receiver plane");
    caster = henka_scene_create_entity_named(scene, "Separate caster");
    receiver_transform.scale = (henka_vec3){4,3,0.03f};
    caster_transform.position = (henka_vec3){-0.4f,0.25f,0.65f};
    caster_transform.scale = (henka_vec3){0.4f,0.45f,0.4f};
    if (receiver == HENKA_INVALID_ENTITY || caster == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_mesh(scene, receiver, mesh) != HENKA_SUCCESS ||
        henka_scene_set_entity_mesh(scene, caster, mesh) != HENKA_SUCCESS ||
        henka_scene_set_entity_transform(scene, caster, caster_transform) != HENKA_SUCCESS ||
        henka_scene_add_light(scene, light, &light_id) != HENKA_SUCCESS) goto done;
    for (size_t scenario = 0U; scenario < 5U; ++scenario)
    {
        uint32_t self_errors = 0U, caster_pixels = 0U, reference_sum = 0U, samples = 0U;
        stage = "configure point receiver scenario";
        light.position = (henka_vec3){-2.0f,1.2f,1.8f};
        light.intensity = 8.0f;
        material.normal_texture = NULL;
        receiver_transform.rotation = henka_transform_identity().rotation;
        if (scenario == 1U || scenario == 3U)
        {
            /* Far oblique point source: x/z dominance changes inside the
             * sampled image, and offset radial taps used to self-shadow. */
            light.position = (henka_vec3){-5.0f,2.5f,5.0f};
            light.intensity = 28.0f;
        }
        if (scenario == 2U)
            receiver_transform.rotation = henka_quat_from_axis_angle((henka_vec3){0,1,0}, 0.35f);
        if (scenario == 3U)
        {
            material.normal_texture = normal;
            material.normal_scale = 1.0f;
        }
        if (scenario == 4U)
        {
            light.position = (henka_vec3){-3,0,0.24f};
            light.intensity = 14.0f;
        }
        if (henka_scene_update_light(scene, light_id, light) != HENKA_SUCCESS ||
            henka_scene_set_entity_transform(scene, receiver, receiver_transform) != HENKA_SUCCESS) goto done;
        for (size_t pass = 0U; pass < 3U; ++pass)
        {
            material.receive_shadows = pass != 0U;
            henka_material caster_material = material;
            caster_material.cast_shadows = pass == 2U;
            caster_material.receive_shadows = false;
            caster_material.normal_texture = NULL;
            stage = "draw point receiver and independent caster";
            if (henka_scene_set_entity_material(scene, receiver, material) != HENKA_SUCCESS ||
                henka_scene_set_entity_material(scene, caster, caster_material) != HENKA_SUCCESS) goto done;
            for (size_t sample = 0U; sample < 2U; ++sample)
            {
                uint64_t point_draws = 0U;
                if (sample == 1U && henka_engine_request_frame_capture(engine, captures[pass]) != HENKA_SUCCESS)
                    goto done;
                if (henka_renderer_begin_frame(engine->renderer) != HENKA_SUCCESS) goto done;
                frame = true;
                henka_renderer_clear_frame(engine->renderer);
                if (henka_renderer_draw_scene(engine->renderer, scene) != HENKA_SUCCESS) goto done;
                henka_opengl_renderer_get_shadow_draw_diagnostics(engine->renderer, NULL, &point_draws);
                if (point_draws == 0U || henka_renderer_end_frame(engine->renderer) != HENKA_SUCCESS) goto done;
                frame = false;
            }
        }
        stage = "read actual point-shadow pixels";
        for (uint32_t y = 65U; y < 175U; y += 5U)
        {
            for (uint32_t x = 85U; x < 235U; x += 5U)
            {
                unsigned char rgb[3][3] = {{0}};
                for (size_t pass = 0U; pass < 3U; ++pass)
                    if (!henka_test_read_bmp_pixel_rgb(captures[pass], x, y, rgb[pass])) goto done;
                if (abs((int)rgb[0][0] - (int)rgb[1][0]) > 3 ||
                    abs((int)rgb[0][1] - (int)rgb[1][1]) > 3 ||
                    abs((int)rgb[0][2] - (int)rgb[1][2]) > 3) ++self_errors;
                if ((int)rgb[1][0] - (int)rgb[2][0] > 10 ||
                    (int)rgb[1][1] - (int)rgb[2][1] > 10 ||
                    (int)rgb[1][2] - (int)rgb[2][2] > 10) ++caster_pixels;
                reference_sum += (uint32_t)rgb[0][0] + (uint32_t)rgb[0][1] + (uint32_t)rgb[0][2];
                ++samples;
            }
        }
        fprintf(stderr, "point receiver case %zu: sampled=%u self-error=%u caster-dark=%u reference-sum=%u\n",
            scenario, samples, self_errors, caster_pixels, reference_sum);
        stage = "preserve lit receiver and genuine caster shadow";
        if (samples == 0U || reference_sum < samples * 9U || caster_pixels == 0U) goto done;
        /* Deliberately broad tolerances permit pixel variation between GL
         * implementations, but reject widespread false plane shadow and
         * any implementation that merely suppresses the shadow comparison. */
        if (scenario == 1U &&
            (self_errors > samples / 10U || caster_pixels < samples / 40U)) goto done;
        if (scenario == 3U && self_errors > samples / 10U) goto done;
    }
    passed = true;
done:
    if (frame) (void)henka_renderer_abort_frame(engine->renderer);
    henka_scene_destroy(scene);
    henka_texture_destroy(normal);
    henka_mesh_destroy(mesh);
    henka_engine_destroy(engine);
    for (size_t pass = 0U; pass < 3U; ++pass) (void)remove(captures[pass]);
    if (!passed) fprintf(stderr, "point receiver plane failed: %s\n", stage);
    HENKA_TEST_ASSERT(passed);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == before);
}

/* Actual point shadow edge continuity: the original four hard comparison
 * bands caused large single-pixel steps even on a fixed, fully lit receiver.
 * Compare the exact same receiver with and without its separate caster,
 * retaining both real fully lit and fully blocked samples. */
static void henka_test_point_shadow_edge_filter(void)
{
    const size_t before = henka_memory_get_allocation_count();
    const char* capture[2] = {"build/test_tmp/point-filter-lit.bmp",
        "build/test_tmp/point-filter-shadow.bmp"};
    const char* stage = "create point filter witness";
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    henka_mesh* mesh = NULL;
    henka_shader* shader = NULL;
    henka_scene_render_settings settings;
    henka_scene_environment_desc environment;
    henka_camera camera = henka_camera_create_perspective(55.0f * HENKA_DEG_TO_RAD,
        960.0f / 540.0f, 0.1f, 100.0f);
    henka_material receiver_material = henka_material_default();
    henka_material caster_material;
    henka_transform transform = henka_transform_identity();
    henka_scene_light_desc light = {HENKA_SCENE_LIGHT_POINT, {-2.4f, 1.0f, 2.6f},
        {0,0,-1}, {1,1,1}, 24.0f, 12.0f, 1.0f, 0.5f, true, {0}};
    uint32_t light_id = 0U;
    unsigned lit_count = 0U, dark_count = 0U, intermediate_count = 0U, steps = 0U;
    double maximum_step = 0.0, squared_steps = 0.0;
    bool frame = false, passed = false;
    config.application_name = "Henka point-shadow edge continuity";
    config.window_width = 960;
    config.window_height = 540;
    config.asset_base_path = ".";
    config.window_start_hidden = true;
    if (henka_engine_create(&config, &engine) != HENKA_SUCCESS ||
        henka_assets_load_shader(henka_engine_get_asset_manager(engine),
            "assets/shaders/basic_lit.vert", "assets/shaders/basic_lit.frag", &shader) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_mesh_create_cube(engine, &mesh) != HENKA_SUCCESS ||
        henka_scene_get_render_settings(scene, &settings) != HENKA_SUCCESS ||
        henka_scene_get_environment(scene, &environment) != HENKA_SUCCESS) goto done;
    settings.light_intensity = 0.0f;
    settings.ambient_color = (henka_vec3){0,0,0};
    environment.intensity = environment.sun.intensity = environment.moon.intensity = 0.0f;
    camera.position = (henka_vec3){0,0,5};
    stage = "configure point filter scene";
    if (!henka_camera_look_at(&camera, (henka_vec3){0,0,0}) ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        henka_scene_set_render_settings(scene, settings) != HENKA_SUCCESS ||
        henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        henka_engine_set_viewport_shading_mode(engine, HENKA_VIEWPORT_SHADING_RENDERED) != HENKA_SUCCESS)
        goto done;
    receiver_material.shader = shader;
    receiver_material.base_color = (henka_vec4){0.7f,0.7f,0.7f,1};
    receiver_material.use_lighting = true;
    receiver_material.metallic = 0.0f;
    receiver_material.roughness = 0.7f;
    receiver_material.cast_shadows = true;
    caster_material = receiver_material;
    caster_material.receive_shadows = false;
    henka_entity receiver = henka_scene_create_entity_named(scene, "Point filter receiver");
    henka_entity caster = henka_scene_create_entity_named(scene, "Point filter independent caster");
    transform.scale = (henka_vec3){7,4,0.03f};
    if (receiver == HENKA_INVALID_ENTITY || caster == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_mesh(scene, receiver, mesh) != HENKA_SUCCESS ||
        henka_scene_set_entity_mesh(scene, caster, mesh) != HENKA_SUCCESS ||
        henka_scene_set_entity_transform(scene, receiver, transform) != HENKA_SUCCESS)
        goto done;
    transform = henka_transform_identity();
    transform.position = (henka_vec3){-0.65f,0.0f,1.1f};
    transform.scale = (henka_vec3){0.65f,0.8f,0.5f};
    if (henka_scene_set_entity_transform(scene, caster, transform) != HENKA_SUCCESS ||
        henka_scene_add_light(scene, light, &light_id) != HENKA_SUCCESS) goto done;
    for (unsigned pass = 0U; pass < 2U; ++pass)
    {
        uint64_t point_draws = 0U;
        receiver_material.receive_shadows = pass != 0U;
        caster_material.cast_shadows = pass != 0U;
        stage = "render actual lit and shadow edge witnesses";
        if (henka_scene_set_entity_material(scene, receiver, receiver_material) != HENKA_SUCCESS ||
            henka_scene_set_entity_material(scene, caster, caster_material) != HENKA_SUCCESS ||
            henka_engine_request_frame_capture(engine, capture[pass]) != HENKA_SUCCESS ||
            henka_renderer_begin_frame(engine->renderer) != HENKA_SUCCESS) goto done;
        frame = true;
        henka_renderer_clear_frame(engine->renderer);
        if (henka_renderer_draw_scene(engine->renderer, scene) != HENKA_SUCCESS) goto done;
        henka_opengl_renderer_get_shadow_draw_diagnostics(engine->renderer, NULL, &point_draws);
        if (point_draws == 0U || henka_renderer_end_frame(engine->renderer) != HENKA_SUCCESS) goto done;
        frame = false;
    }
    /* Seven vertical traversals of the real slanted edge. Normalize by
     * the same-pixel no-shadow lit reference, not a fixed brightness.
     * Sampling avoids the caster itself and the receiver silhouette. */
    stage = "measure actual normalized shadow step";
    const uint32_t columns[] = {500U,525U,550U,575U,600U,625U,645U};
    for (size_t col = 0U; col < sizeof(columns) / sizeof(columns[0]); ++col)
    {
        double previous = 0.0;
        for (uint32_t y = 245U; y <= 310U; ++y)
        {
            unsigned char lit[3], shadow[3];
            if (!henka_test_read_bmp_pixel_rgb(capture[0], columns[col], y, lit) ||
                !henka_test_read_bmp_pixel_rgb(capture[1], columns[col], y, shadow) ||
                lit[0] < 30U) goto done;
            double attenuation = (double)shadow[0] / (double)lit[0];
            if (attenuation > 0.95) ++lit_count;
            else if (attenuation < 0.10) ++dark_count;
            else ++intermediate_count;
            if (y != 245U)
            {
                double step = fabs(attenuation - previous);
                maximum_step = fmax(maximum_step, step);
                squared_steps += step * step;
                ++steps;
            }
            previous = attenuation;
        }
    }
    fprintf(stderr, "point filter edge: samples=%u lit=%u dark=%u mixed=%u max_step=%.5f mean_square_step=%.7f\n",
        steps, lit_count, dark_count, intermediate_count, maximum_step,
        steps != 0U ? squared_steps / steps : 0.0);
    stage = "continuous edge preserves actual occlusion";
    /* Broad independent-driver margin: old hard bands measured 0.427
     * max step and .00533 energy; bilinear comparisons measured .216
     * and .00181. Neither removing shadows nor darkening the whole scene
     * can satisfy the separately counted lit/blocked interiors. */
    if (steps != 455U || lit_count < 100U || dark_count < 150U ||
        intermediate_count < 40U || maximum_step > 0.36 ||
        squared_steps / steps > 0.0038) goto done;
    passed = true;
done:
    if (frame) (void)henka_renderer_abort_frame(engine->renderer);
    henka_scene_destroy(scene);
    henka_mesh_destroy(mesh);
    henka_engine_destroy(engine);
    for (unsigned pass = 0U; pass < 2U; ++pass) (void)remove(capture[pass]);
    if (!passed) fprintf(stderr, "point-filter continuity failed: %s\n", stage);
    HENKA_TEST_ASSERT(passed);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == before);
}

void henka_test_model(void)
{
    static const char* valid_gltf =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"TEXCOORD_1\":1}}]}]}";
    static const char* invalid_gltf_index_accessor =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}]}";
    static const char* invalid_gltf_trailing_json =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]} trailing";
    static const char* invalid_gltf_version =
        "{\"asset\":{\"version\":\"1.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* invalid_gltf_negative_optional_accessor =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"TEXCOORD_0\":-2},\"indices\":-2}]}]}";
    static const char* invalid_gltf_empty_mesh =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[]}]}";
    static const char* invalid_gltf_unused_bad_stride =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36},{\"buffer\":0,\"byteLength\":36,\"byteStride\":2}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* valid_gltf_material =
        "{\"asset\":{\"version\":\"2.0\"},\"extensionsUsed\":[\"KHR_texture_basisu\",\"KHR_materials_volume\"],"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"textures/albedo.ktx2\"}],"
        "\"textures\":[{\"extensions\":{\"KHR_texture_basisu\":{\"source\":0}}}],"
        "\"materials\":[{\"name\":\"Imported Gold\",\"pbrMetallicRoughness\":{"
        "\"baseColorFactor\":[0.8,0.6,0.2,1.0],\"metallicFactor\":0.8,\"roughnessFactor\":0.3,"
        "\"baseColorTexture\":{\"index\":0,\"texCoord\":1}},\"emissiveFactor\":[0.1,0.2,0.3],"
        "\"alphaMode\":\"MASK\",\"alphaCutoff\":0.4,\"doubleSided\":true,"
        "\"extensions\":{\"KHR_materials_transmission\":{\"transmissionFactor\":0.65,\"transmissionTexture\":{\"index\":0,\"texCoord\":1}},"
        "\"KHR_materials_volume\":{\"thicknessTexture\":{\"index\":0,\"texCoord\":1}}}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    static const char* valid_gltf_embedded_material =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA\",\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"uri\":\"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=\"}],"
        "\"textures\":[{\"source\":0}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    static const char* valid_gltf_buffer_view_image =
        "{\"asset\":{\"version\":\"2.0\"},"
        "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,"
        "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAAiVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=\",\"byteLength\":104}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":68}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"images\":[{\"bufferView\":1,\"mimeType\":\"image/png\"}],"
        "\"textures\":[{\"source\":0}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"material\":0}]}]}";
    static const char* valid_glb_json =
        "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":36}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}]}";
    static const char* valid_obj =
        "# simple quad\n"
        "v -0.5 0.0 -0.5\n"
        "v 0.5 0.0 -0.5\n"
        "v 0.5 0.0 0.5\n"
        "v -0.5 0.0 0.5\n"
        "vt 0.0 0.0\n"
        "vt 1.0 0.0\n"
        "vt 1.0 1.0\n"
        "vt 0.0 1.0\n"
        "f 1/1 2/2 3/3 4/4\n";
    static const char* valid_obj_with_whitespace =
        "\r\n"
        "   # comment with leading whitespace\r\n"
        "v 0.0 0.0 0.0   \r\n"
        "v 1.0 0.0 0.0\r\n"
        "v 0.0 1.0 0.0\r\n"
        "   f   1   2   3   \r\n";
    static const char* valid_obj_without_uvs_or_normals =
        "v 0.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "f 1 2 3\n";
    static const char* invalid_obj =
        "v 0.0 0.0 0.0\n"
        "f 1 2\n";
    static const char* invalid_index_obj =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "f 1 2 4\n";
    static const char* valid_ngon_obj =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 1.0 1.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "v -1.0 0.5 0.0\n"
        "f 1 2 3 4 5\n";
    static const char* valid_concave_obj =
        "v 0.0 0.0 0.0\n"
        "v 3.0 0.0 0.0\n"
        "v 3.0 3.0 0.0\n"
        "v 2.0 3.0 0.0\n"
        "v 2.0 1.0 0.0\n"
        "v 1.0 1.0 0.0\n"
        "v 1.0 3.0 0.0\n"
        "v 0.0 3.0 0.0\n"
        "f 1 2 3 4 5 6 7 8\n";
    static const char* valid_concave_reflex_first_obj =
        "v 2.0 1.0 0.0\n"
        "v 1.0 1.0 0.0\n"
        "v 1.0 3.0 0.0\n"
        "v 0.0 3.0 0.0\n"
        "v 0.0 0.0 0.0\n"
        "v 3.0 0.0 0.0\n"
        "v 3.0 3.0 0.0\n"
        "v 2.0 3.0 0.0\n"
        "f 1 2 3 4 5 6 7 8\n";
    static const char* valid_translated_triangle_obj =
        "v 10000.0 10000.0 0.0\n"
        "v 10001.0 10000.0 0.0\n"
        "v 10000.0 10001.0 0.0\n"
        "f 1 2 3\n";
    static const char* invalid_self_intersecting_obj =
        "v 0.0 0.0 0.0\n"
        "v 2.0 2.0 0.0\n"
        "v 0.0 2.0 0.0\n"
        "v 2.0 0.0 0.0\n"
        "f 1 2 3 4\n";
    static const char* invalid_self_intersecting_nonzero_area_obj =
        "v 0.0 0.0 0.0\n"
        "v 3.0 3.0 0.0\n"
        "v 0.0 2.0 0.0\n"
        "v 2.0 0.0 0.0\n"
        "f 1 2 3 4\n";
    static const char* valid_negative_index_obj =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "f -3 -2 -1\n";
    static const char* valid_negative_optional_index_obj =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 0.0 1.0 0.0\n"
        "vt 0.125 0.250\n"
        "vt 0.500 0.750\n"
        "vt 0.900 0.100\n"
        "vn 0.0 1.0 0.0\n"
        "f 1/-3/-1 2/-2/-1 3/-1/-1\n";
    static const char* degenerate_face_obj =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n"
        "v 2.0 0.0 0.0\n"
        "f 1 2 3\n";
    static const char* vertices_without_faces_obj =
        "v 0.0 0.0 0.0\n"
        "v 1.0 0.0 0.0\n";
    static const char* empty_obj =
        "   \n"
        "\t# comment only\n";
    henka_model_data model;
    unsigned char* glb = NULL;
    size_t glb_json_size;
    size_t glb_json_padded_size;
    size_t glb_size;
    static const unsigned char glb_triangle[36] =
    {
        0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
        0U, 0U, 128U, 63U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
        0U, 0U, 0U, 0U, 0U, 0U, 128U, 63U, 0U, 0U, 0U, 0U
    };

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(
            valid_gltf,
            strlen(valid_gltf),
            "valid.gltf",
            &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    HENKA_TEST_ASSERT(model.index_count == 3U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[1].position.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].normal.z, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT(model.vertices[0].uv1_valid);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        invalid_gltf_version, strlen(invalid_gltf_version),
        "invalid-version.gltf", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        invalid_gltf_trailing_json, strlen(invalid_gltf_trailing_json),
        "trailing-json.gltf", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        invalid_gltf_index_accessor, strlen(invalid_gltf_index_accessor),
        "invalid-index-accessor.gltf", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        invalid_gltf_negative_optional_accessor,
        strlen(invalid_gltf_negative_optional_accessor),
        "negative-optional-accessor.gltf", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        invalid_gltf_empty_mesh, strlen(invalid_gltf_empty_mesh),
        "empty-mesh.gltf", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(henka_model_data_load_gltf_from_memory(
        invalid_gltf_unused_bad_stride, strlen(invalid_gltf_unused_bad_stride),
        "unused-bad-stride.gltf", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL && model.indices == NULL);
    henka_model_data_destroy(&model);

    glb_json_size = strlen(valid_glb_json);
    glb_json_padded_size = (glb_json_size + 3U) & ~((size_t)3U);
    glb_size = 12U + 8U + glb_json_padded_size + 8U + sizeof(glb_triangle);
    glb = henka_calloc(1U, glb_size);
    HENKA_TEST_ASSERT(glb != NULL);
    memcpy(glb, "glTF", 4U);
    henka_test_write_u32(glb + 4U, 2U);
    henka_test_write_u32(glb + 8U, (uint32_t)glb_size);
    henka_test_write_u32(glb + 12U, (uint32_t)glb_json_padded_size);
    henka_test_write_u32(glb + 16U, 0x4E4F534AU);
    memset(glb + 20U, ' ', glb_json_padded_size);
    memcpy(glb + 20U, valid_glb_json, glb_json_size);
    henka_test_write_u32(glb + 20U + glb_json_padded_size, (uint32_t)sizeof(glb_triangle));
    henka_test_write_u32(glb + 24U + glb_json_padded_size, 0x004E4942U);
    memcpy(glb + 28U + glb_json_padded_size, glb_triangle, sizeof(glb_triangle));
    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(glb, glb_size, "valid.glb", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    HENKA_TEST_ASSERT(model.index_count == 3U);
    henka_model_data_destroy(&model);
    henka_test_write_u32(glb + 8U, (uint32_t)(glb_size - 4U));
    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(glb, glb_size, "trailing-glb-bytes.glb", &model) != HENKA_SUCCESS);
    henka_model_data_destroy(&model);
    henka_free(glb);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(
            valid_gltf_material,
            strlen(valid_gltf_material),
            "material.gltf",
            &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.has_material);
    HENKA_TEST_ASSERT(strcmp(model.material_source.name, "Imported Gold") == 0);
    HENKA_TEST_ASSERT(strcmp(model.material_source.base_color_uri, "textures/albedo.ktx2") == 0);
    HENKA_TEST_ASSERT(strcmp(model.material_source.transmission_uri, "textures/albedo.ktx2") == 0);
    HENKA_TEST_ASSERT(strcmp(model.material_source.thickness_uri, "textures/albedo.ktx2") == 0);
    HENKA_TEST_ASSERT(model.material_source.material.base_color_uv_set == 1);
    HENKA_TEST_ASSERT(model.material_source.material.thickness_uv_set == 1);
    HENKA_TEST_ASSERT(model.material_source.material.transmission_uv_set == 1);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.material_source.material.base_color.x, 0.8f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.material_source.material.metallic, 0.8f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.material_source.material.roughness, 0.3f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.material_source.material.transmission, 0.65f, 0.0001f);
    HENKA_TEST_ASSERT(model.material_source.material.alpha_mode == HENKA_MATERIAL_ALPHA_MASKED);
    HENKA_TEST_ASSERT(model.material_source.material.double_sided);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(
            valid_gltf_embedded_material,
            strlen(valid_gltf_embedded_material),
            "embedded-material.gltf",
            &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.has_material);
    HENKA_TEST_ASSERT(model.material_source.base_color_uri == NULL);
    HENKA_TEST_ASSERT(model.material_source.base_color_embedded_data != NULL);
    HENKA_TEST_ASSERT(model.material_source.base_color_embedded_size > 0U);
    henka_model_data_destroy(&model);

    memset(&model, 0, sizeof(model));
    HENKA_TEST_ASSERT(
        henka_model_data_load_gltf_from_memory(
            valid_gltf_buffer_view_image,
            strlen(valid_gltf_buffer_view_image),
            "buffer-view-image.gltf",
            &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.has_material);
    HENKA_TEST_ASSERT(model.material_source.base_color_uri == NULL);
    HENKA_TEST_ASSERT(model.material_source.base_color_embedded_data != NULL);
    HENKA_TEST_ASSERT(model.material_source.base_color_embedded_size == 68U);
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;

    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(valid_obj, "valid_obj", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices != NULL);
    HENKA_TEST_ASSERT(model.indices != NULL);
    HENKA_TEST_ASSERT(model.vertex_count == 6U);
    HENKA_TEST_ASSERT(model.index_count == 6U);
    {
        bool found_lower_left = false;
        bool found_lower_right = false;
        bool found_upper_right = false;
        bool found_upper_left = false;
        size_t vertex_index;

        for (vertex_index = 0U; vertex_index < model.vertex_count; ++vertex_index)
        {
            const henka_model_vertex* vertex = &model.vertices[vertex_index];

            HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->normal.y, -1.0f, 0.0001);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->color.x, 1.0f, 0.0001);
            HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->color.w, 1.0f, 0.0001);

            if (fabsf(vertex->position.x + 0.5f) < 0.0001f &&
                fabsf(vertex->position.z + 0.5f) < 0.0001f)
            {
                HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->uv.x, 0.0f, 0.0001);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->uv.y, 0.0f, 0.0001);
                found_lower_left = true;
            }
            else if (fabsf(vertex->position.x - 0.5f) < 0.0001f &&
                     fabsf(vertex->position.z + 0.5f) < 0.0001f)
            {
                HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->uv.x, 1.0f, 0.0001);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->uv.y, 0.0f, 0.0001);
                found_lower_right = true;
            }
            else if (fabsf(vertex->position.x - 0.5f) < 0.0001f &&
                     fabsf(vertex->position.z - 0.5f) < 0.0001f)
            {
                HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->uv.x, 1.0f, 0.0001);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->uv.y, 1.0f, 0.0001);
                found_upper_right = true;
            }
            else if (fabsf(vertex->position.x + 0.5f) < 0.0001f &&
                     fabsf(vertex->position.z - 0.5f) < 0.0001f)
            {
                HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->uv.x, 0.0f, 0.0001);
                HENKA_TEST_ASSERT_FLOAT_CLOSE(vertex->uv.y, 1.0f, 0.0001);
                found_upper_left = true;
            }
        }

        HENKA_TEST_ASSERT(
            found_lower_left &&
            found_lower_right &&
            found_upper_right &&
            found_upper_left);
    }
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(
        henka_model_data_load_obj_from_memory(
            valid_translated_triangle_obj,
            "valid_translated_triangle_obj",
            &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    HENKA_TEST_ASSERT(model.index_count == 3U);
    HENKA_TEST_ASSERT(model.vertices[0].normal.z > 0.99f);
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(
        henka_model_data_load_obj_from_memory(
            valid_concave_reflex_first_obj,
            "valid_concave_reflex_first_obj",
            &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 18U);
    HENKA_TEST_ASSERT(model.index_count == 18U);
    {
        uint32_t vertex_index;
        for (vertex_index = 0U; vertex_index < model.vertex_count; ++vertex_index)
        {
            HENKA_TEST_ASSERT(model.vertices[vertex_index].normal.z > 0.99f);
        }
    }
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(invalid_obj, "invalid_obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(
        henka_model_data_load_obj_from_memory(
            invalid_self_intersecting_nonzero_area_obj,
            "invalid_self_intersecting_nonzero_area_obj",
            &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(valid_obj_with_whitespace, "valid_obj_with_whitespace", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    HENKA_TEST_ASSERT(model.index_count == 3U);
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(valid_obj_without_uvs_or_normals, "valid_obj_without_uvs_or_normals", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].uv.x, 0.0f, 0.0001);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].normal.z, -1.0f, 0.0001);
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(invalid_index_obj, "invalid_index_obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(valid_ngon_obj, "valid_ngon_obj", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices != NULL);
    HENKA_TEST_ASSERT(model.indices != NULL);
    HENKA_TEST_ASSERT(model.vertex_count == 9U);
    HENKA_TEST_ASSERT(model.index_count == 9U);
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(
        henka_model_data_load_obj_from_memory(
            valid_concave_obj,
            "valid_concave_obj",
            &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices != NULL);
    HENKA_TEST_ASSERT(model.indices != NULL);
    HENKA_TEST_ASSERT(model.vertex_count == 18U);
    HENKA_TEST_ASSERT(model.index_count == 18U);
    {
        float emitted_area = 0.0f;
        uint32_t triangle_index;
        for (triangle_index = 0U;
             triangle_index < model.vertex_count;
             triangle_index += 3U)
        {
            const henka_vec3 a = model.vertices[triangle_index].position;
            const henka_vec3 b = model.vertices[triangle_index + 1U].position;
            const henka_vec3 c = model.vertices[triangle_index + 2U].position;
            float cross =
                (b.x - a.x) * (c.y - a.y) -
                (b.y - a.y) * (c.x - a.x);
            if (cross < 0.0f)
            {
                cross = -cross;
            }
            emitted_area += 0.5f * cross;
            HENKA_TEST_ASSERT(
                model.vertices[triangle_index].normal.z > 0.99f);
        }
        HENKA_TEST_ASSERT_FLOAT_CLOSE(emitted_area, 7.0f, 0.0001f);
    }
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(
        henka_model_data_load_obj_from_memory(
            invalid_self_intersecting_obj,
            "invalid_self_intersecting_obj",
            &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(valid_negative_index_obj, "valid_negative_index_obj", &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices != NULL);
    HENKA_TEST_ASSERT(model.indices != NULL);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    HENKA_TEST_ASSERT(model.index_count == 3U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].position.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[1].position.x, 1.0f, 0.0001f);
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(
        henka_model_data_load_obj_from_memory(
            valid_negative_optional_index_obj,
            "valid_negative_optional_index_obj",
            &model) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices != NULL);
    HENKA_TEST_ASSERT(model.indices != NULL);
    HENKA_TEST_ASSERT(model.vertex_count == 3U);
    HENKA_TEST_ASSERT(model.index_count == 3U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].uv.x, 0.125f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[1].uv.y, 0.750f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[2].uv.x, 0.900f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[2].uv.y, 0.100f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[0].normal.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[1].normal.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[2].normal.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(model.vertices[2].normal.z, 0.0f, 0.0001f);
    henka_model_data_destroy(&model);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(degenerate_face_obj, "degenerate_face_obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(vertices_without_faces_obj, "vertices_without_faces_obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    model.vertices = NULL;
    model.indices = NULL;
    model.vertex_count = 0U;
    model.index_count = 0U;
    HENKA_TEST_ASSERT(henka_model_data_load_obj_from_memory(empty_obj, "empty_obj", &model) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(model.vertices == NULL);
    HENKA_TEST_ASSERT(model.indices == NULL);

    henka_test_obj_projected_segment_intersection_scale();
    henka_test_model_rejects_unsafe_bounds();
    henka_test_model_load_failure_preserves_destination();
    henka_test_obj_file_rejects_embedded_nul();
    henka_test_obj_utf8_bom_import();
    henka_test_obj_large_source_and_records();
    henka_test_obj_expandable_polygon();
    henka_test_gltf_material_defaults();
    henka_test_gltf_rejects_extra_material_vector_components();
    henka_test_gltf_rejects_material_values_outside_engine_range();
    henka_test_gltf_rejects_invalid_accessor_boolean();
    henka_test_gltf_rejects_invalid_tangent_handedness();
    henka_test_gltf_boundary_table_and_buffer_cleanup();
    henka_test_gltf_all_primitives_are_consumed();
    henka_test_gltf_exact_index_decoding();
    henka_test_gltf_large_embedded_buffer();
    henka_test_gltf_large_glb_source();
    henka_test_gltf_expandable_hierarchy();
    henka_test_gltf_many_scene_primitives();
    henka_test_gltf_external_buffer_file_load();
    henka_test_gltf_external_interleaved_position_file_load();
    henka_test_gltf_external_image_file_load();
    henka_test_authoring_mesh_renderer_bridge();
    henka_test_authoring_mesh_material_regions_reach_runtime_sections();
    henka_test_mesh_creation_preserves_nonempty_output();
    henka_test_loose_authoring_renderer_bridge();
    henka_test_mixed_loose_authoring_renderer_bridge();
    henka_test_gltf_mixed_normal_primitives_preserve_imported_normals();
    henka_test_gltf_triangle_strip_and_fan_import();
    henka_test_gltf_scene_import();
    henka_test_extended_local_light_pixels();
    henka_test_spot_cutoff_pixels();
    henka_test_point_shadow_receiver_plane();
    henka_test_point_shadow_edge_filter();
}

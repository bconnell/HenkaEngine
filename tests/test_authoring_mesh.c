#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

#include <henka/authoring_mesh.h>
#include <henka/authoring_modeling.h>
#include <henka/authoring_topology.h>
#include <henka/authoring_uv.h>
#include <henka/memory.h>
#include <henka/persistence.h>

#include "../engine/src/core/memory_internal.h"
#include "../engine/src/mesh/authoring_mesh_stream.h"

/* Red-test seam for the next bounded modeling operation.  The public
 * declaration is added only after this test proves the current API is
 * missing the behavior. */
extern henka_result henka_authoring_mesh_flip_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id);
extern henka_result henka_authoring_mesh_split_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    float factor,
    henka_authoring_vertex_id* out_split_vertex_id,
    henka_authoring_edge_id* out_first_edge_id,
    henka_authoring_edge_id* out_second_edge_id,
    henka_authoring_modeling_report* out_report);
extern henka_result henka_authoring_mesh_split_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float factor,
    henka_authoring_vertex_id* out_split_vertex_ids,
    henka_authoring_edge_id* out_first_edge_ids,
    henka_authoring_edge_id* out_second_edge_ids,
    henka_authoring_modeling_report* out_report);
extern henka_result henka_authoring_mesh_split_boundary_edge_chains(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float factor,
    henka_authoring_vertex_id* out_split_vertex_ids,
    henka_authoring_edge_id* out_first_edge_ids,
    henka_authoring_edge_id* out_second_edge_ids,
    henka_authoring_modeling_report* out_report);
extern henka_result henka_authoring_mesh_split_loose_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_vertex_id* out_split_vertex_ids,
    henka_authoring_edge_id* out_first_edge_ids,
    henka_authoring_edge_id* out_second_edge_ids,
    henka_authoring_modeling_report* out_report);
extern henka_result henka_authoring_mesh_poke_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_authoring_vertex_id* out_center_vertex_id,
    henka_authoring_modeling_report* out_report);
extern henka_result henka_authoring_mesh_poke_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_vertex_id* out_center_vertex_ids,
    size_t out_center_vertex_capacity,
    size_t* out_center_vertex_count,
    henka_authoring_modeling_report* out_report);
extern henka_result henka_authoring_mesh_bridge_boundary_edge_chain_pairs(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_face_id* out_face_ids,
    size_t out_face_capacity,
    size_t* out_face_count,
    henka_authoring_modeling_report* out_report);
extern henka_result henka_authoring_mesh_unwrap_cylindrical_faces(
    henka_authoring_mesh* mesh,
    henka_authoring_uv_projection_axis axis,
    float padding);
extern henka_result henka_authoring_mesh_unwrap_spherical_faces(
    henka_authoring_mesh* mesh,
    henka_authoring_uv_projection_axis axis,
    float padding);
extern henka_result henka_authoring_mesh_save_obj(
    const henka_authoring_mesh* mesh,
    const char* path);
static int fail(const char* message)
{
    fprintf(stderr, "authoring mesh test failed: %s\n", message);
    return 0;
}

static henka_result test_find_edge_between_vertices(
    const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    henka_authoring_edge_id* out_edge_id)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    size_t slot;
    if (mesh == NULL || out_edge_id == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_edge_id = HENKA_AUTHORING_INVALID_ID;
    for (slot = 0U; slot < desc.max_edges; ++slot)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge != NULL &&
            ((edge->vertices[0] == first && edge->vertices[1] == second) ||
             (edge->vertices[0] == second && edge->vertices[1] == first)))
        {
            *out_edge_id = edge_id;
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

static int test_authoring_mesh_content_equal(
    const henka_authoring_mesh* left,
    const henka_authoring_mesh* right)
{
    henka_authoring_mesh_desc left_desc;
    henka_authoring_mesh_desc right_desc;
    henka_authoring_mesh_counts left_counts;
    henka_authoring_mesh_counts right_counts;
    size_t slot;

    if (left == NULL || right == NULL) return 0;
    left_desc = henka_authoring_mesh_get_desc(left);
    right_desc = henka_authoring_mesh_get_desc(right);
    left_counts = henka_authoring_mesh_get_counts(left);
    right_counts = henka_authoring_mesh_get_counts(right);
    if (left_desc.max_vertices != right_desc.max_vertices ||
        left_desc.max_edges != right_desc.max_edges ||
        left_desc.max_faces != right_desc.max_faces ||
        left_desc.max_face_corners != right_desc.max_face_corners ||
        left_counts.vertices != right_counts.vertices ||
        left_counts.edges != right_counts.edges || left_counts.faces != right_counts.faces)
    {
        return 0;
    }
    for (slot = 0U; slot < left_desc.max_vertices; ++slot)
    {
        henka_authoring_vertex_id id = HENKA_AUTHORING_INVALID_ID;
        const henka_result left_result = henka_authoring_mesh_get_vertex_id_at(left, slot, &id);
        if (left_result == HENKA_SUCCESS)
        {
            const henka_authoring_vertex* left_vertex = henka_authoring_mesh_get_vertex(left, id);
            const henka_authoring_vertex* right_vertex = henka_authoring_mesh_get_vertex(right, id);
            if (left_vertex == NULL || right_vertex == NULL || left_vertex->id != right_vertex->id ||
                left_vertex->position.x != right_vertex->position.x ||
                left_vertex->position.y != right_vertex->position.y ||
                left_vertex->position.z != right_vertex->position.z ||
                left_vertex->uv.x != right_vertex->uv.x || left_vertex->uv.y != right_vertex->uv.y ||
                left_vertex->material_region != right_vertex->material_region ||
                left_vertex->active != right_vertex->active)
            {
                return 0;
            }
        }
        else if (left_result != HENKA_ERROR_INVALID_ARGUMENT)
        {
            return 0;
        }
    }
    for (slot = 0U; slot < left_desc.max_edges; ++slot)
    {
        henka_authoring_edge_id id = HENKA_AUTHORING_INVALID_ID;
        const henka_result left_result = henka_authoring_mesh_get_edge_id_at(left, slot, &id);
        if (left_result == HENKA_SUCCESS)
        {
            const henka_authoring_edge* left_edge = henka_authoring_mesh_get_edge(left, id);
            const henka_authoring_edge* right_edge = henka_authoring_mesh_get_edge(right, id);
            if (left_edge == NULL || right_edge == NULL || left_edge->id != right_edge->id ||
                left_edge->vertices[0] != right_edge->vertices[0] ||
                left_edge->vertices[1] != right_edge->vertices[1] ||
                left_edge->faces[0] != right_edge->faces[0] ||
                left_edge->faces[1] != right_edge->faces[1] ||
                left_edge->face_count != right_edge->face_count || left_edge->hard != right_edge->hard ||
                left_edge->seam != right_edge->seam || left_edge->active != right_edge->active)
            {
                return 0;
            }
        }
        else if (left_result != HENKA_ERROR_INVALID_ARGUMENT)
        {
            return 0;
        }
    }
    for (slot = 0U; slot < left_desc.max_faces; ++slot)
    {
        henka_authoring_face_id id = HENKA_AUTHORING_INVALID_ID;
        const henka_result left_result = henka_authoring_mesh_get_face_id_at(left, slot, &id);
        if (left_result == HENKA_SUCCESS)
        {
            const henka_authoring_face* left_face = henka_authoring_mesh_get_face(left, id);
            const henka_authoring_face* right_face = henka_authoring_mesh_get_face(right, id);
            size_t corner;
            if (left_face == NULL || right_face == NULL || left_face->id != right_face->id ||
                left_face->corner_count != right_face->corner_count ||
                left_face->material_region != right_face->material_region ||
                left_face->smooth != right_face->smooth || left_face->active != right_face->active)
            {
                return 0;
            }
            for (corner = 0U; corner < left_face->corner_count; ++corner)
            {
                if (left_face->vertices[corner] != right_face->vertices[corner] ||
                    left_face->edges[corner] != right_face->edges[corner] ||
                    left_face->uvs[corner].x != right_face->uvs[corner].x ||
                    left_face->uvs[corner].y != right_face->uvs[corner].y)
                {
                    return 0;
                }
            }
        }
        else if (left_result != HENKA_ERROR_INVALID_ARGUMENT)
        {
            return 0;
        }
    }
    return 1;
}

static FILE* test_open_file(const char* path, const char* mode)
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

static int test_write_u32(FILE* file, uint32_t value)
{
    const unsigned char bytes[4] = {
        (unsigned char)(value & 0xffU),
        (unsigned char)((value >> 8U) & 0xffU),
        (unsigned char)((value >> 16U) & 0xffU),
        (unsigned char)((value >> 24U) & 0xffU)};
    return fwrite(bytes, sizeof(bytes), 1U, file) == 1U;
}

static int test_write_f32(FILE* file, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return test_write_u32(file, bits);
}

static int test_write_vec3(FILE* file, henka_vec3 value)
{
    return test_write_f32(file, value.x) && test_write_f32(file, value.y) && test_write_f32(file, value.z);
}

static int test_write_vec2(FILE* file, henka_vec2 value)
{
    return test_write_f32(file, value.x) && test_write_f32(file, value.y);
}

static int test_write_legacy_fixture(const char* path, uint32_t version)
{
    FILE* file = test_open_file(path, "wb");
    const uint32_t invalid_id = HENKA_AUTHORING_INVALID_ID;
    const henka_vec3 positions[3] = {
        {0.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}};
    const henka_vec2 uvs[3] = {
        {0.0f, 0.0f},
        {1.0f, 0.0f},
        {0.0f, 1.0f}};
    const uint32_t edge_vertices[3][2] = {{1U, 2U}, {2U, 3U}, {1U, 3U}};
    const uint32_t face_edges[3] = {1U, 2U, 3U};
    size_t index;
    int ok = file != NULL;

    if (!ok) return 0;
    ok = fwrite("HAMS", 4U, 1U, file) == 1U &&
        test_write_u32(file, version) &&
        test_write_u32(file, 3U) && test_write_u32(file, 3U) &&
        test_write_u32(file, 1U) && test_write_u32(file, 3U) &&
        test_write_u32(file, 3U) && test_write_u32(file, 3U) && test_write_u32(file, 1U);
    for (index = 0U; ok && index < 3U; ++index)
    {
        ok = fputc(1, file) != EOF && test_write_vec3(file, positions[index]) &&
            test_write_vec2(file, uvs[index]) && test_write_u32(file, 0U);
    }
    for (index = 0U; ok && index < 3U; ++index)
    {
        ok = fputc(1, file) != EOF && test_write_u32(file, edge_vertices[index][0]) &&
            test_write_u32(file, edge_vertices[index][1]) && test_write_u32(file, 1U) &&
            test_write_u32(file, invalid_id) && test_write_u32(file, 1U) &&
            fputc(0, file) != EOF;
    }
    if (ok)
    {
        ok = fputc(1, file) != EOF && test_write_u32(file, 3U) && test_write_u32(file, 0U) &&
            fputc(0, file) != EOF;
        for (index = 0U; ok && index < 3U; ++index)
        {
            ok = test_write_u32(file, (uint32_t)(index + 1U));
        }
        for (index = 0U; ok && index < 3U; ++index)
        {
            ok = test_write_vec2(file, uvs[index]);
        }
        for (index = 0U; ok && index < 3U; ++index)
        {
            ok = test_write_u32(file, face_edges[index]);
        }
    }
    if (fclose(file) != 0) ok = 0;
    return ok;
}

static int test_write_hams_v4_surface_fixture(const char* path)
{
    FILE* file = test_open_file(path, "wb");
    const uint32_t invalid_id = HENKA_AUTHORING_INVALID_ID;
    const henka_vec3 positions[4] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};
    const henka_vec2 uvs[4] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    const uint32_t edge_vertices[4][2] = {{1U, 2U}, {2U, 3U}, {3U, 4U}, {1U, 4U}};
    const uint32_t face_edges[4] = {1U, 2U, 3U, 4U};
    size_t index;
    int ok = file != NULL;

    if (!ok) return 0;
    ok = fwrite("HAMS", 4U, 1U, file) == 1U &&
        test_write_u32(file, 4U) &&
        test_write_u32(file, 4U) && test_write_u32(file, 4U) &&
        test_write_u32(file, 1U) && test_write_u32(file, 4U) &&
        test_write_u32(file, 4U) && test_write_u32(file, 4U) &&
        test_write_u32(file, 1U) && test_write_u32(file, 5U) &&
        test_write_u32(file, 5U) && test_write_u32(file, 2U);
    for (index = 0U; ok && index < 4U; ++index)
    {
        ok = test_write_u32(file, (uint32_t)(index + 1U)) &&
            test_write_vec3(file, positions[index]) &&
            test_write_vec2(file, uvs[index]) && test_write_u32(file, 0U);
    }
    for (index = 0U; ok && index < 4U; ++index)
    {
        ok = test_write_u32(file, (uint32_t)(index + 1U)) &&
            test_write_u32(file, edge_vertices[index][0]) &&
            test_write_u32(file, edge_vertices[index][1]) &&
            test_write_u32(file, 1U) && test_write_u32(file, invalid_id) &&
            test_write_u32(file, 1U) && fputc(0, file) != EOF;
    }
    ok = ok && test_write_u32(file, 1U) && test_write_u32(file, 4U) &&
        test_write_u32(file, 0U) && fputc(1, file) != EOF;
    for (index = 0U; ok && index < 4U; ++index)
    {
        ok = test_write_u32(file, (uint32_t)(index + 1U));
    }
    for (index = 0U; ok && index < 4U; ++index)
    {
        ok = test_write_vec2(file, uvs[index]);
    }
    for (index = 0U; ok && index < 4U; ++index)
    {
        ok = test_write_u32(file, face_edges[index]);
    }
    if (fclose(file) != 0) ok = 0;
    return ok;
}

static int test_write_hams_v5_loose_fixture(const char* path)
{
    FILE* file = test_open_file(path, "wb");
    const uint32_t invalid_id = HENKA_AUTHORING_INVALID_ID;
    const henka_vec3 positions[3] = {
        {2.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f}, {8.0f, 0.0f, 0.0f}};
    const henka_vec2 uvs[3] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {0.5f, 0.5f}};
    const uint32_t material_regions[3] = {7U, 7U, 9U};
    size_t index;
    int ok = file != NULL;

    if (!ok) return 0;
    ok = fwrite("HAMS", 4U, 1U, file) == 1U &&
        test_write_u32(file, 5U) &&
        test_write_u32(file, 4U) && test_write_u32(file, 4U) &&
        test_write_u32(file, 1U) && test_write_u32(file, 4U) &&
        test_write_u32(file, 3U) && test_write_u32(file, 1U) &&
        test_write_u32(file, 0U) && test_write_u32(file, 4U) &&
        test_write_u32(file, 2U) && test_write_u32(file, 1U);
    for (index = 0U; ok && index < 3U; ++index)
    {
        ok = test_write_u32(file, (uint32_t)(index + 1U)) &&
            test_write_vec3(file, positions[index]) &&
            test_write_vec2(file, uvs[index]) &&
            test_write_u32(file, material_regions[index]);
    }
    ok = ok && test_write_u32(file, 1U) && test_write_u32(file, 1U) &&
        test_write_u32(file, 2U) && test_write_u32(file, invalid_id) &&
        test_write_u32(file, invalid_id) && test_write_u32(file, 0U) &&
        fputc(1, file) != EOF;
    if (fclose(file) != 0) ok = 0;
    return ok;
}

static int test_append_byte(const char* path, unsigned char value)
{
    FILE* file = test_open_file(path, "ab");
    const int ok = file != NULL && fputc(value, file) != EOF;
    if (file != NULL && fclose(file) != 0) return 0;
    return ok;
}

static int test_patch_hams_u32_at(const char* path, long offset, uint32_t value)
{
    FILE* file = test_open_file(path, "rb+");
    int ok;
    if (file == NULL) return 0;
    ok = fseek(file, offset, SEEK_SET) == 0 && test_write_u32(file, value);
    if (fclose(file) != 0) ok = 0;
    return ok;
}

static int test_patch_hams_version(const char* path, uint32_t version)
{
    return test_patch_hams_u32_at(path, 4L, version);
}

static int test_remove_hams_default_material_footer(const char* path)
{
    static const unsigned char default_footer[20] = {
        1U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 1U, 0U,
        0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    FILE* file = test_open_file(path, "rb");
    unsigned char* contents = NULL;
    long file_length;
    int ok = 0;

    if (file == NULL || fseek(file, 0L, SEEK_END) != 0 ||
        (file_length = ftell(file)) < (long)sizeof(default_footer) ||
        fseek(file, 0L, SEEK_SET) != 0)
    {
        if (file != NULL) fclose(file);
        return 0;
    }
    contents = malloc((size_t)file_length);
    if (contents == NULL ||
        fread(contents, 1U, (size_t)file_length, file) != (size_t)file_length ||
        memcmp(contents + file_length - (long)sizeof(default_footer),
            default_footer, sizeof(default_footer)) != 0)
    {
        goto cleanup;
    }
    if (fclose(file) != 0)
    {
        file = NULL;
        goto cleanup;
    }
    file = test_open_file(path, "wb");
    if (file == NULL ||
        fwrite(contents, 1U, (size_t)file_length - sizeof(default_footer), file) !=
            (size_t)file_length - sizeof(default_footer))
    {
        goto cleanup;
    }
    ok = 1;

cleanup:
    if (file != NULL && fclose(file) != 0) ok = 0;
    free(contents);
    return ok;
}

static int test_topology_and_evaluation(void)
{
    henka_authoring_mesh_desc desc = henka_authoring_mesh_desc_default();
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[5];
    henka_authoring_vertex_id first_face[] = {1U, 2U, 3U, 4U};
    henka_authoring_vertex_id second_face[] = {1U, 4U, 5U};
    henka_authoring_mesh_counts counts;
    henka_authoring_render_vertex render_vertices[8];
    uint32_t indices[12];
    henka_authoring_render_data render = {render_vertices, 8U, 0U, indices, 12U, 0U, NULL, 0U, 0U};
    henka_authoring_face_id first_face_id;
    henka_authoring_face_id second_face_id;
    henka_authoring_edge_id shared_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id extra_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id overfull_face[3];
    henka_authoring_mesh_counts before_overfull_face;
    henka_authoring_mesh_counts after_overfull_face;
    size_t edge_index;
    int result = 0;

    desc.max_vertices = 8U;
    desc.max_edges = 12U;
    desc.max_faces = 4U;
    desc.max_face_corners = 4U;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("create");
    }
    if (henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 2U, &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 2U, &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 1.0f, 0.0f}, (henka_vec2){1.0f, 1.0f}, 2U, &vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 1.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 2U, &vertices[3]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){-1.0f, 1.0f, 0.0f}, (henka_vec2){-1.0f, 1.0f}, 3U, &vertices[4]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_add_face(mesh, first_face, 4U, 2U, true, &first_face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh, second_face, 3U, 3U, false, &second_face_id) != HENKA_SUCCESS ||
        first_face_id != 1U || second_face_id != 2U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 5U || counts.edges != 6U || counts.faces != 2U ||
        henka_authoring_mesh_get_vertex_edge_count(mesh, 1U) != 3U)
    {
        goto cleanup;
    }
    {
        henka_vec3 center;
        henka_vec3 extents;
        if (henka_authoring_mesh_get_bounds(mesh, &center, &extents) != HENKA_SUCCESS ||
            fabsf(center.x) > 0.0001f || fabsf(center.y - 0.5f) > 0.0001f ||
            fabsf(extents.x - 1.0f) > 0.0001f || fabsf(extents.y - 0.5f) > 0.0001f)
        {
            goto cleanup;
        }
    }
    for (edge_index = 1U; edge_index <= counts.edges; ++edge_index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, (uint32_t)edge_index);
        if (edge != NULL && edge->vertices[0] == 1U && edge->vertices[1] == 4U)
        {
            shared_edge = edge->id;
        }
    }
    if (shared_edge == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_edge_face_count(mesh, shared_edge) != 2U ||
        henka_authoring_mesh_edge_is_boundary(mesh, shared_edge) ||
        henka_authoring_mesh_set_edge_hard(mesh, shared_edge, true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(mesh, first_face_id, 0U, (henka_vec2){2.0f, 3.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_evaluate(mesh, &render) != HENKA_SUCCESS ||
        render.vertex_count != 7U || render.index_count != 9U ||
        render.vertices[0].material_region != 2U || render.vertices[4].material_region != 3U ||
        fabsf(render.vertices[0].uv.x - 2.0f) > 0.0001f ||
        !isfinite(render.vertices[0].normal.z) || fabsf(render.vertices[0].normal.z) < 0.9f)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){2.0f, 0.0f}, 2U,
            &extra_vertex_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before_overfull_face = henka_authoring_mesh_get_counts(mesh);
    overfull_face[0] = extra_vertex_id;
    overfull_face[1] = vertices[0];
    overfull_face[2] = vertices[3];
    first_face_id = 123U;
    if (henka_authoring_mesh_add_face(
            mesh, overfull_face, 3U, 2U, true, &first_face_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        first_face_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after_overfull_face = henka_authoring_mesh_get_counts(mesh);
    if (after_overfull_face.vertices != before_overfull_face.vertices ||
        after_overfull_face.edges != before_overfull_face.edges ||
        after_overfull_face.faces != before_overfull_face.faces ||
        henka_authoring_mesh_get_edge_face_count(mesh, shared_edge) != 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("topology/evaluation");
}

static float test_face_maximum_fan_cross_length(
    const henka_authoring_mesh* mesh,
    const henka_authoring_face* face)
{
    const henka_authoring_vertex* first;
    float maximum = 0.0f;
    size_t second_corner;

    if (mesh == NULL || face == NULL || face->corner_count < 3U)
    {
        return 0.0f;
    }
    first = henka_authoring_mesh_get_vertex(mesh, face->vertices[0]);
    if (first == NULL)
    {
        return 0.0f;
    }
    for (second_corner = 1U; second_corner + 1U < face->corner_count; ++second_corner)
    {
        const henka_authoring_vertex* second =
            henka_authoring_mesh_get_vertex(mesh, face->vertices[second_corner]);
        const henka_authoring_vertex* third =
            henka_authoring_mesh_get_vertex(mesh, face->vertices[second_corner + 1U]);
        if (second != NULL && third != NULL)
        {
            const henka_vec3 cross = henka_vec3_cross(
                henka_vec3_subtract(second->position, first->position),
                henka_vec3_subtract(third->position, first->position));
            const float cross_length = henka_vec3_length(cross);
            if (cross_length > maximum)
            {
                maximum = cross_length;
            }
        }
    }
    return maximum;
}

static int test_face_move_rejects_adjacent_face_collapse(void)
{
    const henka_vec3 positions[8] = {
        {0.1f, 0.0f, 0.0f},
        {0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.1f, 1.0f, 0.0f},
        {0.1f, 1.0f, 1.0f},
        {0.0f, 1.0f, 1.0f},
        {0.0f, 0.0f, 1.0f},
        {0.1f, 0.0f, 1.0f}};
    const size_t face_vertex_indices[3][4] = {
        {0U, 1U, 6U, 7U},
        {1U, 2U, 5U, 6U},
        {2U, 3U, 4U, 5U}};
    const henka_vec3 translation = {0.1f, 0.0f, 0.0f};
    const float minimum_face_cross_length = 0.0f;
    const henka_authoring_mesh_desc fixture_desc = {8U, 10U, 3U, 4U};
    henka_authoring_mesh* source = NULL;
    henka_authoring_mesh* source_snapshot = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh* positive_control = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_render_vertex* render_vertices = NULL;
    uint32_t* render_indices = NULL;
    henka_authoring_render_data render = {NULL, 0U, 0U, NULL, 0U, 0U, NULL, 0U, 0U};
    henka_authoring_vertex_id* selected_vertices = NULL;
    henka_authoring_vertex_id fixture_vertices[8];
    henka_authoring_face_id fixture_faces[3];
    henka_authoring_face_id post_invalid_face_ids[3] = {
        HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id selected_face_id = HENKA_AUTHORING_INVALID_ID;
    const henka_authoring_face* selected_face;
    size_t total_face_corners = 0U;
    size_t total_render_indices = 0U;
    size_t pre_invalid_faces = 0U;
    size_t post_invalid_faces = 0U;
    size_t post_invalid_adjacent_faces = 0U;
    size_t post_invalid_vertex_touch_faces = 0U;
    size_t post_invalid_unrelated_faces = 0U;
    size_t selected_corner;
    size_t face_slot;
    henka_result candidate_result = HENKA_ERROR_INVALID_ARGUMENT;
    henka_result positive_control_result = HENKA_ERROR_INVALID_ARGUMENT;
    const char* failure_stage = "create deterministic three-quad source fixture";
    int source_unchanged = 0;
    int result = 0;

    candidate_result = henka_authoring_mesh_create(&fixture_desc, &source);
    if (candidate_result != HENKA_SUCCESS || source == NULL)
    {
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < 8U; ++face_slot)
    {
        candidate_result = henka_authoring_mesh_add_vertex(
            source,
            positions[face_slot],
            (henka_vec2){positions[face_slot].x, positions[face_slot].z},
            0U,
            &fixture_vertices[face_slot]);
        if (candidate_result != HENKA_SUCCESS)
        {
            failure_stage = "add deterministic source vertex";
            goto cleanup;
        }
    }
    for (face_slot = 0U; face_slot < 3U; ++face_slot)
    {
        const henka_authoring_vertex_id face_vertices[4] = {
            fixture_vertices[face_vertex_indices[face_slot][0]],
            fixture_vertices[face_vertex_indices[face_slot][1]],
            fixture_vertices[face_vertex_indices[face_slot][2]],
            fixture_vertices[face_vertex_indices[face_slot][3]]};
        candidate_result = henka_authoring_mesh_add_face(
            source, face_vertices, 4U, 0U, true, &fixture_faces[face_slot]);
        if (candidate_result != HENKA_SUCCESS)
        {
            failure_stage = "add deterministic source face";
            goto cleanup;
        }
    }
    selected_face_id = fixture_faces[1];
    if (!henka_authoring_mesh_validate(source))
    {
        failure_stage = "validate deterministic source fixture";
        goto cleanup;
    }
    desc = henka_authoring_mesh_get_desc(source);
    selected_face = henka_authoring_mesh_get_face(source, selected_face_id);
    if (selected_face == NULL || !selected_face->active || selected_face->corner_count < 3U ||
        selected_face->corner_count > desc.max_face_corners ||
        desc.max_face_corners < 3U)
    {
        goto cleanup;
    }
    failure_stage = "calculate exact whole-mesh evaluation buffer capacities";
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        size_t face_indices;
        if (henka_authoring_mesh_get_face_id_at(source, face_slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(source, face_id);
        if (face == NULL || face->corner_count < 3U ||
            face->corner_count > SIZE_MAX - total_face_corners ||
            face->corner_count - 2U > SIZE_MAX / 3U)
        {
            goto cleanup;
        }
        face_indices = (face->corner_count - 2U) * 3U;
        if (face_indices > SIZE_MAX - total_render_indices)
        {
            goto cleanup;
        }
        total_face_corners += face->corner_count;
        total_render_indices += face_indices;
    }
    if (total_face_corners == 0U || total_render_indices == 0U ||
        total_face_corners > SIZE_MAX / sizeof(*render_vertices) ||
        total_render_indices > SIZE_MAX / sizeof(*render_indices))
    {
        goto cleanup;
    }
    failure_stage = "allocate buffers and clone the source";
    selected_vertices = henka_malloc(selected_face->corner_count * sizeof(*selected_vertices));
    render_vertices = henka_malloc(total_face_corners * sizeof(*render_vertices));
    render_indices = henka_malloc(total_render_indices * sizeof(*render_indices));
    if (selected_vertices == NULL || render_vertices == NULL || render_indices == NULL ||
        henka_authoring_mesh_clone(source, &source_snapshot) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(source, &candidate) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(source, &positive_control) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "baseline source evaluates before the move";
    render.vertices = render_vertices;
    render.vertex_capacity = total_face_corners;
    render.indices = render_indices;
    render.index_capacity = total_render_indices;
    if (henka_authoring_mesh_evaluate(source, &render) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "copy stable selected face vertices";
    for (selected_corner = 0U; selected_corner < selected_face->corner_count; ++selected_corner)
    {
        selected_vertices[selected_corner] = selected_face->vertices[selected_corner];
    }

    failure_stage = "apply finite +0.1 X translation to cloned face vertices";
    for (selected_corner = 0U; selected_corner < selected_face->corner_count; ++selected_corner)
    {
        const henka_authoring_vertex_id vertex_id = selected_vertices[selected_corner];
        const henka_authoring_vertex* before = henka_authoring_mesh_get_vertex(candidate, vertex_id);
        size_t earlier_corner;
        int duplicate = 0;
        for (earlier_corner = 0U; earlier_corner < selected_corner; ++earlier_corner)
        {
            if (selected_vertices[earlier_corner] == vertex_id)
            {
                duplicate = 1;
                break;
            }
        }
        if (duplicate)
        {
            continue;
        }
        if (before == NULL || !isfinite(before->position.x) ||
            !isfinite(before->position.y) || !isfinite(before->position.z) ||
            henka_authoring_mesh_set_vertex_position(
                candidate,
                vertex_id,
                (henka_vec3){
                    before->position.x + translation.x,
                    before->position.y + translation.y,
                    before->position.z + translation.z}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }

    failure_stage = "scan candidate topology after evaluator result";
    candidate_result = henka_authoring_mesh_evaluate(candidate, &render);
    source_unchanged = test_authoring_mesh_content_equal(source, source_snapshot);
    for (selected_corner = 0U; selected_corner < desc.max_faces; ++selected_corner)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* before_face;
        const henka_authoring_face* after_face;
        float before_measure;
        float after_measure;
        size_t corner;
        size_t shared_selected_vertex_count = 0U;

        if (henka_authoring_mesh_get_face_id_at(source, selected_corner, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        before_face = henka_authoring_mesh_get_face(source, face_id);
        after_face = henka_authoring_mesh_get_face(candidate, face_id);
        if (before_face == NULL || after_face == NULL)
        {
            goto cleanup;
        }
        before_measure = test_face_maximum_fan_cross_length(source, before_face);
        after_measure = test_face_maximum_fan_cross_length(candidate, after_face);
        if (before_measure <= minimum_face_cross_length)
        {
            ++pre_invalid_faces;
        }
        if (after_measure <= minimum_face_cross_length)
        {
            ++post_invalid_faces;
            if (post_invalid_faces <= sizeof(post_invalid_face_ids) / sizeof(post_invalid_face_ids[0]))
            {
                post_invalid_face_ids[post_invalid_faces - 1U] = face_id;
            }
            for (corner = 0U; corner < after_face->corner_count; ++corner)
            {
                size_t selected_index;
                for (selected_index = 0U; selected_index < selected_face->corner_count; ++selected_index)
                {
                    if (after_face->vertices[corner] == selected_vertices[selected_index])
                    {
                        ++shared_selected_vertex_count;
                        break;
                    }
                }
            }
            if (face_id != selected_face_id && shared_selected_vertex_count >= 2U)
            {
                ++post_invalid_adjacent_faces;
            }
            else if (face_id != selected_face_id && shared_selected_vertex_count == 1U)
            {
                ++post_invalid_vertex_touch_faces;
            }
            else if (face_id != selected_face_id)
            {
                ++post_invalid_unrelated_faces;
            }
        }
    }
    failure_stage = "same face accepts non-collapsing Y move as a positive control";
    for (selected_corner = 0U; selected_corner < selected_face->corner_count; ++selected_corner)
    {
        const henka_authoring_vertex_id vertex_id = selected_vertices[selected_corner];
        const henka_authoring_vertex* before =
            henka_authoring_mesh_get_vertex(positive_control, vertex_id);
        if (before == NULL || henka_authoring_mesh_set_vertex_position(
                positive_control,
                vertex_id,
                (henka_vec3){before->position.x, before->position.y + 0.1f, before->position.z}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    positive_control_result = henka_authoring_mesh_evaluate(positive_control, &render);

    /* The source is accepted and renderable before the move. The X setters
     * accept finite positions, but candidate evaluation rejects the move when
     * two edge-adjacent faces collapse. The selected face remains valid and
     * its Y translation is a positive control. */
    failure_stage = "candidate rejection and adjacent-face classification match";
    if (candidate_result == HENKA_ERROR_NUMERIC_RANGE &&
        positive_control_result == HENKA_SUCCESS &&
        pre_invalid_faces == 0U && post_invalid_faces == 2U &&
        post_invalid_adjacent_faces == 2U && post_invalid_vertex_touch_faces == 0U &&
        post_invalid_unrelated_faces == 0U && source_unchanged &&
        ((post_invalid_face_ids[0] == fixture_faces[0] &&
          post_invalid_face_ids[1] == fixture_faces[2]) ||
         (post_invalid_face_ids[0] == fixture_faces[2] &&
          post_invalid_face_ids[1] == fixture_faces[0])) &&
        test_face_maximum_fan_cross_length(
            candidate, henka_authoring_mesh_get_face(candidate, selected_face_id)) >
            minimum_face_cross_length)
    {
        result = 1;
    }
    if (!result)
    {
        fprintf(
            stderr,
            "face-move contract failed: selected=%u x_result=%d y_result=%d pre_invalid=%zu post_invalid=%zu adjacent=%zu vertex_touching=%zu unrelated=%zu bad_faces=%u,%u source_unchanged=%s\n",
            (unsigned int)selected_face_id,
            (int)candidate_result,
            (int)positive_control_result,
            pre_invalid_faces,
            post_invalid_faces,
            post_invalid_adjacent_faces,
            post_invalid_vertex_touch_faces,
            post_invalid_unrelated_faces,
            (unsigned int)post_invalid_face_ids[0],
            (unsigned int)post_invalid_face_ids[1],
            source_unchanged ? "true" : "false");
    }

cleanup:
    if (!result)
    {
        fprintf(stderr, "face-move regression failed at: %s (x_result=%d y_result=%d)\n",
            failure_stage, (int)candidate_result, (int)positive_control_result);
    }
    henka_free(selected_vertices);
    henka_free(render_vertices);
    henka_free(render_indices);
    henka_authoring_mesh_destroy(positive_control);
    henka_authoring_mesh_destroy(candidate);
    henka_authoring_mesh_destroy(source_snapshot);
    henka_authoring_mesh_destroy(source);
    return result ? 1 : fail("face move rejects adjacent face collapse");
}

static int test_authoring_plane_front_winding(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 4U};
    const size_t baseline = henka_memory_get_allocation_count();
    const henka_authoring_vertex_id endpoints[4][2] = {{1U, 2U}, {2U, 3U}, {3U, 4U}, {4U, 1U}};
    henka_authoring_mesh* plane = NULL;
    henka_authoring_mesh* grid = NULL;
    henka_vec3 plane_normal = {0};
    henka_vec3 grid_normal = {0};
    henka_authoring_render_vertex vertices[4];
    uint32_t indices[6];
    henka_authoring_render_data render = {vertices, 4U, 0U, indices, 6U, 0U, NULL, 0U, 0U};
    bool valid = false;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 3.0f, &plane) != HENKA_SUCCESS ||
        henka_authoring_mesh_create_grid(&desc, 2.0f, 3.0f, 1U, 1U, &grid) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_normal(plane, 1U, &plane_normal) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_normal(grid, 1U, &grid_normal) != HENKA_SUCCESS ||
        plane_normal.x != 0.0f || plane_normal.y != 1.0f || plane_normal.z != 0.0f ||
        grid_normal.x != 0.0f || grid_normal.y != 1.0f || grid_normal.z != 0.0f ||
        henka_authoring_mesh_evaluate(plane, &render) != HENKA_SUCCESS ||
        render.vertex_count != 4U || render.index_count != 6U)
    {
        goto cleanup;
    }
    for (size_t i = 0U; i < render.index_count; i += 3U)
    {
        if (indices[i] >= render.vertex_count || indices[i + 1U] >= render.vertex_count ||
            indices[i + 2U] >= render.vertex_count)
        {
            goto cleanup;
        }
        const henka_vec3 a = vertices[indices[i]].position;
        const henka_vec3 b = vertices[indices[i + 1U]].position;
        const henka_vec3 c = vertices[indices[i + 2U]].position;
        const float cross_y = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z);
        if (!(cross_y > 0.0f))
        {
            goto cleanup;
        }
    }
    for (size_t i = 0U; i < render.vertex_count; ++i)
    {
        const henka_authoring_render_vertex v = vertices[i];
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            plane, (henka_authoring_edge_id)(i + 1U));
        if (v.normal.x != 0.0f || v.normal.y != 1.0f || v.normal.z != 0.0f ||
            !(fabsf(v.uv.x - (v.position.x / 2.0f + 0.5f)) <= 0.000001f) ||
            !(fabsf(v.uv.y - (v.position.z / 3.0f + 0.5f)) <= 0.000001f) ||
            edge == NULL ||
            !((edge->vertices[0] == endpoints[i][0] && edge->vertices[1] == endpoints[i][1]) ||
              (edge->vertices[1] == endpoints[i][0] && edge->vertices[0] == endpoints[i][1])))
        {
            goto cleanup;
        }
    }
    valid = true;

cleanup:
    henka_authoring_mesh_destroy(plane);
    henka_authoring_mesh_destroy(grid);
    return valid && henka_memory_get_allocation_count() == baseline ?
        1 : fail("authoring plane front winding");
}

static int test_evaluation_failure_clears_output_counts(void)
{
    const henka_authoring_mesh_desc desc = {4U, 4U, 1U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_render_vertex vertices[4];
    uint32_t indices[6];
    henka_authoring_render_data render = {
        vertices, 4U, 91U, indices, 6U, 73U, NULL, 0U, 0U};
    henka_authoring_render_data undersized = {
        vertices, 1U, 17U, indices, 1U, 29U, NULL, 0U, 0U};
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_evaluate(mesh, &render) != HENKA_SUCCESS ||
        render.vertex_count != 4U || render.index_count != 6U)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_evaluate(mesh, &undersized) != HENKA_ERROR_LIMIT ||
        undersized.vertex_count != 0U || undersized.index_count != 0U)
    {
        goto cleanup;
    }
    render.vertex_count = 31U;
    render.index_count = 37U;
    render.vertices = NULL;
    if (henka_authoring_mesh_evaluate(mesh, &render) != HENKA_ERROR_INVALID_ARGUMENT ||
        render.vertex_count != 0U || render.index_count != 0U)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("evaluation failure output state");
}

/* Inset/bevel must retain the projected chart scale and independent
 * per-face UV seams. The shared outer vertices deliberately have unrelated
 * vertex UVs; per-corner values own both adjacent charts. */
static int test_inset_bevel_uv_density(void)
{
    const henka_authoring_mesh_desc desc={64U,128U,64U,8U};
    const henka_vec3 points[]={{-2,0,-1},{-2,0,1},{0,0,1},{0,0,-1},{2,0,1},{2,0,-1}};
    henka_authoring_mesh *base=NULL,*candidate=NULL;
    henka_authoring_vertex_id vertices[6];
    henka_authoring_face_id faces[2],inner[2];
    const size_t baseline=henka_memory_get_allocation_count();
    bool ok=false;
#define INSET_UV_CHECK(c) do { if (!(c)) { fprintf(stderr,"inset UV line %d: %s\n",__LINE__,#c);goto inset_uv_done; } } while(0)
    INSET_UV_CHECK(henka_authoring_mesh_create(&desc,&base)==HENKA_SUCCESS);
    for (size_t i=0U;i<6U;++i)
        INSET_UV_CHECK(henka_authoring_mesh_add_vertex(base,points[i],(henka_vec2){99,99},0,&vertices[i])==HENKA_SUCCESS);
    const henka_authoring_vertex_id left[]={vertices[0],vertices[1],vertices[2],vertices[3]};
    const henka_authoring_vertex_id right[]={vertices[3],vertices[2],vertices[4],vertices[5]};
    INSET_UV_CHECK(henka_authoring_mesh_add_face(base,left,4,11,false,&faces[0])==HENKA_SUCCESS);
    INSET_UV_CHECK(henka_authoring_mesh_add_face(base,right,4,22,true,&faces[1])==HENKA_SUCCESS);
    for (size_t i=0U;i<2U;++i)
    {
        const henka_authoring_face* face=henka_authoring_mesh_get_face(base,faces[i]);
        for (size_t k=0U;k<4U;++k)
        {
            const henka_vec3 p=henka_authoring_mesh_get_vertex(base,face->vertices[k])->position;
            const henka_vec2 uv={.3f+.4f*p.x+.1f*p.z+(i?4.0f:0.0f),
                -.8f+.2f*p.x-.6f*p.z-(i?2.0f:0.0f)};
            INSET_UV_CHECK(henka_authoring_mesh_set_face_corner_uv(base,faces[i],k,uv)==HENKA_SUCCESS);
        }
    }
    for (unsigned operation=0U;operation<4U;++operation)
    {
        INSET_UV_CHECK(henka_authoring_mesh_clone(base,&candidate)==HENKA_SUCCESS);
        size_t out_count=0U;
        henka_authoring_modeling_report report={0};
        if(operation==0U)
            INSET_UV_CHECK(henka_authoring_mesh_inset_face(candidate,faces[0],.2f,&inner[0])==HENKA_SUCCESS);
        else if(operation==1U)
            INSET_UV_CHECK(henka_authoring_mesh_inset_faces(candidate,faces,2,.2f,inner,2,&out_count,&report)==HENKA_SUCCESS && out_count==2U && report.changed);
        else if(operation==2U)
            INSET_UV_CHECK(henka_authoring_mesh_bevel_face(candidate,faces[0],.25f,&inner[0])==HENKA_SUCCESS);
        else
            INSET_UV_CHECK(henka_authoring_mesh_bevel_faces(candidate,faces,2,.25f,inner,2,&out_count,&report)==HENKA_SUCCESS && out_count==2U && report.changed);
        INSET_UV_CHECK(henka_authoring_mesh_validate(candidate));
        size_t observed=0U;
        for(size_t slot=0U;slot<desc.max_faces;++slot)
        {
            henka_authoring_face_id face_id;
            if(henka_authoring_mesh_get_face_id_at(candidate,slot,&face_id)!=HENKA_SUCCESS)continue;
            const henka_authoring_face* face=henka_authoring_mesh_get_face(candidate,face_id);
            const bool right_chart=face->material_region==22U;
            INSET_UV_CHECK((right_chart||face->material_region==11U) && face->smooth==right_chart);
            for(size_t k=0U;k<face->corner_count;++k)
            {
                const henka_authoring_vertex* vertex=henka_authoring_mesh_get_vertex(candidate,face->vertices[k]);
                const henka_vec3 p=vertex->position;
                const henka_vec2 expected={.3f+.4f*p.x+.1f*p.z+(right_chart?4.0f:0.0f),
                    -.8f+.2f*p.x-.6f*p.z-(right_chart?2.0f:0.0f)};
                INSET_UV_CHECK(fabsf(face->uvs[k].x-expected.x)<1e-5f && fabsf(face->uvs[k].y-expected.y)<1e-5f);
                ++observed;
            }
        }
        INSET_UV_CHECK(observed==((operation%2U)==0U?24U:40U));
        henka_authoring_mesh_destroy(candidate);candidate=NULL;
    }
    /* Sweep allocation checkpoints on the connected two-chart edit. The
     * source mesh and UVs must remain exact at every rejected publication. */
    INSET_UV_CHECK(henka_authoring_mesh_clone(base,&candidate)==HENKA_SUCCESS);
    bool failed_allocation=false,successful_edit=false;
    for(size_t failure=0U;failure<512U;++failure)
    {
        const size_t allocation_count=henka_memory_get_allocation_count();
        size_t out_count=99U;
        henka_authoring_modeling_report report={0};
        henka_memory_test_fail_after(failure);
        const henka_result result=henka_authoring_mesh_inset_faces(candidate,faces,2,.2f,inner,2,&out_count,&report);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS)
        {
            successful_edit=true;
            INSET_UV_CHECK(out_count==2U&&report.changed);
            break;
        }
        failed_allocation=true;
        INSET_UV_CHECK(result==HENKA_ERROR_OUT_OF_MEMORY && !out_count && !report.changed &&
            henka_memory_get_allocation_count()==allocation_count &&
            test_authoring_mesh_content_equal(base,candidate));
    }
    INSET_UV_CHECK(failed_allocation&&successful_edit);
    ok=true;
inset_uv_done:
    henka_memory_test_disable_failures();
    henka_authoring_mesh_destroy(candidate);henka_authoring_mesh_destroy(base);
    return ok&&henka_memory_get_allocation_count()==baseline;
#undef INSET_UV_CHECK
}

/* New walls must have nondegenerate independent face-corner charts.
 * The source cap chart intentionally differs from shared vertex UVs. */
static int test_extrusion_wall_uv_density(void)
{
    const henka_authoring_mesh_desc desc={64U,128U,64U,8U};
    henka_authoring_mesh *base=NULL,*candidate=NULL;
    henka_authoring_vertex_id v[4];
    henka_authoring_face_id face=0,cap=0;
    const henka_vec3 p[]={{-1,0,-1},{-1,0,1},{1,0,1},{1,0,-1}};
    const henka_vec2 chart[]={{.2f,.3f},{.2f,1.3f},{1.2f,1.3f},{1.2f,.3f}};
    const size_t baseline=henka_memory_get_allocation_count();
    bool ok=false;
#define WALL_UV_CHECK(c) do {if(!(c)){fprintf(stderr,"extrusion wall UV line %d: %s\n",__LINE__,#c);goto wall_uv_done;}}while(0)
    WALL_UV_CHECK(henka_authoring_mesh_create(&desc,&base)==HENKA_SUCCESS);
    for(size_t i=0;i<4U;++i)
        WALL_UV_CHECK(henka_authoring_mesh_add_vertex(base,p[i],(henka_vec2){99,99},0,&v[i])==HENKA_SUCCESS);
    WALL_UV_CHECK(henka_authoring_mesh_add_face(base,v,4,7,true,&face)==HENKA_SUCCESS);
    for(size_t i=0;i<4U;++i)WALL_UV_CHECK(henka_authoring_mesh_set_face_corner_uv(base,face,i,chart[i])==HENKA_SUCCESS);
    for(unsigned mode=0U;mode<4U;++mode)
    {
        WALL_UV_CHECK(henka_authoring_mesh_clone(base,&candidate)==HENKA_SUCCESS);
        const bool collapsed_source=mode==2U;
        const float distance=mode==3U?-.6f:.6f;
        if(collapsed_source)
            for(size_t k=0U;k<4U;++k)
                WALL_UV_CHECK(henka_authoring_mesh_set_face_corner_uv(candidate,face,k,chart[0])==HENKA_SUCCESS);
        henka_authoring_modeling_report report={0};
        if(mode!=1U) WALL_UV_CHECK(henka_authoring_mesh_extrude_face(candidate,face,distance,&cap)==HENKA_SUCCESS);
        else
        {
            WALL_UV_CHECK(henka_authoring_mesh_extrude_face_region(candidate,&face,1,distance,&report)==HENKA_SUCCESS);
            cap=report.primary_face_id;
        }
        WALL_UV_CHECK(henka_authoring_mesh_validate(candidate));
        const henka_authoring_face* cap_face=henka_authoring_mesh_get_face(candidate,cap);
        WALL_UV_CHECK(cap_face&&cap_face->corner_count==4U);
        for(size_t k=0;k<4U;++k)
        {
            const henka_vec2 expected=collapsed_source?chart[0]:chart[k];
            WALL_UV_CHECK(fabsf(cap_face->uvs[k].x-expected.x)<1e-6f&&fabsf(cap_face->uvs[k].y-expected.y)<1e-6f);
        }
        unsigned walls=0;
        for(size_t slot=0;slot<desc.max_faces;++slot)
        {
            henka_authoring_face_id id;
            if(henka_authoring_mesh_get_face_id_at(candidate,slot,&id)!=HENKA_SUCCESS||id==face||id==cap)continue;
            const henka_authoring_face* side=henka_authoring_mesh_get_face(candidate,id);
            WALL_UV_CHECK(side&&side->corner_count==4U&&side->material_region==7U);
            const henka_vec2* u=side->uvs;
            const float edge_u=u[1].x-u[0].x,edge_v=u[1].y-u[0].y;
            const float rise_u=u[3].x-u[0].x,rise_v=u[3].y-u[0].y;
            const float expected_width=collapsed_source?2.0f:1.0f;
            const float expected_height=collapsed_source?.6f:.3f;
            WALL_UV_CHECK(fabsf(hypotf(edge_u,edge_v)-expected_width)<1e-5f);
            WALL_UV_CHECK(fabsf(hypotf(rise_u,rise_v)-expected_height)<1e-5f);
            WALL_UV_CHECK(fabsf(edge_u*rise_u+edge_v*rise_v)<1e-5f);
            WALL_UV_CHECK(fabsf(fabsf(edge_u*rise_v-edge_v*rise_u)-expected_width*expected_height)<1e-5f);
            WALL_UV_CHECK(fabsf((u[2].x-u[1].x)-rise_u)<1e-5f&&fabsf((u[2].y-u[1].y)-rise_v)<1e-5f);
            ++walls;
        }
        WALL_UV_CHECK(walls==4U);
        henka_authoring_mesh_destroy(candidate);candidate=NULL;
    }
    ok=true;
wall_uv_done:
    henka_authoring_mesh_destroy(candidate);henka_authoring_mesh_destroy(base);
    return ok&&henka_memory_get_allocation_count()==baseline;
#undef WALL_UV_CHECK
}

static int test_face_operation_outputs_fail_closed(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id output_face_id = HENKA_AUTHORING_INVALID_ID;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    output_face_id = 123U;
    if (henka_authoring_mesh_duplicate_face(
            mesh, HENKA_AUTHORING_INVALID_ID, (henka_vec3){0.0f, 1.0f, 0.0f},
            &output_face_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        output_face_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    output_face_id = 123U;
    if (henka_authoring_mesh_extrude_face(
            mesh, HENKA_AUTHORING_INVALID_ID, 0.5f, &output_face_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        output_face_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    output_face_id = 123U;
    if (henka_authoring_mesh_inset_face(
            mesh, HENKA_AUTHORING_INVALID_ID, 0.5f, &output_face_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        output_face_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    output_face_id = 123U;
    if (henka_authoring_mesh_bevel_face(
            mesh, HENKA_AUTHORING_INVALID_ID, 0.25f, &output_face_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        output_face_id != HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_counts(mesh).faces != 1U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("face operation output state");
}

static int test_duplicate_face_propagates_allocation_failure(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    bool observed_out_of_memory = false;
    size_t failure_index;

    for (failure_index = 0U; failure_index < 32U; ++failure_index)
    {
        henka_authoring_mesh* mesh = NULL;
        henka_authoring_face_id output_face_id = 123U;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        henka_result result;

        if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
        {
            return fail("duplicate face allocation-failure setup");
        }
        before = henka_authoring_mesh_get_counts(mesh);
        henka_memory_test_fail_after(failure_index);
        result = henka_authoring_mesh_duplicate_face(
            mesh, 1U, (henka_vec3){0.0f, 1.0f, 0.0f}, &output_face_id);
        henka_memory_test_disable_failures();
        after = henka_authoring_mesh_get_counts(mesh);

        if (result == HENKA_ERROR_OUT_OF_MEMORY)
        {
            observed_out_of_memory = true;
            if (output_face_id != HENKA_AUTHORING_INVALID_ID ||
                after.vertices != before.vertices || after.edges != before.edges ||
                after.faces != before.faces || !henka_authoring_mesh_validate(mesh))
            {
                henka_authoring_mesh_destroy(mesh);
                return fail("duplicate face allocation failure state");
            }
        }
        else if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(mesh);
            return fail("duplicate face allocation failure result");
        }
        henka_authoring_mesh_destroy(mesh);
    }

    return observed_out_of_memory ? 1 : fail("duplicate face allocation failure coverage");
}

static int test_primitive_constructor_outputs_fail_closed(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_authoring_mesh* mesh;
    henka_authoring_mesh* const sentinel = (henka_authoring_mesh*)1;
    int result = 0;

    mesh = sentinel;
    if (henka_authoring_mesh_create_plane(&desc, 0.0f, 2.0f, &mesh) !=
            HENKA_ERROR_INVALID_ARGUMENT || mesh != NULL)
    {
        goto cleanup;
    }
    mesh = sentinel;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 0.0f, 2.0f, &mesh) !=
            HENKA_ERROR_INVALID_ARGUMENT || mesh != NULL)
    {
        goto cleanup;
    }
    mesh = sentinel;
    if (henka_authoring_mesh_create_cylinder(&desc, 0.0f, 2.0f, 8U, &mesh) !=
            HENKA_ERROR_INVALID_ARGUMENT || mesh != NULL)
    {
        goto cleanup;
    }
    mesh = sentinel;
    if (henka_authoring_mesh_create_cone(&desc, 1.0f, -2.0f, 8U, &mesh) !=
            HENKA_ERROR_INVALID_ARGUMENT || mesh != NULL)
    {
        goto cleanup;
    }
    mesh = sentinel;
    if (henka_authoring_mesh_create_uv_sphere(&desc, 1.0f, 2U, 4U, &mesh) !=
            HENKA_ERROR_INVALID_ARGUMENT || mesh != NULL)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    if (mesh != sentinel)
    {
        henka_authoring_mesh_destroy(mesh);
    }
    return result ? 1 : fail("primitive constructor output state");
}

static int test_mesh_create_output_fails_closed(void)
{
    const henka_authoring_mesh_desc invalid_desc = {0U, 4U, 1U, 3U};
    henka_authoring_mesh* mesh = (henka_authoring_mesh*)1;

    if (henka_authoring_mesh_create(&invalid_desc, &mesh) != HENKA_ERROR_INVALID_ARGUMENT ||
        mesh != NULL)
    {
        if (mesh != NULL && mesh != (henka_authoring_mesh*)1)
        {
            henka_authoring_mesh_destroy(mesh);
        }
        return fail("mesh create output state");
    }
    return 1;
}

static int test_topology_add_outputs_fail_closed(void)
{
    const henka_authoring_mesh_desc desc = {3U, 3U, 1U, 3U};
    const henka_authoring_vertex_id face[] = {1U, 2U, 3U};
    const henka_authoring_vertex_id invalid_face[] = {1U, 1U, 2U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertex_id = 123U;
    henka_authoring_face_id face_id = 123U;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f}, 0U, &vertex_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 0.0f, 0.0f},
            (henka_vec2){1.0f, 0.0f}, 0U, &vertex_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 1.0f, 0.0f},
            (henka_vec2){0.0f, 1.0f}, 0U, &vertex_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    vertex_id = 123U;
    if (henka_authoring_mesh_add_vertex(mesh, (henka_vec3){NAN, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f}, 0U, &vertex_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        vertex_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    face_id = 123U;
    if (henka_authoring_mesh_add_face(mesh, invalid_face, 3U, 0U, false, &face_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        face_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_add_face(mesh, face, 3U, 0U, false, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face_id = 123U;
    if (henka_authoring_mesh_add_face(mesh, face, 3U, 0U, false, &face_id) != HENKA_ERROR_LIMIT ||
        face_id != HENKA_AUTHORING_INVALID_ID || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("topology add output state");
}

static int test_query_outputs_fail_closed(void)
{
    const henka_authoring_mesh_desc desc = {4U, 4U, 1U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* empty = NULL;
    henka_authoring_vertex_id vertex_id = 123U;
    henka_authoring_edge_id edge_id = 123U;
    henka_authoring_face_id face_id = 123U;
    henka_vec2 uv = {1.0f, 2.0f};
    henka_vec3 center = {1.0f, 2.0f, 3.0f};
    henka_vec3 extents = {4.0f, 5.0f, 6.0f};
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_create(&desc, &empty) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_get_vertex_id_at(mesh, desc.max_vertices, &vertex_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        vertex_id != HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_edge_id_at(mesh, desc.max_edges, &edge_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        edge_id != HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_face_id_at(mesh, desc.max_faces, &face_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        face_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_get_face_corner_uv(
            mesh, HENKA_AUTHORING_INVALID_ID, 0U, &uv) != HENKA_ERROR_INVALID_ARGUMENT ||
        uv.x != 0.0f || uv.y != 0.0f)
    {
        goto cleanup;
    }
    edge_id = 123U;
    if (henka_authoring_mesh_get_vertex_edge_at(mesh, 1U, desc.max_edges, &edge_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        edge_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    face_id = 123U;
    if (henka_authoring_mesh_get_edge_face_at(mesh, 1U, 1U, &face_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        face_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_get_bounds(empty, &center, &extents) != HENKA_ERROR_INVALID_ARGUMENT ||
        center.x != 0.0f || center.y != 0.0f || center.z != 0.0f ||
        extents.x != 0.0f || extents.y != 0.0f || extents.z != 0.0f)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(empty);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("query output state");
}

static int test_history_create_output_fail_closed(void)
{
    const henka_authoring_mesh_desc desc = {4U, 4U, 1U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh_history* history = NULL;
    const henka_authoring_mesh_history* sentinel =
        (const henka_authoring_mesh_history*)(uintptr_t)1U;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    history = (henka_authoring_mesh_history*)sentinel;
    if (henka_authoring_mesh_history_create(NULL, 4U, &history) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        history != NULL)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_history_create(mesh, 0U, &history) != HENKA_SUCCESS ||
        history == NULL)
    {
        goto cleanup;
    }
    henka_authoring_mesh_history_destroy(history);
    history=NULL;
    if (henka_authoring_mesh_history_create(mesh, 65U, &history) != HENKA_SUCCESS ||
        history == NULL)
    {
        goto cleanup;
    }
    henka_authoring_mesh_history_destroy(history);
    history=NULL;
    if (henka_authoring_mesh_history_create(mesh, 1U, &history) != HENKA_SUCCESS ||
        history == NULL)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_history_destroy(history == sentinel ? NULL : history);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("history create output state");
}

static int test_rejection_and_tombstones(void)
{
    henka_authoring_mesh_desc desc = henka_authoring_mesh_desc_default();
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id ids[3];
    henka_authoring_vertex_id invalid_face[] = {1U, 1U, 2U};
    henka_authoring_vertex_id valid_face[] = {1U, 2U, 3U};
    henka_authoring_face_id face_id;
    henka_authoring_mesh_counts counts;
    int result = 0;

    desc.max_vertices = 3U;
    desc.max_edges = 3U;
    desc.max_faces = 1U;
    desc.max_face_corners = 3U;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U, &ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U, &ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 1.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 0U, &ids[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh, invalid_face, 3U, 0U, false, &face_id) == HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(mesh).faces != 0U ||
        henka_authoring_mesh_add_face(mesh, valid_face, 3U, 0U, false, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_remove_vertex(mesh, ids[0]) == HENKA_SUCCESS ||
        henka_authoring_mesh_remove_face(mesh, face_id) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh) || henka_authoring_mesh_get_vertex(mesh, ids[0]) == NULL)
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.faces != 0U || counts.edges != 0U ||
        henka_authoring_mesh_remove_vertex(mesh, ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_vertex(mesh, ids[0]) != NULL)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("rejection/tombstone");
}

static int test_expandable_mesh_history(void)
{
    const size_t allocations=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc desc={4U,4U,1U,4U};
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_mesh_history* history=NULL;
    henka_authoring_vertex_id id;
    int ok=0;
    if (henka_authoring_mesh_create(&desc,&mesh)!=HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh,(henka_vec3){0,0,0},(henka_vec2){0,0},0U,&id)!=HENKA_SUCCESS ||
        henka_authoring_mesh_history_create(mesh,0U,&history)!=HENKA_SUCCESS) goto cleanup;
    for (size_t i=1U;i<=96U;++i)
    {
        if (henka_authoring_mesh_set_vertex_position(mesh,id,(henka_vec3){(float)i,0,0})!=HENKA_SUCCESS ||
            henka_authoring_mesh_history_checkpoint(history,mesh)!=HENKA_SUCCESS) goto cleanup;
    }
    /* First redo allocation must fail before any geometry/history publication. */
    henka_memory_test_fail_after(0U);
    const henka_result rejected=henka_authoring_mesh_history_undo(history,mesh);
    henka_memory_test_disable_failures();
    if (rejected!=HENKA_ERROR_OUT_OF_MEMORY ||
        henka_authoring_mesh_get_vertex(mesh,id)->position.x!=96.0f ||
        !henka_authoring_mesh_history_can_undo(history) ||
        henka_authoring_mesh_history_can_redo(history)) goto cleanup;
    for (size_t i=96U;i>0U;--i)
        if (henka_authoring_mesh_history_undo(history,mesh)!=HENKA_SUCCESS ||
            henka_authoring_mesh_get_vertex(mesh,id)->position.x!=(float)(i-1U)) goto cleanup;
    if (henka_authoring_mesh_history_can_undo(history)) goto cleanup;
    for (size_t i=1U;i<=96U;++i)
        if (henka_authoring_mesh_history_redo(history,mesh)!=HENKA_SUCCESS ||
            henka_authoring_mesh_get_vertex(mesh,id)->position.x!=(float)i) goto cleanup;
    if (henka_authoring_mesh_history_can_redo(history)) goto cleanup;
    if (henka_authoring_mesh_history_undo(history,mesh)!=HENKA_SUCCESS ||
        henka_authoring_mesh_set_vertex_position(mesh,id,(henka_vec3){123,0,0})!=HENKA_SUCCESS ||
        henka_authoring_mesh_history_checkpoint(history,mesh)!=HENKA_SUCCESS ||
        henka_authoring_mesh_history_can_redo(history)) goto cleanup;
    ok=1;
cleanup:
    henka_authoring_mesh_history_destroy(history);
    henka_authoring_mesh_destroy(mesh);
    return ok && henka_memory_get_allocation_count()==allocations?1:fail("expandable mesh history");
}

static int test_history_and_persistence(void)
{
    const char* path = "build/test_tmp/authoring_nested/authoring_mesh_checkpoint.bin";
    henka_authoring_mesh_desc desc = {3U, 3U, 1U, 3U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* loaded = NULL;
    henka_authoring_mesh_history* history = NULL;
    henka_authoring_vertex_id ids[3];
    henka_authoring_vertex_id face[] = {1U, 2U, 3U};
    henka_authoring_face_id face_id;
    const henka_authoring_vertex* vertex;
    FILE* saved;
    unsigned char header[8];
    FILE* corrupt;
    int corrupt_ok;
    size_t allocations_before_redo;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U, &ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U, &ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 1.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 0U, &ids[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh, face, 3U, 0U, false, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_create(mesh, 4U, &history) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_set_vertex_position(mesh, ids[0], (henka_vec3){2.0f, 3.0f, 4.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_vertex(mesh, ids[0])->position.z != 4.0f ||
        henka_authoring_mesh_set_vertex_uv(mesh, ids[0], (henka_vec2){0.5f, 0.5f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_checkpoint(history, mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_history_can_undo(history) ||
        henka_authoring_mesh_history_undo(history, mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_can_undo(history))
    {
        goto cleanup;
    }
    allocations_before_redo = henka_memory_get_allocation_count();
    if (henka_authoring_mesh_history_redo(history, mesh) != HENKA_SUCCESS ||
        henka_memory_get_allocation_count() != allocations_before_redo ||
        !henka_authoring_mesh_history_can_undo(history) ||
        henka_authoring_mesh_get_vertex(mesh, ids[0])->position.x != 2.0f ||
        henka_authoring_mesh_history_undo(history, mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_vertex(mesh, ids[0])->position.x != 0.0f)
    {
        goto cleanup;
    }
    allocations_before_redo = henka_memory_get_allocation_count();
    if (henka_authoring_mesh_history_redo(history, mesh) != HENKA_SUCCESS ||
        henka_memory_get_allocation_count() != allocations_before_redo ||
        henka_authoring_mesh_get_vertex(mesh, ids[0])->position.x != 2.0f)
    {
        goto cleanup;
    }
    vertex = henka_authoring_mesh_get_vertex(mesh, ids[0]);
    if (vertex == NULL || fabsf(vertex->uv.x - 0.5f) > 0.0001f ||
        henka_authoring_mesh_set_face_corner_uv(mesh, face_id, 0U, (henka_vec2){4.0f, 5.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_save_file(mesh, path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    saved = test_open_file(path, "rb");
    if (saved == NULL)
    {
        goto cleanup;
    }
    if (fread(header, sizeof(header), 1U, saved) != 1U)
    {
        fclose(saved);
        saved = NULL;
        goto cleanup;
    }
    if (fclose(saved) != 0)
    {
        saved = NULL;
        goto cleanup;
    }
    saved = NULL;
    if (memcmp(header, "HAMS\x08\0\0\0", sizeof(header)) != 0)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_set_vertex_uv(mesh, ids[0], (henka_vec2){9.0f, 9.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_load_file(mesh, path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    vertex = henka_authoring_mesh_get_vertex(mesh, ids[0]);
    {
        henka_vec2 corner_uv;
        if (vertex == NULL || fabsf(vertex->uv.x - 0.5f) > 0.0001f ||
            henka_authoring_mesh_get_face_corner_uv(mesh, face_id, 0U, &corner_uv) != HENKA_SUCCESS ||
            fabsf(corner_uv.x - 4.0f) > 0.0001f)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_load_file_new(path, &loaded) != HENKA_SUCCESS ||
        loaded == NULL || !henka_authoring_mesh_validate(loaded) ||
        henka_authoring_mesh_get_counts(loaded).faces != 1U ||
        henka_authoring_mesh_get_vertex(loaded, ids[0]) == NULL)
    {
        goto cleanup;
    }
    corrupt = test_open_file(path, "wb");
    corrupt_ok = corrupt != NULL && fwrite("bad", 3U, 1U, corrupt) == 1U;
    if (corrupt != NULL && fclose(corrupt) != 0)
    {
        corrupt_ok = 0;
    }
    if (!corrupt_ok)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_set_vertex_uv(mesh, ids[0], (henka_vec2){8.0f, 8.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_load_file(mesh, path) == HENKA_SUCCESS)
    {
        goto cleanup;
    }
    vertex = henka_authoring_mesh_get_vertex(mesh, ids[0]);
    result = vertex != NULL && fabsf(vertex->uv.x - 8.0f) < 0.0001f;

cleanup:
    remove(path);
    henka_authoring_mesh_destroy(loaded);
    henka_authoring_mesh_history_destroy(history);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("history/persistence");
}

static int test_authoring_mesh_save_near_windows_path_limit(void)
{
    const size_t target_path_length = 250U;
    const char* base_relative_path = "build/test_tmp/authoring_mesh_path_limit";
    const char* file_name = "near_limit.hams";
    const henka_authoring_mesh_desc desc = {3U, 3U, 1U, 3U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* loaded = NULL;
    henka_authoring_vertex_id vertex_ids[3] = {
        HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    char padding[256];
    char current_directory[512];
    char path[512] = {0};
    char* base_path = NULL;
    size_t base_length;
    size_t padding_length;
    int written;
    int result = 0;
    const char* failure_stage = "resolve destination directory";
    henka_result operation_result = HENKA_SUCCESS;

#ifdef _WIN32
    if (_getcwd(current_directory, sizeof(current_directory)) == NULL)
#else
    if (getcwd(current_directory, sizeof(current_directory)) == NULL)
#endif
    {
        failure_stage = "resolve absolute current directory";
        goto cleanup;
    }
    operation_result = henka_path_resolve_confined(current_directory, base_relative_path, &base_path);
    if (operation_result != HENKA_SUCCESS || base_path == NULL)
    {
        goto cleanup;
    }
    base_length = strlen(base_path);
    failure_stage = "construct destination path";
    if (base_length + 2U + strlen(file_name) >= target_path_length)
    {
        goto cleanup;
    }
    padding_length = target_path_length - base_length - 2U - strlen(file_name);
    if (padding_length == 0U || padding_length >= sizeof(padding))
    {
        goto cleanup;
    }
    memset(padding, 'p', padding_length);
    padding[padding_length] = '\0';
#ifdef _WIN32
    written = snprintf(path, sizeof(path), "%s\\%s\\%s", base_path, padding, file_name);
#else
    written = snprintf(path, sizeof(path), "%s/%s/%s", base_path, padding, file_name);
#endif
    if (written < 0 || (size_t)written >= sizeof(path) || strlen(path) != target_path_length)
    {
        goto cleanup;
    }
#ifdef _WIN32
    /* The former .tmp.<pid>.<thread>.<sequence> sibling exceeded MAX_PATH
     * even though this final destination itself is within the legacy limit. */
    failure_stage = "verify former temporary path exceeded MAX_PATH";
    if (strlen(path) + strlen(".tmp.1.1.1") + 1U <= 260U)
    {
        goto cleanup;
    }
#endif
    failure_stage = "create mesh";
    operation_result = henka_authoring_mesh_create(&desc, &mesh);
    if (operation_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "add first vertex";
    operation_result = henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f},
        (henka_vec2){0.0f, 0.0f}, 0U, &vertex_ids[0]);
    if (operation_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "add second vertex";
    operation_result = henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 0.0f, 0.0f},
        (henka_vec2){1.0f, 0.0f}, 0U, &vertex_ids[1]);
    if (operation_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "add third vertex";
    operation_result = henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 1.0f, 0.0f},
        (henka_vec2){0.0f, 1.0f}, 0U, &vertex_ids[2]);
    if (operation_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "add face";
    operation_result = henka_authoring_mesh_add_face(mesh, vertex_ids,
        3U, 0U, false, &face_id);
    if (operation_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "validate source mesh";
    if (!henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    failure_stage = "save near-limit mesh";
    operation_result = henka_authoring_mesh_save_file(mesh, path);
    if (operation_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "reload near-limit mesh";
    operation_result = henka_authoring_mesh_load_file_new(path, &loaded);
    if (operation_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    failure_stage = "validate reloaded mesh";
    if (loaded == NULL || !henka_authoring_mesh_validate(loaded) ||
        henka_authoring_mesh_get_counts(loaded).faces != 1U ||
        henka_authoring_mesh_get_vertex(loaded, vertex_ids[0]) == NULL ||
        henka_authoring_mesh_get_face(loaded, face_id) == NULL)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    if (path[0] != '\0')
    {
        remove(path);
    }
    henka_authoring_mesh_destroy(loaded);
    henka_authoring_mesh_destroy(mesh);
    henka_free(base_path);
    if (!result)
    {
        fprintf(stderr,
            "authoring mesh near-limit path regression failed at %s (path length=%zu, result=%d)\n",
            failure_stage,
            strlen(path),
            (int)operation_result);
    }
    return result ? 1 : fail("authoring mesh save near Windows path limit");
}

static int test_modeling_operations(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id batch_face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id inset_result_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id bevel_result_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id subdivide_center_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id center_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts counts;
    henka_authoring_modeling_report report = {0};
    size_t inset_result_count = 0U;
    size_t bevel_result_count = 0U;
    size_t subdivide_center_count = 0U;
    henka_result batch_result = HENKA_ERROR_INVALID_ARGUMENT;
    int result = 0;

    if (henka_authoring_mesh_create_box(&desc, 2.0f, 3.0f, 4.0f, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh) || henka_authoring_mesh_get_counts(mesh).vertices != 8U ||
        henka_authoring_mesh_get_counts(mesh).edges != 12U || henka_authoring_mesh_get_counts(mesh).faces != 6U)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 4U || counts.edges != 4U || counts.faces != 1U ||
        henka_authoring_mesh_duplicate_face(mesh, 1U, (henka_vec3){0.0f, 1.0f, 0.0f}, &new_face_id) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh) || henka_authoring_mesh_get_counts(mesh).faces != 2U)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_vec3 connected_positions[6] = {
            {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
            {0.0f, 2.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
        henka_authoring_vertex_id connected_vertices[6];
        henka_authoring_face_id connected_faces[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_mesh_counts connected_before;
        henka_authoring_mesh_counts connected_after;
        henka_result connected_result;
        size_t index;
        if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 6U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh,
                    connected_positions[index],
                    (henka_vec2){connected_positions[index].x, connected_positions[index].y},
                    11U,
                    &connected_vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        {
            const henka_authoring_vertex_id first_face[4] = {
                connected_vertices[0], connected_vertices[1],
                connected_vertices[2], connected_vertices[3]};
            const henka_authoring_vertex_id adjacent_face[4] = {
                connected_vertices[1], connected_vertices[4],
                connected_vertices[5], connected_vertices[2]};
            if (henka_authoring_mesh_add_face(
                    mesh, first_face, 4U, 13U, true, &connected_faces[0]) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_face(
                    mesh, adjacent_face, 4U, 17U, false, &connected_faces[1]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            {
                const henka_vec2 first_uvs[4] = {
                    {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
                const henka_vec2 adjacent_uvs[4] = {
                    {11.0f, 20.0f}, {12.0f, 20.0f}, {12.0f, 21.0f}, {11.0f, 21.0f}};
                for (index = 0U; index < 4U; ++index)
                {
                    if (henka_authoring_mesh_set_face_corner_uv(
                            mesh, connected_faces[0], index, first_uvs[index]) != HENKA_SUCCESS ||
                        henka_authoring_mesh_set_face_corner_uv(
                            mesh, connected_faces[1], index, adjacent_uvs[index]) != HENKA_SUCCESS)
                    {
                        goto cleanup;
                    }
                }
            }
        }
        connected_before = henka_authoring_mesh_get_counts(mesh);
        subdivide_center_count = 0U;
        connected_result = henka_authoring_mesh_subdivide_faces(
                mesh,
                connected_faces,
                2U,
                subdivide_center_ids,
                2U,
                &subdivide_center_count,
                &report);
        if (connected_result != HENKA_SUCCESS ||
            subdivide_center_count != 2U ||
            subdivide_center_ids[0] == HENKA_AUTHORING_INVALID_ID ||
            subdivide_center_ids[1] == HENKA_AUTHORING_INVALID_ID ||
            !report.changed)
        {
            goto cleanup;
        }
        connected_after = henka_authoring_mesh_get_counts(mesh);
        if (connected_after.vertices != connected_before.vertices + 9U ||
            connected_after.edges != connected_before.edges + 15U ||
            connected_after.faces != connected_before.faces + 6U ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        {
            bool found_first_material = false;
            bool found_second_material = false;
            bool found_first_seam_uv = false;
            bool found_second_seam_uv = false;
            size_t slot;
            for (slot = 0U; slot < desc.max_faces; ++slot)
            {
                henka_authoring_face_id active_face_id = HENKA_AUTHORING_INVALID_ID;
                const henka_authoring_face* face;
                size_t corner;
                if (henka_authoring_mesh_get_face_id_at(
                        mesh, slot, &active_face_id) != HENKA_SUCCESS)
                {
                    continue;
                }
                face = henka_authoring_mesh_get_face(mesh, active_face_id);
                if (face == NULL) goto cleanup;
                if (face->material_region == 13U)
                {
                    found_first_material = true;
                    if (face->smooth)
                    {
                        for (corner = 0U; corner < face->corner_count; ++corner)
                        {
                            const henka_authoring_vertex* vertex =
                                henka_authoring_mesh_get_vertex(mesh, face->vertices[corner]);
                            if (vertex != NULL &&
                                fabsf(vertex->position.x - 2.0f) < 0.0001f &&
                                fabsf(vertex->position.y - 1.0f) < 0.0001f &&
                                fabsf(face->uvs[corner].x - 1.0f) < 0.0001f &&
                                fabsf(face->uvs[corner].y - 0.5f) < 0.0001f)
                            {
                                found_first_seam_uv = true;
                            }
                        }
                    }
                }
                if (face->material_region == 17U)
                {
                    found_second_material = true;
                    if (!face->smooth)
                    {
                        for (corner = 0U; corner < face->corner_count; ++corner)
                        {
                            const henka_authoring_vertex* vertex =
                                henka_authoring_mesh_get_vertex(mesh, face->vertices[corner]);
                            if (vertex != NULL &&
                                fabsf(vertex->position.x - 2.0f) < 0.0001f &&
                                fabsf(vertex->position.y - 1.0f) < 0.0001f &&
                                fabsf(face->uvs[corner].x - 11.0f) < 0.0001f &&
                                fabsf(face->uvs[corner].y - 20.5f) < 0.0001f)
                            {
                                found_second_seam_uv = true;
                            }
                        }
                    }
                }
            }
            if (!found_first_material || !found_second_material ||
                !found_first_seam_uv || !found_second_seam_uv)
            {
                goto cleanup;
            }
        }
        henka_authoring_mesh_destroy(mesh);
        mesh = NULL;
    }
    {
        const henka_vec3 vertex_only_positions[7] = {
            {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
            {0.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}, {4.0f, 4.0f, 0.0f},
            {2.0f, 4.0f, 0.0f}};
        henka_authoring_vertex_id vertex_only_vertices[7];
        henka_authoring_face_id vertex_only_faces[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_mesh_counts vertex_only_before;
        henka_authoring_mesh_counts vertex_only_after;
        size_t index;
        if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 7U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh,
                    vertex_only_positions[index],
                    (henka_vec2){vertex_only_positions[index].x, vertex_only_positions[index].y},
                    11U,
                    &vertex_only_vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        {
            const henka_authoring_vertex_id first_face[4] = {
                vertex_only_vertices[0], vertex_only_vertices[1],
                vertex_only_vertices[2], vertex_only_vertices[3]};
            const henka_authoring_vertex_id second_face[4] = {
                vertex_only_vertices[2], vertex_only_vertices[4],
                vertex_only_vertices[5], vertex_only_vertices[6]};
            if (henka_authoring_mesh_add_face(
                    mesh, first_face, 4U, 11U, true, &vertex_only_faces[0]) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_face(
                    mesh, second_face, 4U, 11U, true, &vertex_only_faces[1]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        vertex_only_before = henka_authoring_mesh_get_counts(mesh);
        subdivide_center_count = 0U;
        if (henka_authoring_mesh_subdivide_faces(
                mesh,
                vertex_only_faces,
                2U,
                subdivide_center_ids,
                2U,
                &subdivide_center_count,
                &report) != HENKA_ERROR_INVALID_ARGUMENT ||
            subdivide_center_count != 0U || report.changed ||
            subdivide_center_ids[0] != HENKA_AUTHORING_INVALID_ID ||
            subdivide_center_ids[1] != HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
        vertex_only_after = henka_authoring_mesh_get_counts(mesh);
        if (memcmp(&vertex_only_before, &vertex_only_after, sizeof(vertex_only_before)) != 0 ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        inset_result_count = 0U;
        if (henka_authoring_mesh_inset_faces(
                mesh, vertex_only_faces, 2U, 0.5f,
                inset_result_ids, 2U, &inset_result_count, &report) !=
                HENKA_ERROR_INVALID_ARGUMENT ||
            inset_result_count != 0U || report.changed)
        {
            goto cleanup;
        }
        vertex_only_after = henka_authoring_mesh_get_counts(mesh);
        if (memcmp(&vertex_only_before, &vertex_only_after, sizeof(vertex_only_before)) != 0)
        {
            goto cleanup;
        }
        bevel_result_count = 0U;
        if (henka_authoring_mesh_bevel_faces(
                mesh, vertex_only_faces, 2U, 0.25f,
                bevel_result_ids, 2U, &bevel_result_count, &report) !=
                HENKA_ERROR_INVALID_ARGUMENT ||
            bevel_result_count != 0U || report.changed)
        {
            goto cleanup;
        }
        vertex_only_after = henka_authoring_mesh_get_counts(mesh);
        if (memcmp(&vertex_only_before, &vertex_only_after, sizeof(vertex_only_before)) != 0 ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        henka_authoring_mesh_destroy(mesh);
        mesh = NULL;
    }
    {
        const henka_authoring_mesh_desc limited_desc = {14U, 128U, 64U, 8U};
        const henka_vec3 limited_positions[6] = {
            {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
            {0.0f, 2.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
        henka_authoring_vertex_id limited_vertices[6];
        henka_authoring_face_id limited_faces[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_mesh_counts limited_before;
        henka_authoring_mesh_counts limited_after;
        henka_result limited_result;
        size_t index;
        if (henka_authoring_mesh_create(&limited_desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 6U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh,
                    limited_positions[index],
                    (henka_vec2){limited_positions[index].x, limited_positions[index].y},
                    11U,
                    &limited_vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        {
            const henka_authoring_vertex_id first_face[4] = {
                limited_vertices[0], limited_vertices[1],
                limited_vertices[2], limited_vertices[3]};
            const henka_authoring_vertex_id adjacent_face[4] = {
                limited_vertices[1], limited_vertices[4],
                limited_vertices[5], limited_vertices[2]};
            if (henka_authoring_mesh_add_face(
                    mesh, first_face, 4U, 11U, true, &limited_faces[0]) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_face(
                    mesh, adjacent_face, 4U, 11U, true, &limited_faces[1]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        limited_before = henka_authoring_mesh_get_counts(mesh);
        subdivide_center_ids[0] = HENKA_AUTHORING_INVALID_ID;
        subdivide_center_ids[1] = HENKA_AUTHORING_INVALID_ID;
        subdivide_center_count = 0U;
        limited_result = henka_authoring_mesh_subdivide_faces(
                mesh, limited_faces, 2U, subdivide_center_ids, 2U,
                &subdivide_center_count, &report);
        if (limited_result != HENKA_ERROR_LIMIT ||
            subdivide_center_count != 0U || report.changed ||
            subdivide_center_ids[0] != HENKA_AUTHORING_INVALID_ID ||
            subdivide_center_ids[1] != HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
        limited_after = henka_authoring_mesh_get_counts(mesh);
        if (memcmp(&limited_before, &limited_after, sizeof(limited_before)) != 0 ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        henka_authoring_mesh_destroy(mesh);
        mesh = NULL;
    }
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &batch_face_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 1U, &batch_face_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_bevel_faces(
            mesh, batch_face_ids, 2U, 0.25f, bevel_result_ids, 2U,
            &bevel_result_count, &report) != HENKA_SUCCESS ||
        !report.changed || bevel_result_count != 2U ||
        bevel_result_ids[0] == HENKA_AUTHORING_INVALID_ID ||
        bevel_result_ids[1] == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_counts(mesh).vertices != 16U ||
        henka_authoring_mesh_get_counts(mesh).faces != 14U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &batch_face_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 2U, &batch_face_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_bevel_faces(
            mesh, batch_face_ids, 2U, 0.25f, bevel_result_ids, 2U,
            &bevel_result_count, &report) != HENKA_SUCCESS ||
        !report.changed || bevel_result_count != 2U ||
        bevel_result_ids[0] == HENKA_AUTHORING_INVALID_ID ||
        bevel_result_ids[1] == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_counts(mesh).vertices != 16U ||
        henka_authoring_mesh_get_counts(mesh).faces != 14U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &batch_face_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 1U, &batch_face_ids[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    batch_result = henka_authoring_mesh_inset_faces(
        mesh, batch_face_ids, 2U, 0.5f,
        inset_result_ids, 2U, &inset_result_count, &report);
    if (batch_result != HENKA_SUCCESS || !report.changed ||
        inset_result_count != 2U || inset_result_ids[0] == HENKA_AUTHORING_INVALID_ID ||
        inset_result_ids[1] == HENKA_AUTHORING_INVALID_ID ||
        report.primary_face_id != batch_face_ids[0] ||
        !henka_authoring_mesh_validate(mesh) ||
        henka_authoring_mesh_get_counts(mesh).vertices != 16U ||
        henka_authoring_mesh_get_counts(mesh).faces != 14U)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_vec3 connected_inset_positions[6] = {
            {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
            {0.0f, 2.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
        henka_authoring_vertex_id connected_inset_vertices[6] = {
            0U, 0U, 0U, 0U, 0U, 0U};
        henka_authoring_face_id connected_inset_faces[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_face_id connected_inset_results[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_mesh_counts connected_inset_before;
        henka_authoring_mesh_counts connected_inset_after;
        size_t index;
        if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 6U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, connected_inset_positions[index],
                    (henka_vec2){connected_inset_positions[index].x,
                        connected_inset_positions[index].y},
                    index < 4U ? 13U : 17U,
                    &connected_inset_vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        {
            const henka_authoring_vertex_id first_face[4] = {
                connected_inset_vertices[0], connected_inset_vertices[1],
                connected_inset_vertices[2], connected_inset_vertices[3]};
            const henka_authoring_vertex_id adjacent_face[4] = {
                connected_inset_vertices[1], connected_inset_vertices[4],
                connected_inset_vertices[5], connected_inset_vertices[2]};
            if (henka_authoring_mesh_add_face(
                    mesh, first_face, 4U, 13U, true, &connected_inset_faces[0]) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_face(
                    mesh, adjacent_face, 4U, 17U, false, &connected_inset_faces[1]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        connected_inset_before = henka_authoring_mesh_get_counts(mesh);
        {
            const henka_result connected_inset_result = henka_authoring_mesh_inset_faces(
                mesh, connected_inset_faces, 2U, 0.5f,
                connected_inset_results, 2U, &inset_result_count, &report);
            if (connected_inset_result != HENKA_SUCCESS || !report.changed ||
                inset_result_count != 2U ||
                connected_inset_results[0] == HENKA_AUTHORING_INVALID_ID ||
                connected_inset_results[1] == HENKA_AUTHORING_INVALID_ID ||
                report.primary_face_id != connected_inset_faces[0])
            {
                goto cleanup;
            }
        }
        connected_inset_after = henka_authoring_mesh_get_counts(mesh);
        if (connected_inset_after.vertices != connected_inset_before.vertices + 8U ||
            connected_inset_after.edges != connected_inset_before.edges + 16U ||
            connected_inset_after.faces != connected_inset_before.faces + 8U ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        {
            const henka_authoring_face* first_inner =
                henka_authoring_mesh_get_face(mesh, connected_inset_results[0]);
            const henka_authoring_face* second_inner =
                henka_authoring_mesh_get_face(mesh, connected_inset_results[1]);
            if (first_inner == NULL || second_inner == NULL ||
                first_inner->material_region != 13U || !first_inner->smooth ||
                second_inner->material_region != 17U || second_inner->smooth)
            {
                goto cleanup;
            }
        }
        henka_authoring_mesh_destroy(mesh);
        mesh = NULL;
    }
    report.changed = true;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &batch_face_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 2U, &batch_face_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_inset_faces(
            mesh, batch_face_ids, 2U, 0.5f,
            inset_result_ids, 2U, &inset_result_count, &report) != HENKA_SUCCESS ||
        !report.changed || inset_result_count != 2U ||
        inset_result_ids[0] == HENKA_AUTHORING_INVALID_ID ||
        inset_result_ids[1] == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_counts(mesh).vertices != 16U ||
        henka_authoring_mesh_get_counts(mesh).faces != 14U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &batch_face_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 1U, &batch_face_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_subdivide_faces(
            mesh, batch_face_ids, 2U, subdivide_center_ids, 2U,
            &subdivide_center_count, &report) != HENKA_SUCCESS ||
        !report.changed || subdivide_center_count != 2U ||
        subdivide_center_ids[0] == HENKA_AUTHORING_INVALID_ID ||
        subdivide_center_ids[1] == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_counts(mesh).vertices != 18U ||
        henka_authoring_mesh_get_counts(mesh).faces != 12U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &batch_face_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 2U, &batch_face_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_subdivide_faces(
            mesh, batch_face_ids, 2U, subdivide_center_ids, 2U,
            &subdivide_center_count, &report) != HENKA_SUCCESS ||
        !report.changed || subdivide_center_count != 2U ||
        subdivide_center_ids[0] == HENKA_AUTHORING_INVALID_ID ||
        subdivide_center_ids[1] == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_counts(mesh).vertices != 17U ||
        henka_authoring_mesh_get_counts(mesh).faces != 12U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_extrude_face(mesh, 1U, 0.5f, &new_face_id) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh) || henka_authoring_mesh_get_counts(mesh).vertices != 8U ||
        henka_authoring_mesh_get_counts(mesh).faces != 6U)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_inset_face(mesh, 1U, 0.5f, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_bevel_face(mesh, face_id, 0.25f, &new_face_id) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh) || henka_authoring_mesh_get_counts(mesh).faces != 9U)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_subdivide_face(mesh, 1U, &center_id) != HENKA_SUCCESS ||
        center_id == HENKA_AUTHORING_INVALID_ID || !henka_authoring_mesh_validate(mesh) ||
        henka_authoring_mesh_get_counts(mesh).faces != 4U)
    {
        goto cleanup;
    }
    center_id = 123U;
    if (henka_authoring_mesh_subdivide_face(
            mesh, HENKA_AUTHORING_INVALID_ID, &center_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        center_id != HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_counts(mesh).faces != 4U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("modeling operations");
}

static int test_poke_face_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    const henka_vec3 positions[4] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f}};
    const henka_vec2 uvs[4] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[4];
    henka_authoring_vertex_id center_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 9U, &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(mesh, vertices, 4U, 9U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_set_face_corner_uv(mesh, face_id, index, uvs[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_poke_face(mesh, face_id, &center_id, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 1U || report.created_edges != 4U ||
        report.created_faces != 3U || report.removed_vertices != 0U ||
        report.removed_edges != 0U || report.removed_faces != 0U ||
        center_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 1U || after.edges != before.edges + 4U ||
        after.faces != before.faces + 3U ||
        henka_authoring_mesh_get_vertex(mesh, center_id) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, center_id)->position.x != 1.0f ||
        henka_authoring_mesh_get_vertex(mesh, center_id)->position.y != 1.0f ||
        henka_authoring_mesh_get_vertex(mesh, center_id)->position.z != 0.0f ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < after.faces; ++index)
    {
        henka_authoring_face_id active_face_id;
        const henka_authoring_face* active_face;
        size_t corner;
        bool contains_center = false;
        if (henka_authoring_mesh_get_face_id_at(mesh, index, &active_face_id) != HENKA_SUCCESS ||
            (active_face = henka_authoring_mesh_get_face(mesh, active_face_id)) == NULL ||
            active_face->corner_count != 3U || active_face->material_region != 9U ||
            !active_face->smooth)
        {
            goto cleanup;
        }
        for (corner = 0U; corner < active_face->corner_count; ++corner)
        {
            if (active_face->vertices[corner] == center_id) contains_center = true;
        }
        if (!contains_center)
        {
            goto cleanup;
        }
    }

    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_vec3 non_planar[4] = {
            {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
            {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.1f}};
        for (index = 0U; index < 4U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, non_planar[index], uvs[index], 9U, &vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    face_id = HENKA_AUTHORING_INVALID_ID;
    if (henka_authoring_mesh_add_face(mesh, vertices, 4U, 9U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    center_id = 123U;
    after = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_poke_face(mesh, face_id, &center_id, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed || center_id != HENKA_AUTHORING_INVALID_ID ||
        memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_authoring_mesh_desc capacity_desc = {4U, 4U, 4U, 8U};
        if (henka_authoring_mesh_create(&capacity_desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 4U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, positions[index], uvs[index], 9U, &vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        face_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_face(mesh, vertices, 4U, 9U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        before = henka_authoring_mesh_get_counts(mesh);
        center_id = 123U;
        after = henka_authoring_mesh_get_counts(mesh);
        if (henka_authoring_mesh_poke_face(mesh, face_id, &center_id, &report) != HENKA_ERROR_LIMIT ||
            report.changed || center_id != HENKA_AUTHORING_INVALID_ID ||
            memcmp(&before, &after, sizeof(before)) != 0 ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("poke face operation");
}

static int test_poke_faces_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f},
        {6.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    const henka_vec2 uvs[4] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id center_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report;
    size_t center_count = 0U;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index % 4U], 11U, &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    {
        const henka_authoring_vertex_id first_face[4] = {
            vertices[0], vertices[1], vertices[2], vertices[3]};
        const henka_authoring_vertex_id second_face[4] = {
            vertices[4], vertices[5], vertices[6], vertices[7]};
        if (henka_authoring_mesh_add_face(mesh, first_face, 4U, 11U, true, &face_ids[0]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_face(mesh, second_face, 4U, 11U, true, &face_ids[1]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 2U; ++index)
    {
        size_t corner;
        for (corner = 0U; corner < 4U; ++corner)
        {
            if (henka_authoring_mesh_set_face_corner_uv(mesh, face_ids[index], corner, uvs[corner]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_poke_faces(
            mesh, face_ids, 2U, center_ids, 2U, &center_count, &report) != HENKA_SUCCESS ||
        center_count != 2U || !report.changed || report.created_vertices != 2U ||
        report.created_edges != 8U || report.created_faces != 6U ||
        center_ids[0] == HENKA_AUTHORING_INVALID_ID || center_ids[1] == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 2U || after.edges != before.edges + 8U ||
        after.faces != before.faces + 6U ||
        henka_authoring_mesh_get_vertex(mesh, center_ids[0]) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, center_ids[1]) == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_authoring_mesh_desc shared_desc = {16U, 32U, 16U, 8U};
        henka_authoring_vertex_id shared_vertices[7];
        henka_authoring_face_id shared_faces[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_mesh_counts shared_before;
        henka_authoring_mesh_counts shared_after;
        size_t shared_count = 99U;
        if (henka_authoring_mesh_create(&shared_desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 7U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, positions[index], uvs[index % 4U], 11U, &shared_vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        {
            const henka_authoring_vertex_id first_face[4] = {
                shared_vertices[0], shared_vertices[1], shared_vertices[2], shared_vertices[3]};
            const henka_authoring_vertex_id shared_face[4] = {
                shared_vertices[2], shared_vertices[4], shared_vertices[5], shared_vertices[6]};
            if (henka_authoring_mesh_add_face(mesh, first_face, 4U, 11U, true, &shared_faces[0]) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_face(mesh, shared_face, 4U, 11U, true, &shared_faces[1]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        shared_before = henka_authoring_mesh_get_counts(mesh);
        center_ids[0] = HENKA_AUTHORING_INVALID_ID;
        center_ids[1] = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_poke_faces(
                mesh, shared_faces, 2U, center_ids, 2U, &shared_count, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
            shared_count != 0U || report.changed || center_ids[0] != HENKA_AUTHORING_INVALID_ID ||
            center_ids[1] != HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
        shared_after = henka_authoring_mesh_get_counts(mesh);
        if (memcmp(&shared_before, &shared_after, sizeof(shared_before)) != 0 ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }

    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_authoring_mesh_desc connected_desc = {16U, 32U, 16U, 8U};
        const henka_vec3 connected_positions[6] = {
            {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
            {0.0f, 2.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
        henka_authoring_vertex_id connected_vertices[6];
        henka_authoring_face_id connected_faces[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_mesh_counts connected_before;
        henka_authoring_mesh_counts connected_after;
        size_t connected_count = 0U;
        if (henka_authoring_mesh_create(&connected_desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 6U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh,
                    connected_positions[index],
                    uvs[index % 4U],
                    11U,
                    &connected_vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        {
            const henka_authoring_vertex_id first_face[4] = {
                connected_vertices[0], connected_vertices[1],
                connected_vertices[2], connected_vertices[3]};
            const henka_authoring_vertex_id adjacent_face[4] = {
                connected_vertices[1], connected_vertices[4],
                connected_vertices[5], connected_vertices[2]};
            if (henka_authoring_mesh_add_face(
                    mesh, first_face, 4U, 11U, true, &connected_faces[0]) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_face(
                    mesh, adjacent_face, 4U, 11U, true, &connected_faces[1]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        for (index = 0U; index < 2U; ++index)
        {
            size_t corner;
            for (corner = 0U; corner < 4U; ++corner)
            {
                if (henka_authoring_mesh_set_face_corner_uv(
                        mesh, connected_faces[index], corner, uvs[corner]) != HENKA_SUCCESS)
                {
                    goto cleanup;
                }
            }
        }
        connected_before = henka_authoring_mesh_get_counts(mesh);
        center_ids[0] = HENKA_AUTHORING_INVALID_ID;
        center_ids[1] = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_poke_faces(
                mesh,
                connected_faces,
                2U,
                center_ids,
                2U,
                &connected_count,
                &report) != HENKA_SUCCESS ||
            connected_count != 2U || !report.changed || report.created_vertices != 2U ||
            report.created_edges != 8U || report.created_faces != 6U ||
            center_ids[0] == HENKA_AUTHORING_INVALID_ID ||
            center_ids[1] == HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
        connected_after = henka_authoring_mesh_get_counts(mesh);
        if (connected_after.vertices != connected_before.vertices + 2U ||
            connected_after.edges != connected_before.edges + 8U ||
            connected_after.faces != connected_before.faces + 6U ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        henka_authoring_mesh_destroy(mesh);
        mesh = NULL;
    }
    {
        const henka_authoring_mesh_desc capacity_desc = {8U, 16U, 2U, 8U};
        size_t capacity_count = 99U;
        if (henka_authoring_mesh_create(&capacity_desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 8U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, positions[index], uvs[index % 4U], 11U, &vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        {
            const henka_authoring_vertex_id first_face[4] = {
                vertices[0], vertices[1], vertices[2], vertices[3]};
            const henka_authoring_vertex_id second_face[4] = {
                vertices[4], vertices[5], vertices[6], vertices[7]};
            if (henka_authoring_mesh_add_face(mesh, first_face, 4U, 11U, true, &face_ids[0]) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_face(mesh, second_face, 4U, 11U, true, &face_ids[1]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        before = henka_authoring_mesh_get_counts(mesh);
        center_ids[0] = HENKA_AUTHORING_INVALID_ID;
        center_ids[1] = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_poke_faces(
                mesh, face_ids, 2U, center_ids, 2U, &capacity_count, &report) != HENKA_ERROR_LIMIT ||
            capacity_count != 0U || report.changed || center_ids[0] != HENKA_AUTHORING_INVALID_ID ||
            center_ids[1] != HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
        after = henka_authoring_mesh_get_counts(mesh);
        if (memcmp(&before, &after, sizeof(before)) != 0 || !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("multi-face poke operation");
}

static int test_triangulate_face_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    const henka_vec3 positions[5] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
        {1.0f, 0.75f, 0.0f}, {0.0f, 2.0f, 0.0f}};
    const henka_vec2 uvs[5] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.5f, 0.375f}, {0.0f, 1.0f}};
    const henka_vec3 non_planar_positions[4] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.1f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[5];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report;
    const henka_authoring_face* face;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 5U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 7U, &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(mesh, vertices, 5U, 7U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 5U; ++index)
    {
        if (henka_authoring_mesh_set_face_corner_uv(mesh, face_id, index, uvs[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 5U || before.edges != 5U || before.faces != 1U ||
        henka_authoring_mesh_triangulate_face(mesh, face_id, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 0U || report.created_edges != 2U ||
        report.created_faces != 2U || report.removed_vertices != 0U ||
        report.removed_edges != 0U || report.removed_faces != 0U ||
        report.primary_face_id != face_id)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    face = henka_authoring_mesh_get_face(mesh, face_id);
    if (after.vertices != 5U || after.edges != 7U || after.faces != 3U ||
        face == NULL || face->corner_count != 3U || face->material_region != 7U ||
        !face->smooth || face->vertices[0] == HENKA_AUTHORING_INVALID_ID ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < face->corner_count; ++index)
    {
        size_t source_index;
        for (source_index = 0U; source_index < 5U; ++source_index)
        {
            if (face->vertices[index] == vertices[source_index]) break;
        }
        if (source_index == 5U || face->uvs[index].x != uvs[source_index].x ||
            face->uvs[index].y != uvs[source_index].y)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < after.faces; ++index)
    {
        henka_authoring_face_id active_id;
        const henka_authoring_face* active_face;
        if (henka_authoring_mesh_get_face_id_at(mesh, index, &active_id) != HENKA_SUCCESS ||
            (active_face = henka_authoring_mesh_get_face(mesh, active_id)) == NULL ||
            active_face->corner_count != 3U || active_face->material_region != 7U ||
            !active_face->smooth)
        {
            goto cleanup;
        }
    }

    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh,
                non_planar_positions[index],
                (henka_vec2){0.0f, 0.0f},
                3U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    face_id = HENKA_AUTHORING_INVALID_ID;
    if (henka_authoring_mesh_add_face(mesh, vertices, 4U, 3U, false, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_triangulate_face(mesh, face_id, &report) != HENKA_ERROR_INVALID_ARGUMENT)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    face = henka_authoring_mesh_get_face(mesh, face_id);
    if (report.changed || before.vertices != after.vertices || before.edges != after.edges ||
        before.faces != after.faces || face == NULL || face->corner_count != 4U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("triangulate face operation");
}

static int test_triangulate_face_on_closed_mesh_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_face* face;
    henka_result operation_result;
    int result = 0;

    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 8U || before.edges != 12U || before.faces != 6U)
    {
        goto cleanup;
    }

    operation_result = henka_authoring_mesh_triangulate_face(mesh, face_id, &report);
    if (operation_result != HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(mesh);
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (memcmp(&before, &after, sizeof(before)) != 0 || face == NULL ||
            face->corner_count != 4U || !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        (void)fprintf(stderr,
            "closed-manifold face triangulation rejected valid face: result=%d\n",
            (int)operation_result);
        goto cleanup;
    }

    after = henka_authoring_mesh_get_counts(mesh);
    face = henka_authoring_mesh_get_face(mesh, face_id);
    if (!report.changed || report.created_edges != 1U || report.created_faces != 1U ||
        after.vertices != before.vertices || after.edges != before.edges + 1U ||
        after.faces != before.faces + 1U || face == NULL || face->corner_count != 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("triangulate face on closed manifold operation");
}

static int test_rip_vertex_from_large_face_operation(void)
{
    enum { CORNERS = 40 };
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 48U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id polygon_vertices[CORNERS];
    henka_authoring_vertex_id attached_vertices[2];
    henka_authoring_vertex_id split_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id polygon_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id attached_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result rip_result;
    henka_vec3 original_position;
    henka_vec2 original_uv;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < CORNERS; ++index)
    {
        const float angle = 6.2831853071795864769f * (float)index /
            (float)CORNERS;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 13U,
                &polygon_vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, polygon_vertices, CORNERS, 13U, true,
            &polygon_face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 0.0f, 1.0f}, (henka_vec2){1.0f, 0.0f},
            13U, &attached_vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){2.0f, 0.0f, 1.0f}, (henka_vec2){2.0f, 0.0f},
            13U, &attached_vertices[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_vertex_id attached_face_vertices[3] = {
            polygon_vertices[0], attached_vertices[0], attached_vertices[1]};
        const henka_authoring_face* polygon_face =
            henka_authoring_mesh_get_face(mesh, polygon_face_id);
        if (polygon_face == NULL || polygon_face->corner_count != CORNERS ||
            henka_authoring_mesh_add_face(
                mesh, attached_face_vertices, 3U, 13U, true,
                &attached_face_id) != HENKA_SUCCESS ||
            (polygon_face = henka_authoring_mesh_get_face(mesh, polygon_face_id)) == NULL)
        {
            goto cleanup;
        }
        original_position = henka_authoring_mesh_get_vertex(mesh, polygon_vertices[0])->position;
        original_uv = polygon_face->uvs[0];
        if (henka_authoring_mesh_set_edge_hard(mesh, polygon_face->edges[0], true) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(mesh, polygon_face->edges[0], true) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_hard(
                mesh, polygon_face->edges[CORNERS - 1U], true) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(
                mesh, polygon_face->edges[CORNERS - 1U], true) != HENKA_SUCCESS ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    rip_result = henka_authoring_mesh_rip_vertex_face(
        mesh, polygon_vertices[0], polygon_face_id, &split_vertex, &report);
    if (rip_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr, "vertex rip rejected a valid %u-corner face: result=%d\n",
            (unsigned)CORNERS, (int)rip_result);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_face* polygon_face =
            henka_authoring_mesh_get_face(mesh, polygon_face_id);
        const henka_authoring_face* attached_face =
            henka_authoring_mesh_get_face(mesh, attached_face_id);
        const henka_authoring_vertex* created =
            henka_authoring_mesh_get_vertex(mesh, split_vertex);
        if (split_vertex == HENKA_AUTHORING_INVALID_ID || created == NULL ||
            created->material_region != 13U ||
            henka_vec3_length(henka_vec3_subtract(
                created->position, original_position)) > 0.0001f ||
            polygon_face == NULL || polygon_face->corner_count != CORNERS ||
            polygon_face->vertices[0] != split_vertex ||
            polygon_face->material_region != 13U || !polygon_face->smooth ||
            fabsf(polygon_face->uvs[0].x - original_uv.x) > 0.0001f ||
            fabsf(polygon_face->uvs[0].y - original_uv.y) > 0.0001f ||
            attached_face == NULL || attached_face->vertices[0] != polygon_vertices[0] ||
            after.vertices != before.vertices + 1U || after.edges != before.edges ||
            after.faces != before.faces || !report.changed ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        {
            const henka_authoring_edge* first = henka_authoring_mesh_get_edge(
                mesh, polygon_face->edges[0]);
            const henka_authoring_edge* last = henka_authoring_mesh_get_edge(
                mesh, polygon_face->edges[CORNERS - 1U]);
            if (first == NULL || last == NULL || !first->hard || !first->seam ||
                !last->hard || !last->seam)
            {
                goto cleanup;
            }
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("vertex rip from large polygon");
}

static int test_connect_vertices_across_large_face_operation(void)
{
    enum { CORNERS = 40 };
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 48U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNERS];
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id connected_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result connect_result;
    size_t face_ordinal;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < CORNERS; ++index)
    {
        const float angle = 6.2831853071795864769f * (float)index /
            (float)CORNERS;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 17U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, CORNERS, 17U, true, &source_face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    connect_result = henka_authoring_mesh_connect_vertices(
            mesh, vertices[0], vertices[CORNERS / 2U],
            &connected_face_id, &report);
    if (connect_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "connect rejected a valid %u-corner polygon diagonal: result=%d\n",
            (unsigned)CORNERS, (int)connect_result);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (connected_face_id == HENKA_AUTHORING_INVALID_ID || !report.changed ||
        after.vertices != before.vertices || after.edges != before.edges + 1U ||
        after.faces != before.faces + 1U ||
        henka_authoring_mesh_get_face(mesh, source_face_id) == NULL ||
        henka_authoring_mesh_get_face(mesh, source_face_id)->corner_count != CORNERS / 2U + 1U ||
        henka_authoring_mesh_get_face(mesh, connected_face_id) == NULL ||
        henka_authoring_mesh_get_face(mesh, connected_face_id)->corner_count != CORNERS / 2U + 1U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (face_ordinal = 0U; face_ordinal < after.faces; ++face_ordinal)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_ordinal, &face_id) != HENKA_SUCCESS ||
            (face = henka_authoring_mesh_get_face(mesh, face_id)) == NULL ||
            face->material_region != 17U || !face->smooth)
        {
            goto cleanup;
        }
        for (index = 0U; index < face->corner_count; ++index)
        {
            if (!isfinite(face->uvs[index].x) || !isfinite(face->uvs[index].y))
            {
                goto cleanup;
            }
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("connect vertices across large face");
}

static int test_dissolve_vertex_on_large_face_operation(void)
{
    enum { CORNER_COUNT = 40, REMOVED_CORNER = 7 };
    const henka_authoring_mesh_desc desc = {64U, 128U, 16U, 48U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_face* face;
    size_t index;
    size_t output_corner = 0U;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f * (float)index /
            (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 41U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, (size_t)CORNER_COUNT, 41U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != (size_t)CORNER_COUNT || before.edges != (size_t)CORNER_COUNT ||
        before.faces != 1U ||
        henka_authoring_mesh_dissolve_vertices(
            mesh, &vertices[REMOVED_CORNER], 1U, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    after = henka_authoring_mesh_get_counts(mesh);
    face = henka_authoring_mesh_get_face(mesh, face_id);
    if (!report.changed || report.removed_vertices != 1U || report.removed_edges != 1U ||
        report.removed_faces != 0U || after.vertices != before.vertices - 1U ||
        after.edges != before.edges - 1U || after.faces != before.faces || face == NULL ||
        face->corner_count != (size_t)CORNER_COUNT - 1U || face->material_region != 41U ||
        !face->smooth)
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)CORNER_COUNT; ++index)
    {
        const henka_authoring_vertex* vertex;
        if (index == (size_t)REMOVED_CORNER)
        {
            continue;
        }
        vertex = henka_authoring_mesh_get_vertex(mesh, vertices[index]);
        if (face->vertices[output_corner] != vertices[index] || vertex == NULL ||
            vertex->material_region != 41U ||
            !isfinite(face->uvs[output_corner].x) || !isfinite(face->uvs[output_corner].y) ||
            face->uvs[output_corner].x != vertex->position.x ||
            face->uvs[output_corner].y != vertex->position.y)
        {
            goto cleanup;
        }
        ++output_corner;
    }
    if (output_corner != face->corner_count ||
        henka_authoring_mesh_get_vertex(mesh, vertices[REMOVED_CORNER]) != NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("dissolve vertex on large face");
}

/* A triangle fan may have identical neighboring corner UVs but distinct
 * center-corner UVs. Explicit radial seams also have authority independent
 * of coincident UV coordinates. Neither may be silently erased. */
static int test_dissolve_vertex_uv_seam_case(bool explicit_seam)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    const henka_vec3 positions[5] = {{0,0,0},{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id ids[5];
    henka_authoring_face_id faces[4];
    henka_authoring_edge_id radial;
    henka_authoring_mesh_counts before;
    henka_authoring_modeling_report report = {0};
    henka_vec2 center_uv;
    int result = 0;
    if (henka_authoring_mesh_create(&desc,&mesh)!=HENKA_SUCCESS) goto cleanup;
    for (size_t i=0U;i<5U;++i)
        if (henka_authoring_mesh_add_vertex(mesh,positions[i],
                (henka_vec2){positions[i].x,positions[i].y},0U,&ids[i])!=HENKA_SUCCESS) goto cleanup;
    for (size_t i=0U;i<4U;++i)
    {
        const henka_authoring_vertex_id triangle[3]={ids[0],ids[i+1U],ids[1U+(i+1U)%4U]};
        if (henka_authoring_mesh_add_face(mesh,triangle,3U,0U,true,&faces[i])!=HENKA_SUCCESS) goto cleanup;
    }
    radial=henka_authoring_mesh_get_face(mesh,faces[0])->edges[0];
    if (explicit_seam)
    {
        if (henka_authoring_mesh_set_edge_seam(mesh,radial,true)!=HENKA_SUCCESS) goto cleanup;
    }
    else if (henka_authoring_mesh_set_face_corner_uv(mesh,faces[0],0U,(henka_vec2){0.75f,0.25f})!=HENKA_SUCCESS) goto cleanup;
    before=henka_authoring_mesh_get_counts(mesh);
    {
        const henka_result attempt=henka_authoring_mesh_dissolve_vertices(mesh,&ids[0],1U,&report);
        if (attempt!=HENKA_ERROR_INVALID_ARGUMENT || report.changed || !henka_authoring_mesh_validate(mesh))
        {
            fprintf(stderr,"UV seam dissolve expected rejection; got %s, changed=%d, faces=%zu\n",
                henka_result_to_string(attempt),report.changed,henka_authoring_mesh_get_counts(mesh).faces);
            goto cleanup;
        }
    }
    {
        const henka_authoring_mesh_counts after=henka_authoring_mesh_get_counts(mesh);
        if (after.vertices!=before.vertices || after.edges!=before.edges || after.faces!=before.faces ||
            henka_authoring_mesh_get_vertex(mesh,ids[0])==NULL) goto cleanup;
    }
    for (size_t i=0U;i<4U;++i)
        if (henka_authoring_mesh_get_face(mesh,faces[i])==NULL) goto cleanup;
    if (henka_authoring_mesh_get_face_corner_uv(mesh,faces[0],0U,&center_uv)!=HENKA_SUCCESS ||
        center_uv.x!=(explicit_seam?0.0f:0.75f) || center_uv.y!=(explicit_seam?0.0f:0.25f) ||
        henka_authoring_mesh_edge_is_seam(mesh,radial)!=explicit_seam) goto cleanup;
    /* A continuous fan remains dissolvable after the actual boundary is removed. */
    if (henka_authoring_mesh_set_face_corner_uv(mesh,faces[0],0U,(henka_vec2){0,0})!=HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh,radial,false)!=HENKA_SUCCESS ||
        henka_authoring_mesh_dissolve_vertices(mesh,&ids[0],1U,&report)!=HENKA_SUCCESS ||
        !report.changed || henka_authoring_mesh_get_counts(mesh).faces!=1U ||
        !henka_authoring_mesh_validate(mesh)) goto cleanup;
    result=1;
cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result?1:fail(explicit_seam?"dissolve explicit UV seam":"dissolve discontinuous center UV");
}

static int test_dissolve_high_valence_vertex_operation(void)
{
    enum { SEGMENTS = 40 };
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 48U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id center_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id ring[SEGMENTS];
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_face* face;
    bool seen[SEGMENTS] = {false};
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f},
            17U, &center_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)SEGMENTS; ++index)
    {
        const float angle = 6.2831853071795864769f * (float)index / (float)SEGMENTS;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 17U,
                &ring[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < (size_t)SEGMENTS; ++index)
    {
        const henka_authoring_vertex_id triangle[3] = {
            center_id, ring[index], ring[(index + 1U) % (size_t)SEGMENTS]};
        if (henka_authoring_mesh_add_face(
                mesh, triangle, 3U, 17U, true, &(henka_authoring_face_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != (size_t)SEGMENTS + 1U || before.edges != (size_t)SEGMENTS * 2U ||
        before.faces != (size_t)SEGMENTS ||
        henka_authoring_mesh_dissolve_vertices(mesh, &center_id, 1U, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_get_face_id_at(mesh, 0U, &face_id) != HENKA_SUCCESS ||
            (face = henka_authoring_mesh_get_face(mesh, face_id)) == NULL)
        {
            goto cleanup;
        }
    }
    if (!report.changed || report.removed_vertices != 1U ||
        report.removed_faces != (size_t)SEGMENTS - 1U ||
        after.vertices != (size_t)SEGMENTS || after.edges != (size_t)SEGMENTS ||
        after.faces != 1U || face->corner_count != (size_t)SEGMENTS ||
        face->material_region != 17U || !face->smooth ||
        henka_authoring_mesh_get_vertex(mesh, center_id) != NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < face->corner_count; ++index)
    {
        size_t ring_index;
        const henka_authoring_vertex* vertex =
            henka_authoring_mesh_get_vertex(mesh, face->vertices[index]);
        if (vertex == NULL || face->vertices[index] == center_id ||
            !isfinite(face->uvs[index].x) || !isfinite(face->uvs[index].y) ||
            face->uvs[index].x != vertex->position.x ||
            face->uvs[index].y != vertex->position.y)
        {
            goto cleanup;
        }
        for (ring_index = 0U; ring_index < (size_t)SEGMENTS; ++ring_index)
        {
            if (ring[ring_index] == face->vertices[index]) break;
        }
        if (ring_index == (size_t)SEGMENTS || seen[ring_index])
        {
            goto cleanup;
        }
        seen[ring_index] = true;
    }
    for (index = 0U; index < (size_t)SEGMENTS; ++index)
    {
        if (!seen[index]) goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("dissolve high-valence vertex");
}

static int test_split_edge_on_large_face_operation(void)
{
    enum { CORNER_COUNT = 40 };
    const henka_authoring_mesh_desc desc = {64U, 128U, 16U, 48U};
    const float factor = 0.25f;
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_vertex_id split_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id first_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id second_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id source_first_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id source_second_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_vec3 expected_position;
    henka_vec2 expected_uv;
    const henka_authoring_face* face;
    size_t index;
    size_t split_occurrences = 0U;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f * (float)index /
            (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 29U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, (size_t)CORNER_COUNT, 29U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, face_id);
    if (face == NULL || face->corner_count != (size_t)CORNER_COUNT)
    {
        goto cleanup;
    }
    source_edge_id = face->edges[0];
    {
        const henka_authoring_edge* source_edge =
            henka_authoring_mesh_get_edge(mesh, source_edge_id);
        const henka_authoring_vertex* first_vertex;
        const henka_authoring_vertex* second_vertex;
        if (source_edge == NULL || source_edge->face_count != 1U ||
            henka_authoring_mesh_set_edge_hard(mesh, source_edge_id, true) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(mesh, source_edge_id, true) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        source_first_id = source_edge->vertices[0];
        source_second_id = source_edge->vertices[1];
        first_vertex = henka_authoring_mesh_get_vertex(mesh, source_first_id);
        second_vertex = henka_authoring_mesh_get_vertex(mesh, source_second_id);
        if (first_vertex == NULL || second_vertex == NULL)
        {
            goto cleanup;
        }
        expected_position = (henka_vec3){
            first_vertex->position.x + (second_vertex->position.x - first_vertex->position.x) * factor,
            first_vertex->position.y + (second_vertex->position.y - first_vertex->position.y) * factor,
            first_vertex->position.z + (second_vertex->position.z - first_vertex->position.z) * factor};
        expected_uv = (henka_vec2){
            first_vertex->uv.x + (second_vertex->uv.x - first_vertex->uv.x) * factor,
            first_vertex->uv.y + (second_vertex->uv.y - first_vertex->uv.y) * factor};
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != (size_t)CORNER_COUNT || before.edges != (size_t)CORNER_COUNT ||
        before.faces != 1U ||
        henka_authoring_mesh_split_edge(
            mesh, source_edge_id, factor, &split_vertex_id, &first_edge_id,
            &second_edge_id, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    face = henka_authoring_mesh_get_face(mesh, face_id);
    {
        const henka_authoring_vertex* split_vertex =
            henka_authoring_mesh_get_vertex(mesh, split_vertex_id);
        const henka_authoring_edge* first_edge = henka_authoring_mesh_get_edge(mesh, first_edge_id);
        const henka_authoring_edge* second_edge = henka_authoring_mesh_get_edge(mesh, second_edge_id);
        if (split_vertex_id == HENKA_AUTHORING_INVALID_ID || split_vertex == NULL ||
            fabsf(split_vertex->position.x - expected_position.x) > 0.0001f ||
            fabsf(split_vertex->position.y - expected_position.y) > 0.0001f ||
            fabsf(split_vertex->position.z - expected_position.z) > 0.0001f ||
            fabsf(split_vertex->uv.x - expected_uv.x) > 0.0001f ||
            fabsf(split_vertex->uv.y - expected_uv.y) > 0.0001f ||
            first_edge == NULL || second_edge == NULL || !first_edge->hard ||
            !second_edge->hard || !first_edge->seam || !second_edge->seam ||
            first_edge->face_count != 1U || second_edge->face_count != 1U ||
            !report.changed || report.created_vertices != 1U || report.created_edges != 1U ||
            report.created_faces != 0U || after.vertices != before.vertices + 1U ||
            after.edges != before.edges + 1U || after.faces != before.faces || face == NULL ||
            face->corner_count != (size_t)CORNER_COUNT + 1U ||
            face->material_region != 29U || !face->smooth)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < face->corner_count; ++index)
    {
        if (face->vertices[index] == split_vertex_id)
        {
            const size_t next = (index + 1U) % face->corner_count;
            const size_t previous = (index + face->corner_count - 1U) % face->corner_count;
            if (!((face->vertices[previous] == source_first_id &&
                    face->vertices[next] == source_second_id) ||
                  (face->vertices[previous] == source_second_id &&
                    face->vertices[next] == source_first_id)) ||
                face->uvs[index].x != expected_uv.x || face->uvs[index].y != expected_uv.y)
            {
                goto cleanup;
            }
            ++split_occurrences;
        }
    }
    if (split_occurrences != 1U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("split edge on large face");
}

static int test_split_shared_edge_between_large_faces_operation(void)
{
    enum { CORNER_COUNT = 40, ARC_POINTS = CORNER_COUNT - 2 };
    const henka_authoring_mesh_desc desc = {128U, 256U, 16U, 48U};
    const float pi = 3.14159265358979323846f;
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id first_face_vertices[CORNER_COUNT];
    henka_authoring_vertex_id second_face_vertices[CORNER_COUNT];
    henka_authoring_vertex_id bottom_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id top_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id split_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id first_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id second_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id shared_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id first_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id second_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, -1.0f}, (henka_vec2){0.0f, -1.0f},
            37U, &bottom_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 1.0f}, (henka_vec2){0.0f, 1.0f},
            37U, &top_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    first_face_vertices[0] = bottom_id;
    first_face_vertices[1] = top_id;
    second_face_vertices[0] = top_id;
    second_face_vertices[1] = bottom_id;
    for (index = 0U; index < (size_t)ARC_POINTS; ++index)
    {
        const float t = 1.0f - (float)(index + 1U) / (float)(ARC_POINTS + 1U);
        const henka_vec3 position = {-sinf(pi * t), 0.0f, -cosf(pi * t)};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.z}, 37U,
                &first_face_vertices[index + 2U]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < (size_t)ARC_POINTS; ++index)
    {
        const float t = (float)(index + 1U) / (float)(ARC_POINTS + 1U);
        const henka_vec3 position = {0.0f, sinf(pi * t), -cosf(pi * t)};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.y, position.z}, 37U,
                &second_face_vertices[index + 2U]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, first_face_vertices, (size_t)CORNER_COUNT, 37U, true,
            &first_face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, second_face_vertices, (size_t)CORNER_COUNT, 37U, true,
            &second_face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face(mesh, first_face_id);
        const henka_authoring_edge* shared_edge;
        if (face == NULL || face->corner_count != (size_t)CORNER_COUNT)
        {
            goto cleanup;
        }
        shared_edge_id = face->edges[0];
        shared_edge = henka_authoring_mesh_get_edge(mesh, shared_edge_id);
        if (shared_edge == NULL || shared_edge->face_count != 2U ||
            henka_authoring_mesh_get_face(mesh, second_face_id) == NULL ||
            !henka_authoring_mesh_validate(mesh) ||
            henka_authoring_mesh_set_edge_hard(mesh, shared_edge_id, true) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(mesh, shared_edge_id, true) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != (size_t)CORNER_COUNT * 2U - 2U ||
        before.edges != (size_t)CORNER_COUNT * 2U - 1U || before.faces != 2U ||
        henka_authoring_mesh_split_edge(
            mesh, shared_edge_id, 0.5f, &split_vertex_id, &first_edge_id,
            &second_edge_id, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_vertices != 1U || report.created_edges != 1U ||
        after.vertices != before.vertices + 1U || after.edges != before.edges + 1U ||
        after.faces != before.faces ||
        henka_authoring_mesh_get_face(mesh, first_face_id) == NULL ||
        henka_authoring_mesh_get_face(mesh, second_face_id) == NULL ||
        henka_authoring_mesh_get_face(mesh, first_face_id)->corner_count != (size_t)CORNER_COUNT + 1U ||
        henka_authoring_mesh_get_face(mesh, second_face_id)->corner_count != (size_t)CORNER_COUNT + 1U ||
        !henka_authoring_mesh_get_edge(mesh, first_edge_id)->hard ||
        !henka_authoring_mesh_get_edge(mesh, second_edge_id)->hard ||
        !henka_authoring_mesh_get_edge(mesh, first_edge_id)->seam ||
        !henka_authoring_mesh_get_edge(mesh, second_edge_id)->seam ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("split shared edge between large faces");
}

static int test_split_edge_respects_descriptor_capacity(void)
{
    enum { CORNER_COUNT = 48 };
    const henka_authoring_mesh_desc desc = {64U, 128U, 16U, CORNER_COUNT};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_vertex_id split_vertex_id = 123U;
    henka_authoring_edge_id first_edge_id = 124U;
    henka_authoring_edge_id second_edge_id = 125U;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f * (float)index /
            (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 43U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, (size_t)CORNER_COUNT, 43U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_split_edge(
            mesh, henka_authoring_mesh_get_face(mesh, face_id)->edges[0], 0.5f,
            &split_vertex_id, &first_edge_id, &second_edge_id, &report) != HENKA_ERROR_LIMIT ||
        split_vertex_id != HENKA_AUTHORING_INVALID_ID ||
        first_edge_id != HENKA_AUTHORING_INVALID_ID ||
        second_edge_id != HENKA_AUTHORING_INVALID_ID || report.changed ||
        (after = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &after, sizeof(before)) != 0) ||
        henka_authoring_mesh_get_face(mesh, face_id) == NULL ||
        henka_authoring_mesh_get_face(mesh, face_id)->corner_count != (size_t)CORNER_COUNT ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("split edge descriptor capacity");
}

static int test_split_many_loose_edges_operation(void)
{
    enum { EDGE_COUNT = 40 };
    const henka_authoring_mesh_desc desc = {128U, 128U, 8U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id endpoints[EDGE_COUNT][2];
    henka_authoring_vertex_id split_vertices[EDGE_COUNT];
    henka_authoring_edge_id edge_ids[EDGE_COUNT];
    henka_authoring_edge_id first_edges[EDGE_COUNT];
    henka_authoring_edge_id second_edges[EDGE_COUNT];
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)EDGE_COUNT; ++index)
    {
        const float x = (float)index * 3.0f;
        if (henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x, 0.0f, 0.0f}, (henka_vec2){x, 0.0f}, 53U,
                &endpoints[index][0]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x + 2.0f, 0.0f, 0.0f}, (henka_vec2){x + 2.0f, 0.0f},
                53U, &endpoints[index][1]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_edge(
                mesh, endpoints[index][0], endpoints[index][1], true,
                &edge_ids[index]) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(mesh, edge_ids[index], true) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != (size_t)EDGE_COUNT * 2U || before.edges != (size_t)EDGE_COUNT ||
        before.faces != 0U ||
        henka_authoring_mesh_split_loose_edges(
            mesh, edge_ids, EDGE_COUNT, split_vertices, first_edges, second_edges,
            &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_vertices != (size_t)EDGE_COUNT ||
        report.created_edges != (size_t)EDGE_COUNT || report.created_faces != 0U ||
        after.vertices != before.vertices + (size_t)EDGE_COUNT ||
        after.edges != before.edges + (size_t)EDGE_COUNT || after.faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)EDGE_COUNT; ++index)
    {
        const henka_authoring_vertex* first_vertex =
            henka_authoring_mesh_get_vertex(mesh, endpoints[index][0]);
        const henka_authoring_vertex* second_vertex =
            henka_authoring_mesh_get_vertex(mesh, endpoints[index][1]);
        const henka_authoring_vertex* split_vertex =
            henka_authoring_mesh_get_vertex(mesh, split_vertices[index]);
        const henka_authoring_edge* first_edge =
            henka_authoring_mesh_get_edge(mesh, first_edges[index]);
        const henka_authoring_edge* second_edge =
            henka_authoring_mesh_get_edge(mesh, second_edges[index]);
        if (first_vertex == NULL || second_vertex == NULL || split_vertex == NULL ||
            first_edge == NULL || second_edge == NULL ||
            fabsf(split_vertex->position.x - (first_vertex->position.x + second_vertex->position.x) * 0.5f) > 0.0001f ||
            fabsf(split_vertex->uv.x - (first_vertex->uv.x + second_vertex->uv.x) * 0.5f) > 0.0001f ||
            first_edge->face_count != 0U || second_edge->face_count != 0U ||
            !first_edge->hard || !second_edge->hard || !first_edge->seam || !second_edge->seam ||
            !((first_edge->vertices[0] == endpoints[index][0] &&
                first_edge->vertices[1] == split_vertices[index]) ||
              (first_edge->vertices[1] == endpoints[index][0] &&
                first_edge->vertices[0] == split_vertices[index])) ||
            !((second_edge->vertices[0] == endpoints[index][1] &&
                second_edge->vertices[1] == split_vertices[index]) ||
              (second_edge->vertices[1] == endpoints[index][1] &&
                second_edge->vertices[0] == split_vertices[index])))
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("split many loose edges");
}

static int test_split_loose_edges_large_batch_scales(void)
{
    enum { EDGE_COUNT = 2048U };
    const henka_authoring_mesh_desc desc = {8192U, 8192U, 1U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id* edge_ids = NULL;
    henka_authoring_vertex_id* split_vertex_ids = NULL;
    henka_authoring_edge_id* first_edge_ids = NULL;
    henka_authoring_edge_id* second_edge_ids = NULL;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    clock_t start;
    clock_t finish;
    size_t index;
    int result = 0;

    edge_ids = henka_malloc((size_t)EDGE_COUNT * sizeof(*edge_ids));
    split_vertex_ids = henka_malloc((size_t)EDGE_COUNT * sizeof(*split_vertex_ids));
    first_edge_ids = henka_malloc((size_t)EDGE_COUNT * sizeof(*first_edge_ids));
    second_edge_ids = henka_malloc((size_t)EDGE_COUNT * sizeof(*second_edge_ids));
    if (edge_ids == NULL || split_vertex_ids == NULL || first_edge_ids == NULL ||
        second_edge_ids == NULL || henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)EDGE_COUNT; ++index)
    {
        const float x = (float)index * 3.0f;
        henka_authoring_vertex_id first_vertex_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_vertex_id second_vertex_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x, 0.0f, 0.0f}, (henka_vec2){x, 0.0f}, 71U,
                &first_vertex_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x + 2.0f, 0.0f, 0.0f},
                (henka_vec2){x + 2.0f, 0.0f}, 71U, &second_vertex_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_edge(
                mesh, first_vertex_id, second_vertex_id, true, &edge_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    start = clock();
    if (start == (clock_t)-1 || henka_authoring_mesh_split_loose_edges(
            mesh, edge_ids, (size_t)EDGE_COUNT, split_vertex_ids, first_edge_ids,
            second_edge_ids, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    finish = clock();
    if (finish == (clock_t)-1 || finish < start)
    {
        goto cleanup;
    }
    if (((double)(finish - start) / (double)CLOCKS_PER_SEC) > 8.0)
    {
        (void)fprintf(stderr,
            "large loose-edge split batch exceeded 8 CPU seconds: %.3f\n",
            (double)(finish - start) / (double)CLOCKS_PER_SEC);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_vertices != (size_t)EDGE_COUNT ||
        report.created_edges != (size_t)EDGE_COUNT || report.created_faces != 0U ||
        after.vertices != before.vertices + (size_t)EDGE_COUNT ||
        after.edges != before.edges + (size_t)EDGE_COUNT || after.faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)EDGE_COUNT; ++index)
    {
        if (split_vertex_ids[index] == HENKA_AUTHORING_INVALID_ID ||
            first_edge_ids[index] == HENKA_AUTHORING_INVALID_ID ||
            second_edge_ids[index] == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_get_vertex(mesh, split_vertex_ids[index]) == NULL ||
            henka_authoring_mesh_get_edge(mesh, first_edge_ids[index]) == NULL ||
            henka_authoring_mesh_get_edge(mesh, second_edge_ids[index]) == NULL)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    henka_free(second_edge_ids);
    henka_free(first_edge_ids);
    henka_free(split_vertex_ids);
    henka_free(edge_ids);
    return result ? 1 : fail("large loose-edge split batch scaling");
}

static int test_authoring_operations_above_32_corners(void)
{
    enum { CORNER_COUNT = 40 };
    const char* path = "build/test_tmp/authoring_mesh_large_polygon_v7.hams";
    const henka_authoring_mesh_desc desc = {
        128U, 256U, 64U, (size_t)CORNER_COUNT + 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* large_roundtrip = NULL;
    henka_authoring_mesh* batch_triangulated_mesh = NULL;
    henka_authoring_mesh* subdivided_mesh = NULL;
    henka_authoring_mesh* batch_subdivided_mesh = NULL;
    henka_authoring_mesh* poked_mesh = NULL;
    henka_authoring_mesh* extruded_mesh = NULL;
    henka_authoring_mesh* inset_mesh = NULL;
    henka_authoring_mesh* merged_mesh = NULL;
    henka_authoring_mesh* dissolved_mesh = NULL;
    henka_authoring_mesh* loaded = NULL;
    henka_authoring_mesh* legacy_destination = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_vertex_id marker_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_render_vertex rendered_vertices[CORNER_COUNT];
    uint32_t rendered_indices[(CORNER_COUNT - 2) * 3];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id center_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id batch_center_ids[1] = {HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id merge_survivors[1] = {HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id attached_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id poke_center_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id duplicated_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id extruded_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id inset_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id attached_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_modeling_report batch_triangulate_report = {0};
    henka_authoring_modeling_report batch_subdivide_report = {0};
    henka_authoring_modeling_report poke_report = {0};
    henka_authoring_modeling_report merge_report = {0};
    henka_authoring_modeling_report dissolve_report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts loaded_counts;
    henka_authoring_mesh_desc loaded_desc;
    henka_authoring_render_data rendered = {
        rendered_vertices,
        CORNER_COUNT,
        0U,
        rendered_indices,
        (CORNER_COUNT - 2) * 3,
        0U, NULL, 0U, 0U};
    unsigned char header[8] = {0U};
    FILE* file = NULL;
    henka_result operation_result;
    henka_result duplicate_result;
    const size_t corner_count = (size_t)CORNER_COUNT;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "mesh creation rejected a descriptor for a %zu-corner face\n",
            corner_count);
        goto cleanup;
    }
    for (index = 0U; index < corner_count; ++index)
    {
        const float angle = 6.2831853071795864769f * (float)index /
            (float)corner_count;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 23U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, corner_count, 23U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != corner_count || before.edges != corner_count || before.faces != 1U)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_save_file(mesh, path) != HENKA_SUCCESS ||
        (file = test_open_file(path, "rb")) == NULL ||
        fread(header, sizeof(header), 1U, file) != 1U ||
        memcmp(header, "HAMS\x08\0\0\0", sizeof(header)) != 0)
    {
        goto cleanup;
    }
    if (fclose(file) != 0)
    {
        file = NULL;
        goto cleanup;
    }
    file = NULL;
    if (henka_authoring_mesh_load_file_new(path, &large_roundtrip) != HENKA_SUCCESS ||
        large_roundtrip == NULL ||
        henka_authoring_mesh_get_desc(large_roundtrip).max_face_corners != desc.max_face_corners ||
        henka_authoring_mesh_get_counts(large_roundtrip).faces != 1U ||
        henka_authoring_mesh_get_face(large_roundtrip, face_id) == NULL ||
        henka_authoring_mesh_get_face(large_roundtrip, face_id)->corner_count != corner_count ||
        henka_authoring_mesh_get_face(large_roundtrip, face_id)->material_region != 23U ||
        !henka_authoring_mesh_get_face(large_roundtrip, face_id)->smooth ||
        !henka_authoring_mesh_validate(large_roundtrip) ||
        henka_authoring_mesh_evaluate(large_roundtrip, &rendered) != HENKA_SUCCESS ||
        rendered.vertex_count != corner_count ||
        rendered.index_count != (corner_count - 2U) * 3U)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_clone(large_roundtrip, &batch_triangulated_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_mesh_counts batch_before =
            henka_authoring_mesh_get_counts(batch_triangulated_mesh);
        henka_authoring_mesh_counts batch_after;
        operation_result = henka_authoring_mesh_triangulate_faces(
            batch_triangulated_mesh, &face_id, 1U, &batch_triangulate_report);
        if (operation_result != HENKA_SUCCESS)
        {
            (void)fprintf(stderr,
                "batch triangulation rejected a persisted %zu-corner face: result=%d\n",
                corner_count,
                (int)operation_result);
            goto cleanup;
        }
        batch_after = henka_authoring_mesh_get_counts(batch_triangulated_mesh);
        if (!batch_triangulate_report.changed ||
            batch_triangulate_report.created_edges != corner_count - 3U ||
            batch_triangulate_report.created_faces != corner_count - 3U ||
            batch_after.vertices != batch_before.vertices ||
            batch_after.edges != batch_before.edges + corner_count - 3U ||
            batch_after.faces != batch_before.faces + corner_count - 3U ||
            henka_authoring_mesh_get_face(batch_triangulated_mesh, face_id) == NULL ||
            henka_authoring_mesh_get_face(batch_triangulated_mesh, face_id)->corner_count != 3U ||
            !henka_authoring_mesh_validate(batch_triangulated_mesh))
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_project_face_uv(
            large_roundtrip, face_id, HENKA_AUTHORING_UV_PROJECT_Z) != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "planar UV projection rejected a persisted %zu-corner face\n",
            corner_count);
        goto cleanup;
    }
    for (index = 0U; index < corner_count; ++index)
    {
        const henka_vec2 uv = henka_authoring_mesh_get_face(
            large_roundtrip, face_id)->uvs[index];
        if (!isfinite(uv.x) || !isfinite(uv.y) || uv.x < 0.0f || uv.x > 1.0f ||
            uv.y < 0.0f || uv.y > 1.0f)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_clone(large_roundtrip, &subdivided_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    operation_result = henka_authoring_mesh_subdivide_face(
        subdivided_mesh, face_id, &center_vertex_id);
    if (operation_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "single-face subdivision rejected a persisted %zu-corner face: result=%d\n",
            corner_count,
            (int)operation_result);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(subdivided_mesh);
    {
        const henka_authoring_vertex* center_vertex =
            henka_authoring_mesh_get_vertex(subdivided_mesh, center_vertex_id);
        if (center_vertex_id == HENKA_AUTHORING_INVALID_ID || center_vertex == NULL ||
            center_vertex->material_region != 23U ||
            fabsf(center_vertex->position.x) > 0.0001f ||
            fabsf(center_vertex->position.y) > 0.0001f ||
            fabsf(center_vertex->position.z) > 0.0001f ||
            after.vertices != corner_count * 2U + 1U ||
            after.edges != corner_count * 3U || after.faces != corner_count ||
            !henka_authoring_mesh_validate(subdivided_mesh))
        {
            goto cleanup;
        }
    }
    {
        size_t face_ordinal;
        for (face_ordinal = 0U; face_ordinal < after.faces; ++face_ordinal)
        {
            henka_authoring_face_id subdivided_face_id = HENKA_AUTHORING_INVALID_ID;
            const henka_authoring_face* subdivided_face;
            if (henka_authoring_mesh_get_face_id_at(
                    subdivided_mesh, face_ordinal, &subdivided_face_id) != HENKA_SUCCESS ||
                (subdivided_face = henka_authoring_mesh_get_face(
                    subdivided_mesh, subdivided_face_id)) == NULL ||
                subdivided_face->corner_count != 4U ||
                subdivided_face->material_region != 23U || !subdivided_face->smooth)
            {
                goto cleanup;
            }
            for (index = 0U; index < subdivided_face->corner_count; ++index)
            {
                if (!isfinite(subdivided_face->uvs[index].x) ||
                    !isfinite(subdivided_face->uvs[index].y))
                {
                    goto cleanup;
                }
            }
        }
    }
    if (henka_authoring_mesh_clone(large_roundtrip, &batch_subdivided_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        size_t batch_center_count = 0U;
        operation_result = henka_authoring_mesh_subdivide_faces(
            batch_subdivided_mesh,
            &face_id,
            1U,
            batch_center_ids,
            1U,
            &batch_center_count,
            &batch_subdivide_report);
        if (operation_result != HENKA_SUCCESS)
        {
            (void)fprintf(stderr,
                "batch subdivision rejected a single valid %zu-corner face: result=%d\n",
                corner_count,
                (int)operation_result);
            goto cleanup;
        }
        after = henka_authoring_mesh_get_counts(batch_subdivided_mesh);
        if (batch_center_count != 1U ||
            batch_center_ids[0] == HENKA_AUTHORING_INVALID_ID ||
            !batch_subdivide_report.changed || after.vertices != corner_count * 2U + 1U ||
            after.edges != corner_count * 3U || after.faces != corner_count ||
            !henka_authoring_mesh_validate(batch_subdivided_mesh))
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_clone(large_roundtrip, &poked_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(poked_mesh);
    operation_result = henka_authoring_mesh_poke_face(
        poked_mesh, face_id, &poke_center_id, &poke_report);
    if (operation_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "single-face poke rejected a persisted %zu-corner face: result=%d\n",
            corner_count,
            (int)operation_result);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(poked_mesh);
    if (!poke_report.changed || poke_report.primary_face_id != face_id ||
        poke_report.created_vertices != 1U || poke_report.created_edges != corner_count ||
        poke_report.created_faces != corner_count - 1U || poke_report.removed_vertices != 0U ||
        poke_report.removed_edges != 0U || poke_report.removed_faces != 0U ||
        poke_center_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_vertex(poked_mesh, poke_center_id) == NULL ||
        henka_authoring_mesh_get_vertex(poked_mesh, poke_center_id)->material_region != 23U ||
        after.vertices != before.vertices + 1U || after.edges != before.edges + corner_count ||
        after.faces != corner_count || !henka_authoring_mesh_validate(poked_mesh))
    {
        goto cleanup;
    }
    {
        size_t face_ordinal;
        for (face_ordinal = 0U; face_ordinal < after.faces; ++face_ordinal)
        {
            henka_authoring_face_id poked_face_id = HENKA_AUTHORING_INVALID_ID;
            const henka_authoring_face* poked_face;
            bool contains_center = false;
            size_t corner;
            if (henka_authoring_mesh_get_face_id_at(
                    poked_mesh, face_ordinal, &poked_face_id) != HENKA_SUCCESS ||
                (poked_face = henka_authoring_mesh_get_face(
                    poked_mesh, poked_face_id)) == NULL ||
                poked_face->corner_count != 3U ||
                poked_face->material_region != 23U || !poked_face->smooth)
            {
                goto cleanup;
            }
            for (corner = 0U; corner < poked_face->corner_count; ++corner)
            {
                if (poked_face->vertices[corner] == poke_center_id) contains_center = true;
                if (!isfinite(poked_face->uvs[corner].x) ||
                    !isfinite(poked_face->uvs[corner].y))
                {
                    goto cleanup;
                }
            }
            if (!contains_center) goto cleanup;
        }
    }
    duplicate_result = henka_authoring_mesh_duplicate_face(
            large_roundtrip,
            face_id,
            (henka_vec3){0.0f, 0.0f, 1.0f},
            &duplicated_face_id);
    if (duplicate_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "face duplication rejected a persisted %zu-corner face: result=%d\n",
            corner_count,
            (int)duplicate_result);
        goto cleanup;
    }
    if (henka_authoring_mesh_get_counts(large_roundtrip).faces != 2U ||
        henka_authoring_mesh_get_face(large_roundtrip, duplicated_face_id) == NULL ||
        henka_authoring_mesh_get_face(large_roundtrip, duplicated_face_id)->corner_count != corner_count ||
        henka_authoring_mesh_get_face(large_roundtrip, duplicated_face_id)->material_region != 23U ||
        !henka_authoring_mesh_get_face(large_roundtrip, duplicated_face_id)->smooth ||
        !henka_authoring_mesh_validate(large_roundtrip))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_clone(large_roundtrip, &extruded_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    operation_result = henka_authoring_mesh_extrude_face(
        extruded_mesh, face_id, 0.25f, &extruded_face_id);
    if (operation_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "face extrusion rejected a %zu-corner face: result=%d\n",
            corner_count,
            (int)operation_result);
        goto cleanup;
    }
    if (henka_authoring_mesh_get_face(extruded_mesh, extruded_face_id) == NULL ||
        henka_authoring_mesh_get_face(extruded_mesh, extruded_face_id)->corner_count != corner_count ||
        henka_authoring_mesh_get_face(extruded_mesh, extruded_face_id)->material_region != 23U ||
        !henka_authoring_mesh_get_face(extruded_mesh, extruded_face_id)->smooth ||
        !henka_authoring_mesh_validate(extruded_mesh))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_clone(mesh, &inset_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    operation_result = henka_authoring_mesh_inset_face(
        inset_mesh, face_id, 0.5f, &inset_face_id);
    if (operation_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "face inset rejected a %zu-corner face: result=%d\n",
            corner_count,
            (int)operation_result);
        goto cleanup;
    }
    if (henka_authoring_mesh_get_counts(inset_mesh).faces != corner_count + 1U ||
        henka_authoring_mesh_get_face(inset_mesh, inset_face_id) == NULL ||
        henka_authoring_mesh_get_face(inset_mesh, inset_face_id)->corner_count != corner_count ||
        henka_authoring_mesh_get_face(inset_mesh, inset_face_id)->material_region != 23U ||
        !henka_authoring_mesh_get_face(inset_mesh, inset_face_id)->smooth ||
        !henka_authoring_mesh_validate(inset_mesh))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_clone(mesh, &merged_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        size_t survivor_count = 0U;
        operation_result = henka_authoring_mesh_merge_vertices(
            merged_mesh,
            (const henka_authoring_vertex_id[]){vertices[0], vertices[1]},
            2U,
            HENKA_AUTHORING_VERTEX_MERGE_CENTER,
            HENKA_AUTHORING_INVALID_ID,
            merge_survivors,
            1U,
            &survivor_count,
            &merge_report);
        if (operation_result != HENKA_SUCCESS)
        {
            (void)fprintf(stderr,
                "vertex merge rejected a valid %zu-corner face: result=%d\n",
                corner_count,
                (int)operation_result);
            goto cleanup;
        }
        after = henka_authoring_mesh_get_counts(merged_mesh);
        {
            const henka_authoring_face* merged_face =
                henka_authoring_mesh_get_face(merged_mesh, face_id);
            const henka_authoring_vertex* survivor = henka_authoring_mesh_get_vertex(
                merged_mesh, merge_survivors[0]);
            if (survivor_count != 1U || merge_survivors[0] != vertices[0] ||
                survivor == NULL || !merge_report.changed || merged_face == NULL ||
                merged_face->corner_count != corner_count - 1U ||
                merged_face->material_region != 23U || !merged_face->smooth ||
                after.vertices != corner_count - 1U || after.edges != corner_count - 1U ||
                after.faces != 1U || !henka_authoring_mesh_validate(merged_mesh))
            {
                goto cleanup;
            }
            for (index = 0U; index < merged_face->corner_count; ++index)
            {
                if (!isfinite(merged_face->uvs[index].x) ||
                    !isfinite(merged_face->uvs[index].y))
                {
                    goto cleanup;
                }
            }
        }
    }
    if (henka_authoring_mesh_clone(mesh, &dissolved_mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            dissolved_mesh,
            (henka_vec3){1.35f, 0.08f, 0.0f},
            (henka_vec2){1.35f, 0.08f},
            23U,
            &attached_vertex_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_vertex_id attached_face_vertices[3] = {
            vertices[1], vertices[0], attached_vertex_id};
        const henka_authoring_face* source_face =
            henka_authoring_mesh_get_face(dissolved_mesh, face_id);
        henka_authoring_edge_id dissolved_edge_id;
        if (source_face == NULL || source_face->corner_count != corner_count)
        {
            goto cleanup;
        }
        dissolved_edge_id = source_face->edges[0];
        if (henka_authoring_mesh_add_face(
                dissolved_mesh, attached_face_vertices, 3U, 23U, true,
                &attached_face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        operation_result = henka_authoring_mesh_dissolve_edge(
            dissolved_mesh, dissolved_edge_id, &dissolve_report);
        if (operation_result != HENKA_SUCCESS)
        {
            (void)fprintf(stderr,
                "edge dissolve rejected a valid %zu-corner face: result=%d\n",
                corner_count,
                (int)operation_result);
            goto cleanup;
        }
        after = henka_authoring_mesh_get_counts(dissolved_mesh);
        {
            const henka_authoring_face* dissolved_face =
                henka_authoring_mesh_get_face(dissolved_mesh, face_id);
            if (!dissolve_report.changed || after.vertices != corner_count + 1U ||
                after.edges != corner_count + 1U || after.faces != 1U ||
                dissolved_face == NULL || dissolved_face->corner_count != corner_count + 1U ||
                dissolved_face->material_region != 23U || !dissolved_face->smooth ||
                henka_authoring_mesh_get_face(dissolved_mesh, attached_face_id) != NULL ||
                !henka_authoring_mesh_validate(dissolved_mesh))
            {
                goto cleanup;
            }
        }
    }
    if (henka_authoring_mesh_create(&desc, &legacy_destination) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            legacy_destination,
            (henka_vec3){42.0f, -3.0f, 7.0f},
            (henka_vec2){0.25f, 0.75f},
            91U,
            &marker_vertex) != HENKA_SUCCESS ||
        !test_patch_hams_version(path, 6U))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_load_file(legacy_destination, path) == HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "HAMS v6 accepted a descriptor using the v7 face-corner capacity contract\n");
        goto cleanup;
    }
    if (henka_authoring_mesh_get_counts(legacy_destination).vertices != 1U ||
        henka_authoring_mesh_get_counts(legacy_destination).edges != 0U ||
        henka_authoring_mesh_get_counts(legacy_destination).faces != 0U ||
        henka_authoring_mesh_get_vertex(legacy_destination, marker_vertex) == NULL ||
        fabsf(henka_authoring_mesh_get_vertex(legacy_destination, marker_vertex)->position.x -
              42.0f) > 0.0001f ||
        !henka_authoring_mesh_validate(legacy_destination))
    {
        (void)fprintf(stderr, "rejected HAMS v6 input changed the destination mesh\n");
        goto cleanup;
    }

    operation_result = henka_authoring_mesh_triangulate_face(mesh, face_id, &report);
    if (operation_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "triangulation rejected %zu-corner face: result=%d\n",
            corner_count,
            (int)operation_result);
        goto cleanup;
    }
    if (!report.changed || report.created_vertices != 0U ||
        report.created_edges != corner_count - 3U ||
        report.created_faces != corner_count - 3U || report.primary_face_id != face_id)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices || after.edges != before.edges + corner_count - 3U ||
        after.faces != before.faces + corner_count - 3U ||
        henka_authoring_mesh_get_face(mesh, face_id)->corner_count != 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < after.faces; ++index)
    {
        henka_authoring_face_id active_id;
        const henka_authoring_face* active_face;
        if (henka_authoring_mesh_get_face_id_at(mesh, index, &active_id) != HENKA_SUCCESS ||
            (active_face = henka_authoring_mesh_get_face(mesh, active_id)) == NULL ||
            active_face->corner_count != 3U || active_face->material_region != 23U ||
            !active_face->smooth)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_save_file(mesh, path) != HENKA_SUCCESS ||
        (file = test_open_file(path, "rb")) == NULL ||
        fread(header, sizeof(header), 1U, file) != 1U ||
        memcmp(header, "HAMS\x08\0\0\0", sizeof(header)) != 0)
    {
        goto cleanup;
    }
    if (fclose(file) != 0)
    {
        file = NULL;
        goto cleanup;
    }
    file = NULL;
    if (henka_authoring_mesh_load_file_new(path, &loaded) != HENKA_SUCCESS || loaded == NULL)
    {
        goto cleanup;
    }
    loaded_desc = henka_authoring_mesh_get_desc(loaded);
    loaded_counts = henka_authoring_mesh_get_counts(loaded);
    if (loaded_desc.max_face_corners != desc.max_face_corners ||
        loaded_counts.vertices != after.vertices || loaded_counts.edges != after.edges ||
        loaded_counts.faces != after.faces || !henka_authoring_mesh_validate(loaded))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    if (file != NULL) fclose(file);
    remove(path);
    henka_authoring_mesh_destroy(large_roundtrip);
    henka_authoring_mesh_destroy(batch_triangulated_mesh);
    henka_authoring_mesh_destroy(subdivided_mesh);
    henka_authoring_mesh_destroy(batch_subdivided_mesh);
    henka_authoring_mesh_destroy(poked_mesh);
    henka_authoring_mesh_destroy(extruded_mesh);
    henka_authoring_mesh_destroy(inset_mesh);
    henka_authoring_mesh_destroy(merged_mesh);
    henka_authoring_mesh_destroy(dissolved_mesh);
    henka_authoring_mesh_destroy(loaded);
    henka_authoring_mesh_destroy(legacy_destination);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("authoring operations above 32 corners");
}

static int test_triangulate_faces_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[10] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
        {1.0f, 0.75f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {5.0f, 0.0f, 0.0f}, {7.0f, 0.0f, 0.0f}, {7.0f, 2.0f, 0.0f},
        {6.0f, 0.75f, 0.0f}, {5.0f, 2.0f, 0.0f}};
    henka_authoring_vertex_id face_vertices[2][5];
    const henka_vec2 face_uvs[5] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.5f, 0.375f}, {0.0f, 1.0f}};
    const henka_authoring_face_id selected_faces[2] = {1U, 2U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertex_ids[10];
    henka_authoring_modeling_report report;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    size_t corner;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 10U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){positions[index].x, positions[index].y},
                7U, &vertex_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 2U; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        size_t vertex_offset = index * 5U;
        for (corner = 0U; corner < 5U; ++corner)
        {
            face_vertices[index][corner] = vertex_ids[vertex_offset + corner];
        }
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices[index], 5U, 7U, true, &face_id) != HENKA_SUCCESS ||
            face_id != selected_faces[index])
        {
            goto cleanup;
        }
        for (corner = 0U; corner < 5U; ++corner)
        {
            if (henka_authoring_mesh_set_face_corner_uv(
                    mesh, face_id, corner, face_uvs[corner]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 10U || before.edges != 10U || before.faces != 2U ||
        henka_authoring_mesh_triangulate_faces(
            mesh, selected_faces, 2U, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 0U || report.created_edges != 4U ||
        report.created_faces != 4U || report.removed_vertices != 0U ||
        report.removed_edges != 0U || report.removed_faces != 0U ||
        report.primary_face_id != selected_faces[0])
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != 10U || after.edges != 14U || after.faces != 6U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < 2U; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, selected_faces[index]);
        if (face == NULL || face->corner_count != 3U || face->material_region != 7U ||
            !face->smooth)
        {
            goto cleanup;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            size_t source_corner;
            for (source_corner = 0U; source_corner < 5U; ++source_corner)
            {
                if (face->vertices[corner] == face_vertices[index][source_corner]) break;
            }
            if (source_corner == 5U ||
                face->uvs[corner].x != face_uvs[source_corner].x ||
                face->uvs[corner].y != face_uvs[source_corner].y)
            {
                goto cleanup;
            }
        }
    }
    before = after;
    if (henka_authoring_mesh_triangulate_faces(
            mesh, (const henka_authoring_face_id[]){selected_faces[0], selected_faces[0]},
            2U, &report) != HENKA_ERROR_INVALID_ARGUMENT || report.changed ||
        (after = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &after, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("triangulate faces operation");
}

static int test_triangulate_adjacent_faces_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id selected[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t first_ordinal;
    size_t second_ordinal;
    henka_result operation_result;
    int result = 0;

    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    for (first_ordinal = 0U; first_ordinal < before.faces; ++first_ordinal)
    {
        henka_authoring_face_id first_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* first_face;
        if (henka_authoring_mesh_get_face_id_at(mesh, first_ordinal, &first_id) != HENKA_SUCCESS ||
            (first_face = henka_authoring_mesh_get_face(mesh, first_id)) == NULL)
        {
            goto cleanup;
        }
        for (second_ordinal = first_ordinal + 1U;
             second_ordinal < before.faces;
             ++second_ordinal)
        {
            henka_authoring_face_id second_id = HENKA_AUTHORING_INVALID_ID;
            const henka_authoring_face* second_face;
            size_t first_corner;
            size_t shared_edges = 0U;
            if (henka_authoring_mesh_get_face_id_at(mesh, second_ordinal, &second_id) != HENKA_SUCCESS ||
                (second_face = henka_authoring_mesh_get_face(mesh, second_id)) == NULL)
            {
                goto cleanup;
            }
            for (first_corner = 0U; first_corner < first_face->corner_count; ++first_corner)
            {
                size_t second_corner;
                for (second_corner = 0U;
                     second_corner < second_face->corner_count;
                     ++second_corner)
                {
                    if (first_face->edges[first_corner] == second_face->edges[second_corner])
                    {
                        ++shared_edges;
                    }
                }
            }
            if (shared_edges == 1U)
            {
                selected[0] = first_id;
                selected[1] = second_id;
                break;
            }
        }
        if (selected[0] != HENKA_AUTHORING_INVALID_ID) break;
    }
    if (selected[0] == HENKA_AUTHORING_INVALID_ID ||
        selected[1] == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }

    operation_result = henka_authoring_mesh_triangulate_faces(mesh, selected, 2U, &report);
    if (operation_result != HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(mesh);
        if (memcmp(&before, &after, sizeof(before)) != 0 ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        (void)fprintf(stderr,
            "adjacent manifold face triangulation rejected valid selection: result=%d\n",
            (int)operation_result);
        goto cleanup;
    }

    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_edges != 2U || report.created_faces != 2U ||
        after.vertices != before.vertices || after.edges != before.edges + 2U ||
        after.faces != before.faces + 2U ||
        henka_authoring_mesh_get_face(mesh, selected[0])->corner_count != 3U ||
        henka_authoring_mesh_get_face(mesh, selected[1])->corner_count != 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("triangulate adjacent manifold faces operation");
}

static int test_triangulate_vertex_touching_faces_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    const henka_vec3 positions[9] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
        {1.0f, 0.75f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {-2.0f, 0.0f, 0.0f}, {-2.0f, -2.0f, 0.0f},
        {-1.0f, -0.75f, 0.0f}, {0.0f, -2.0f, 0.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertex_ids[9];
    henka_authoring_vertex_id face_vertices[2][5];
    henka_authoring_face_id selected[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_face* first_result;
    const henka_authoring_face* second_result;
    henka_result operation_result;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 9U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){positions[index].x, positions[index].y},
                3U, &vertex_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    face_vertices[0][0] = vertex_ids[0];
    face_vertices[0][1] = vertex_ids[1];
    face_vertices[0][2] = vertex_ids[2];
    face_vertices[0][3] = vertex_ids[3];
    face_vertices[0][4] = vertex_ids[4];
    face_vertices[1][0] = vertex_ids[0];
    face_vertices[1][1] = vertex_ids[5];
    face_vertices[1][2] = vertex_ids[6];
    face_vertices[1][3] = vertex_ids[7];
    face_vertices[1][4] = vertex_ids[8];
    if (henka_authoring_mesh_add_face(
            mesh, face_vertices[0], 5U, 3U, true, &selected[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, face_vertices[1], 5U, 3U, true, &selected[1]) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 9U || before.edges != 10U || before.faces != 2U)
    {
        goto cleanup;
    }

    operation_result = henka_authoring_mesh_triangulate_faces(mesh, selected, 2U, &report);
    if (operation_result != HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(mesh);
        if (memcmp(&before, &after, sizeof(before)) != 0 ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        (void)fprintf(stderr,
            "vertex-touching planar face triangulation rejected valid selection: result=%d\n",
            (int)operation_result);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    first_result = henka_authoring_mesh_get_face(mesh, selected[0]);
    second_result = henka_authoring_mesh_get_face(mesh, selected[1]);
    if (!report.changed || report.created_edges != 4U || report.created_faces != 4U ||
        after.vertices != before.vertices || after.edges != before.edges + 4U ||
        after.faces != before.faces + 4U ||
        first_result == NULL || first_result->corner_count != 3U ||
        second_result == NULL || second_result->corner_count != 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("triangulate vertex-touching planar faces operation");
}

static int test_sparse_region_extrude_cap_identity(void)
{
    const henka_authoring_mesh_desc desc = {32U,64U,32U,8U};
    const henka_vec3 positions[] = {
        {0,0,0},{1,0,0},{2,0,0},{0,1,0},{1,1,0},{2,1,0},
        {4,0,0},{5,0,0},{4,1,0}};
    const size_t baseline=henka_memory_get_allocation_count();
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_mesh* snapshot=NULL;
    henka_authoring_mesh_history* history=NULL;
    henka_authoring_vertex_id v[9];
    henka_authoring_face_id removed=0U, first=0U, second=0U, slot_id=0U;
    henka_authoring_face_id caps[2]={123U,456U};
    henka_authoring_modeling_report report;
    int passed=0;
    if (henka_authoring_mesh_create(&desc,&mesh)!=HENKA_SUCCESS) goto cleanup;
    for (size_t i=0U;i<9U;++i)
        if (henka_authoring_mesh_add_vertex(mesh,positions[i],(henka_vec2){0,0},0U,&v[i])!=HENKA_SUCCESS)
            goto cleanup;
    const henka_authoring_vertex_id unrelated[]={v[6],v[7],v[8]};
    const henka_authoring_vertex_id f0[]={v[0],v[1],v[4],v[3]};
    const henka_authoring_vertex_id f1[]={v[1],v[2],v[5],v[4]};
    if (henka_authoring_mesh_add_face(mesh,unrelated,3U,0U,false,&removed)!=HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh,f0,4U,7U,false,&first)!=HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh,f1,4U,8U,false,&second)!=HENKA_SUCCESS ||
        henka_authoring_mesh_remove_face(mesh,removed)!=HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh) ||
        henka_authoring_mesh_get_face_id_at(mesh,0U,&slot_id)==HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(mesh).faces!=2U) goto cleanup;
    const henka_authoring_face_id selected[]={second,first};
    if (henka_authoring_mesh_history_create(mesh,8U,&history)!=HENKA_SUCCESS) goto cleanup;
    const size_t live=henka_memory_get_allocation_count();
    if (henka_authoring_mesh_extrude_face_region_with_caps(mesh,selected,2U,.5f,caps,1U,&report)!=HENKA_ERROR_LIMIT ||
        caps[0]!=123U||caps[1]!=456U||henka_authoring_mesh_get_counts(mesh).faces!=2U ||
        henka_memory_get_allocation_count()!=live) goto cleanup;
    const henka_authoring_face_id duplicate[]={first,first};
    if (henka_authoring_mesh_extrude_face_region_with_caps(mesh,duplicate,2U,.5f,caps,2U,&report)==HENKA_SUCCESS ||
        caps[0]!=123U||caps[1]!=456U||henka_authoring_mesh_get_counts(mesh).faces!=2U ||
        henka_memory_get_allocation_count()!=live) goto cleanup;
    if (henka_authoring_mesh_clone(mesh,&snapshot)!=HENKA_SUCCESS) goto cleanup;
    size_t rejected=0U;
    bool succeeded=false;
    for (size_t failure=0U;failure<512U;++failure)
    {
        const size_t before_failure=henka_memory_get_allocation_count();
        henka_memory_test_fail_after(failure);
        const henka_result edit=henka_authoring_mesh_extrude_face_region_with_caps(
            mesh,selected,2U,.5f,caps,2U,&report);
        henka_memory_test_disable_failures();
        if (edit==HENKA_SUCCESS) { succeeded=true; break; }
        ++rejected;
        if (caps[0]!=123U || caps[1]!=456U || report.changed ||
            henka_memory_get_allocation_count()!=before_failure ||
            !test_authoring_mesh_content_equal(snapshot,mesh)) goto cleanup;
    }
    if (!succeeded || rejected==0U) goto cleanup;
    printf("Sparse cap identity: %zu rejected allocation checkpoints retained state\n",rejected);
    henka_authoring_mesh_destroy(snapshot); snapshot=NULL;
    if (caps[0]==caps[1] || caps[0]<=second || caps[1]<=second ||
        report.primary_face_id!=caps[1] || henka_authoring_mesh_get_counts(mesh).faces!=10U ||
        !henka_authoring_mesh_validate(mesh)) goto cleanup;
    for (size_t i=0U;i<2U;++i)
    {
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,caps[i]);
        if (face==NULL || face->corner_count!=4U || face->material_region!=(i==0U?8U:7U)) goto cleanup;
        for(size_t corner=0U;corner<face->corner_count;++corner)
        {
            const henka_authoring_vertex* vertex=henka_authoring_mesh_get_vertex(mesh,face->vertices[corner]);
            if(vertex==NULL||fabsf(vertex->position.z-.5f)>0.0001f)goto cleanup;
        }
    }
    if (henka_authoring_mesh_history_checkpoint(history,mesh)!=HENKA_SUCCESS ||
        henka_authoring_mesh_history_undo(history,mesh)!=HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(mesh).faces!=2U ||
        henka_authoring_mesh_get_face(mesh,caps[0])!=NULL ||
        henka_authoring_mesh_get_face_id_at(mesh,0U,&slot_id)==HENKA_SUCCESS ||
        henka_authoring_mesh_history_redo(history,mesh)!=HENKA_SUCCESS ||
        henka_authoring_mesh_get_face(mesh,caps[0])==NULL ||
        henka_authoring_mesh_get_face(mesh,caps[1])==NULL) goto cleanup;
    henka_authoring_mesh_history_destroy(history); history=NULL;
    henka_authoring_mesh_destroy(mesh); mesh=NULL;
    /* A region joined to unselected faces retains the exact selected cap IDs. */
    if (henka_authoring_mesh_create_box(&desc,2,2,2,&mesh)!=HENKA_SUCCESS) goto cleanup;
    const henka_authoring_face_id box_selection[]={3U,1U};
    if (henka_authoring_mesh_extrude_face_region_with_caps(mesh,box_selection,2U,.25f,caps,2U,&report)!=HENKA_SUCCESS ||
        caps[0]!=box_selection[0]||caps[1]!=box_selection[1]||!henka_authoring_mesh_validate(mesh)) goto cleanup;
    passed=1;
cleanup:
    henka_memory_test_disable_failures();
    henka_authoring_mesh_destroy(snapshot);
    henka_authoring_mesh_history_destroy(history);
    henka_authoring_mesh_destroy(mesh);
    return passed&&henka_memory_get_allocation_count()==baseline ? 1 :
        fail("sparse region extrusion authoritative cap identities");
}

static int test_face_region_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {
        32U, 64U, 32U, 40U};
    const henka_vec3 positions[6] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 5U, 4U}, {2U, 3U, 6U, 5U}};
    const henka_vec2 face_uvs[4] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    const henka_authoring_face_id selected_faces[2] = {1U, 2U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertex_ids[6];
    henka_authoring_modeling_report report;
    henka_authoring_mesh_counts counts;
    henka_authoring_mesh_counts after_counts;
    henka_authoring_face_id external_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 external_before_position = {0.0f, 0.0f, 0.0f};
    size_t index;
    size_t corner;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 6U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){positions[index].x, positions[index].y},
                7U, &vertex_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 2U; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices[index], 4U, 7U, true, &face_id) != HENKA_SUCCESS ||
            face_id != selected_faces[index])
        {
            goto cleanup;
        }
        for (corner = 0U; corner < 4U; ++corner)
        {
            if (henka_authoring_mesh_set_face_corner_uv(
                    mesh, face_id, corner, face_uvs[corner]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 6U || counts.edges != 7U || counts.faces != 2U ||
        henka_authoring_mesh_extrude_face_region(
            mesh, selected_faces, 2U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 6U || report.created_edges != 13U ||
        report.created_faces != 8U || report.primary_face_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 12U || counts.edges != 20U || counts.faces != 10U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < counts.faces; ++index)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, index, &face_id) != HENKA_SUCCESS ||
            (face = henka_authoring_mesh_get_face(mesh, face_id)) == NULL ||
            face->material_region != 7U)
        {
            goto cleanup;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                mesh, face->vertices[corner]);
            if (vertex == NULL || !isfinite(vertex->position.z))
            {
                goto cleanup;
            }
            if ((face_id == selected_faces[0] || face_id == selected_faces[1]) &&
                fabsf(vertex->position.z) > 0.0001f)
            {
                goto cleanup;
            }
        }
    }
    if (henka_authoring_mesh_get_face(mesh, report.primary_face_id) == NULL)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* cap = henka_authoring_mesh_get_face(mesh, report.primary_face_id);
        for (corner = 0U; corner < cap->corner_count; ++corner)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                mesh, cap->vertices[corner]);
            henka_vec2 uv;
            if (vertex == NULL || fabsf(vertex->position.z - 0.5f) > 0.0001f ||
                henka_authoring_mesh_get_face_corner_uv(mesh, cap->id, corner, &uv) != HENKA_SUCCESS ||
                fabsf(uv.x - face_uvs[corner].x) > 0.0001f ||
                fabsf(uv.y - face_uvs[corner].y) > 0.0001f)
            {
                goto cleanup;
            }
        }
    }
    for (index = 0U; index < counts.edges; ++index)
    {
        henka_authoring_edge_id edge_id;
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_edge_face_count(mesh, edge_id) != 2U)
        {
            goto cleanup;
        }
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_face_region(
            mesh, (const henka_authoring_face_id[]){selected_faces[0], selected_faces[0]},
            2U, 0.5f, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        !henka_authoring_mesh_validate(mesh) ||
        (after_counts = henka_authoring_mesh_get_counts(mesh),
         memcmp(&counts, &after_counts, sizeof(counts)) != 0))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_authoring_mesh_desc tight_desc = {7U, 12U, 6U, 8U};
        henka_authoring_mesh_counts before_capacity;
        henka_authoring_mesh_counts after_capacity;
        if (henka_authoring_mesh_create_plane(&tight_desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        before_capacity = henka_authoring_mesh_get_counts(mesh);
        if (henka_authoring_mesh_extrude_face_region(
                mesh, (const henka_authoring_face_id[]){1U}, 1U, 0.5f, &report) !=
                HENKA_ERROR_LIMIT ||
            (after_capacity = henka_authoring_mesh_get_counts(mesh),
             memcmp(&before_capacity, &after_capacity, sizeof(before_capacity)) != 0) ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &external_face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* source = henka_authoring_mesh_get_face(mesh, external_face_id);
        const henka_authoring_vertex* vertex = source != NULL
            ? henka_authoring_mesh_get_vertex(mesh, source->vertices[0])
            : NULL;
        if (vertex == NULL)
        {
            goto cleanup;
        }
        external_before_position = vertex->position;
    }
    if (henka_authoring_mesh_extrude_face_region(
            mesh, &external_face_id, 1U, 0.25f, &report) != HENKA_SUCCESS ||
        !report.changed || !henka_authoring_mesh_validate(mesh) ||
        henka_authoring_mesh_get_counts(mesh).vertices != 12U ||
        henka_authoring_mesh_get_counts(mesh).faces != 10U)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* moved = henka_authoring_mesh_get_face(mesh, external_face_id);
        const henka_authoring_vertex* vertex = moved != NULL
            ? henka_authoring_mesh_get_vertex(mesh, moved->vertices[0])
            : NULL;
        if (vertex == NULL ||
            (fabsf(vertex->position.x - external_before_position.x) < 0.0001f &&
             fabsf(vertex->position.y - external_before_position.y) < 0.0001f &&
             fabsf(vertex->position.z - external_before_position.z) < 0.0001f))
        {
            goto cleanup;
        }
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    for (index = 0U; index < counts.edges; ++index)
    {
        henka_authoring_edge_id edge_id;
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_edge_face_count(mesh, edge_id) > 2U)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("face-region extrusion");
}

static int test_face_region_extrude_allocation_tracks_selected_corners(void)
{
    const henka_authoring_mesh_desc desc = {
        8U, 16U, 8U, HENKA_AUTHORING_MESH_HARD_MAX_VERTICES};
    const size_t max_workspace_request_bytes =
        ((size_t)desc.max_face_corners * sizeof(henka_vec2)) / 2U;
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* baseline = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result operation_result;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    /* This is below one maximum-capacity UV array, but above one quad's workspace. */
    henka_memory_test_fail_larger_than(max_workspace_request_bytes);
    operation_result = henka_authoring_mesh_extrude_face_region(
        mesh, &face_id, 1U, 0.5f, &report);
    henka_memory_test_disable_failures();
    after = henka_authoring_mesh_get_counts(mesh);
    if (operation_result != HENKA_SUCCESS || !report.changed ||
        after.vertices != before.vertices + 4U ||
        after.faces != before.faces + 5U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(mesh, &baseline) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    henka_memory_test_fail_larger_than(1U);
    operation_result = henka_authoring_mesh_extrude_face_region(
        mesh, &face_id, 1U, 0.5f, &report);
    henka_memory_test_disable_failures();
    after = henka_authoring_mesh_get_counts(mesh);
    if (operation_result != HENKA_ERROR_OUT_OF_MEMORY || report.changed ||
        memcmp(&before, &after, sizeof(before)) != 0 ||
        !test_authoring_mesh_content_equal(mesh, baseline))
    {
        goto cleanup;
    }

    henka_authoring_mesh_destroy(baseline);
    henka_authoring_mesh_destroy(mesh);
    return 1;

cleanup:
    henka_memory_test_disable_failures();
    henka_authoring_mesh_destroy(baseline);
    henka_authoring_mesh_destroy(mesh);
    return fail("face-region extrusion allocation follows selected corners");
}

static int test_face_flip_operation(void)
{
    henka_authoring_mesh_desc desc = henka_authoring_mesh_desc_default();
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id invalid_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id before_vertices[4];
    henka_authoring_edge_id before_edges[4];
    henka_vec2 before_uvs[4];
    henka_authoring_edge_id before_edge_ids[12];
    henka_authoring_edge before_edge_state[12];
    henka_authoring_mesh_counts before_counts;
    henka_authoring_mesh_counts after_counts;
    size_t edge_index;
    size_t edge_count;
    size_t corner;
    int result = 0;

    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &face_id) != HENKA_SUCCESS)
    {
        return fail("face flip setup");
    }
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != 4U)
        {
            henka_authoring_mesh_destroy(mesh);
            return fail("face flip source face");
        }
        if (henka_authoring_mesh_set_edge_hard(mesh, face->edges[0], true) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(mesh, face->edges[0], true) != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(mesh);
            return fail("face flip edge metadata setup");
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            before_vertices[corner] = face->vertices[corner];
            before_edges[corner] = face->edges[corner];
            before_uvs[corner] = face->uvs[corner];
        }
    }
    before_counts = henka_authoring_mesh_get_counts(mesh);
    edge_count = before_counts.edges;
    if (edge_count != 12U)
    {
        henka_authoring_mesh_destroy(mesh);
        return fail("face flip box edge count");
    }
    for (edge_index = 0U; edge_index < edge_count; ++edge_index)
    {
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, edge_index, &before_edge_ids[edge_index]) !=
                HENKA_SUCCESS ||
            (edge = henka_authoring_mesh_get_edge(mesh, before_edge_ids[edge_index])) == NULL)
        {
            henka_authoring_mesh_destroy(mesh);
            return fail("face flip edge snapshot");
        }
        before_edge_state[edge_index] = *edge;
    }

    if (henka_authoring_mesh_flip_face(mesh, face_id) != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(mesh);
        return fail("face flip operation");
    }
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_id);
        after_counts = henka_authoring_mesh_get_counts(mesh);
        if (face == NULL || !henka_authoring_mesh_validate(mesh) ||
            memcmp(&before_counts, &after_counts, sizeof(before_counts)) != 0)
        {
            henka_authoring_mesh_destroy(mesh);
            return fail("face flip validation");
        }
        for (corner = 0U; corner < 4U; ++corner)
        {
            const size_t source_corner = corner == 0U ? 0U : 4U - corner;
            const size_t source_edge = 3U - corner;
            if (face->vertices[corner] != before_vertices[source_corner] ||
                face->edges[corner] != before_edges[source_edge] ||
                face->uvs[corner].x != before_uvs[source_corner].x ||
                face->uvs[corner].y != before_uvs[source_corner].y)
            {
                henka_authoring_mesh_destroy(mesh);
                return fail("face flip winding or corner metadata");
            }
        }
    }
    for (edge_index = 0U; edge_index < edge_count; ++edge_index)
    {
        henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_edge* edge;
        const henka_authoring_edge* before = &before_edge_state[edge_index];
        if (henka_authoring_mesh_get_edge_id_at(mesh, edge_index, &edge_id) != HENKA_SUCCESS ||
            edge_id != before_edge_ids[edge_index] ||
            (edge = henka_authoring_mesh_get_edge(mesh, edge_id)) == NULL ||
            edge->id != before->id ||
            edge->vertices[0] != before->vertices[0] ||
            edge->vertices[1] != before->vertices[1] ||
            edge->faces[0] != before->faces[0] ||
            edge->faces[1] != before->faces[1] ||
            edge->face_count != before->face_count ||
            edge->hard != before->hard || edge->seam != before->seam ||
            edge->active != before->active)
        {
            henka_authoring_mesh_destroy(mesh);
            return fail("face flip preserves edge identity and adjacency metadata");
        }
    }

    if (henka_authoring_mesh_flip_face(mesh, invalid_face_id) == HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        henka_authoring_mesh_destroy(mesh);
        return fail("face flip invalid handle");
    }
    result = 1;
    henka_authoring_mesh_destroy(mesh);
    return result;
}

static int test_face_flip_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* baseline = NULL;
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_face before_faces[2];
    const henka_authoring_face* after_face;
    size_t corner;
    int result = 0;

    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 0U, &face_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(mesh, 3U, &face_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(mesh, &baseline) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before_faces[0] = *henka_authoring_mesh_get_face(baseline, face_ids[0]);
    before_faces[1] = *henka_authoring_mesh_get_face(baseline, face_ids[1]);
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_flip_faces(mesh, face_ids, 2U, &report) != HENKA_SUCCESS ||
        !report.changed || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0)
    {
        goto cleanup;
    }
    for (size_t selected = 0U; selected < 2U; ++selected)
    {
        after_face = henka_authoring_mesh_get_face(mesh, face_ids[selected]);
        if (after_face == NULL || after_face->corner_count != before_faces[selected].corner_count)
        {
            goto cleanup;
        }
        for (corner = 0U; corner < after_face->corner_count; ++corner)
        {
            const size_t source_corner = corner == 0U
                ? 0U : after_face->corner_count - corner;
            if (after_face->vertices[corner] != before_faces[selected].vertices[source_corner] ||
                after_face->uvs[corner].x != before_faces[selected].uvs[source_corner].x ||
                after_face->uvs[corner].y != before_faces[selected].uvs[source_corner].y ||
                after_face->material_region != before_faces[selected].material_region ||
                after_face->smooth != before_faces[selected].smooth)
            {
                goto cleanup;
            }
        }
    }
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_flip_faces(
            baseline, (const henka_authoring_face_id[]){face_ids[0], face_ids[0]},
            2U, &report) != HENKA_ERROR_INVALID_ARGUMENT || report.changed ||
        memcmp(&before_faces[0], henka_authoring_mesh_get_face(baseline, face_ids[0]),
            sizeof(before_faces[0])) != 0 || !henka_authoring_mesh_validate(baseline))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(baseline);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional face flip batch");
}

static int test_vertex_merge_operations(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id survivors[8] = {0U};
    henka_authoring_modeling_report report;
    size_t survivor_count = 0U;
    henka_authoring_mesh_counts before;
    henka_result merge_result;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_merge_vertices(
            mesh, (const henka_authoring_vertex_id[]){1U, 2U}, 2U,
            HENKA_AUTHORING_VERTEX_MERGE_CENTER, HENKA_AUTHORING_INVALID_ID,
            survivors, 8U, &survivor_count, &report) != HENKA_SUCCESS ||
        survivor_count != 1U || survivors[0] != 1U || !report.changed ||
        report.removed_vertices != 1U || henka_authoring_mesh_get_counts(mesh).vertices != 3U ||
        henka_authoring_mesh_get_counts(mesh).faces != 1U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_merge_vertices(
            mesh, (const henka_authoring_vertex_id[]){1U, 2U}, 2U,
            HENKA_AUTHORING_VERTEX_MERGE_ACTIVE, 2U,
            survivors, 8U, &survivor_count, &report) != HENKA_SUCCESS ||
        survivor_count != 1U || survivors[0] != 2U ||
        henka_authoring_mesh_get_vertex(mesh, 1U) != NULL ||
        henka_authoring_mesh_get_vertex(mesh, 2U) == NULL)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_merge_vertices_by_distance(
            mesh, (const henka_authoring_vertex_id[]){1U, 2U, 3U, 4U}, 4U,
            0.01f, survivors, 8U, &survivor_count, &report) != HENKA_SUCCESS ||
        report.changed || survivor_count != 4U ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    merge_result = henka_authoring_mesh_set_vertex_position(
        mesh, 2U, (henka_vec3){-0.99f, 0.0f, -1.0f});
    if (merge_result == HENKA_SUCCESS)
    {
        merge_result = henka_authoring_mesh_merge_vertices_by_distance(
            mesh, (const henka_authoring_vertex_id[]){1U, 2U, 3U, 4U}, 4U,
            0.02f, survivors, 8U, &survivor_count, &report);
    }
    if (merge_result != HENKA_SUCCESS || !report.changed || survivor_count != 3U || survivors[0] != 1U ||
        henka_authoring_mesh_get_vertex(mesh, 2U) != NULL || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_merge_vertices(
            mesh, (const henka_authoring_vertex_id[]){1U, 2U, 3U, 4U}, 4U,
            HENKA_AUTHORING_VERTEX_MERGE_CENTER, HENKA_AUTHORING_INVALID_ID,
            survivors, 8U, &survivor_count, &report) == HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("vertex merge operations");
}

static int test_vertex_merge_input_limits(void)
{
    const henka_authoring_mesh_desc desc = {4U, 4U, 1U, 4U};
    const henka_authoring_vertex_id oversized_selection[5] = {
        1U, 2U, 3U, 4U, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id survivors[4] = {0U};
    henka_authoring_modeling_report report;
    henka_authoring_mesh_counts before;
    size_t survivor_count = 99U;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_merge_vertices(
            mesh, oversized_selection, 5U, HENKA_AUTHORING_VERTEX_MERGE_CENTER,
            HENKA_AUTHORING_INVALID_ID, survivors, 4U, &survivor_count, &report) !=
            HENKA_ERROR_LIMIT ||
        survivor_count != 0U ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices ||
        henka_authoring_mesh_get_counts(mesh).edges != before.edges ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    survivor_count = 99U;
    if (henka_authoring_mesh_merge_vertices_by_distance(
            mesh, oversized_selection, 5U, 0.1f, survivors, 4U,
            &survivor_count, &report) != HENKA_ERROR_LIMIT ||
        survivor_count != 0U ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices ||
        henka_authoring_mesh_get_counts(mesh).edges != before.edges ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("vertex merge input limits");
}

static int test_vertex_smooth_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_modeling_report report;
    henka_authoring_mesh_counts before;
    const henka_authoring_vertex* vertex;
    const henka_authoring_face* face;
    henka_vec2 original_uv;
    uint32_t original_material;
    bool original_smooth;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    vertex = henka_authoring_mesh_get_vertex(mesh, 1U);
    face = henka_authoring_mesh_get_face(mesh, 1U);
    if (vertex == NULL || face == NULL)
    {
        goto cleanup;
    }
    original_uv = vertex->uv;
    original_material = vertex->material_region;
    original_smooth = face->smooth;
    before = henka_authoring_mesh_get_counts(mesh);

    if (henka_authoring_mesh_smooth_vertices(
            mesh, (const henka_authoring_vertex_id[]){1U}, 1U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || henka_authoring_mesh_get_counts(mesh).vertices != before.vertices ||
        henka_authoring_mesh_get_counts(mesh).edges != before.edges ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    vertex = henka_authoring_mesh_get_vertex(mesh, 1U);
    face = henka_authoring_mesh_get_face(mesh, 1U);
    if (vertex == NULL || face == NULL ||
        fabsf(vertex->position.x + 0.5f) > 0.0001f || fabsf(vertex->position.y) > 0.0001f ||
        fabsf(vertex->position.z + 0.5f) > 0.0001f ||
        vertex->uv.x != original_uv.x || vertex->uv.y != original_uv.y ||
        vertex->material_region != original_material || face->smooth != original_smooth)
    {
        goto cleanup;
    }

    if (henka_authoring_mesh_smooth_vertices(
            mesh, (const henka_authoring_vertex_id[]){1U, 1U}, 2U, 0.5f, &report) == HENKA_SUCCESS ||
        henka_authoring_mesh_smooth_vertices(mesh, (const henka_authoring_vertex_id[]){1U}, 1U, -0.1f, &report) == HENKA_SUCCESS ||
        henka_authoring_mesh_smooth_vertices(mesh, (const henka_authoring_vertex_id[]){1U}, 1U, 1.1f, &report) == HENKA_SUCCESS ||
        henka_authoring_mesh_smooth_vertices(mesh, (const henka_authoring_vertex_id[]){999U}, 1U, 0.5f, &report) == HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("vertex smooth operation");
}

static int test_vertex_topology_operations(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_modeling_report report;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_dissolve_vertices(mesh, (const henka_authoring_vertex_id[]){1U}, 1U, &report) != HENKA_SUCCESS ||
        !report.changed || henka_authoring_mesh_get_counts(mesh).vertices != 3U ||
        henka_authoring_mesh_get_face(mesh, 1U)->corner_count != 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        henka_authoring_vertex_id ids[4];
        const henka_vec3 positions[3] = {{1.0f, 0.0f, 0.0f}, {-0.5f, 0.0f, 0.8660254f}, {-0.5f, 0.0f, -0.8660254f}};
        const henka_authoring_vertex_id faces[3][3] = {{1U, 2U, 3U}, {1U, 3U, 4U}, {1U, 4U, 2U}};
        size_t index;
        for (index = 0U; index < 3U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U, &ids[index + 1U]) != HENKA_SUCCESS) goto cleanup;
        }
        for (index = 0U; index < 3U; ++index)
        {
            if (henka_authoring_mesh_add_face(mesh, faces[index], 3U, 0U, false, &(henka_authoring_face_id){0U}) != HENKA_SUCCESS) goto cleanup;
        }
    }
    if (henka_authoring_mesh_dissolve_vertices(mesh, (const henka_authoring_vertex_id[]){1U}, 1U, &report) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_vertex(mesh, 1U) != NULL || henka_authoring_mesh_get_counts(mesh).faces != 1U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_delete_vertices(mesh, (const henka_authoring_vertex_id[]){1U}, 1U, &report) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_vertex(mesh, 1U) != NULL || henka_authoring_mesh_get_counts(mesh).faces != 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_connect_vertices(mesh, 1U, 3U, &new_face_id, &report) != HENKA_SUCCESS ||
        new_face_id != 2U || henka_authoring_mesh_get_counts(mesh).faces != 2U ||
        henka_authoring_mesh_get_face(mesh, 1U)->corner_count != 3U ||
        henka_authoring_mesh_get_face(mesh, new_face_id)->corner_count != 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("vertex topology operations");
}

static int test_interior_triangle_edge_flip_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* seam_mesh = NULL;
    henka_authoring_edge_id interior_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id boundary_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id incident_face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id opposite_vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    henka_authoring_modeling_report report = {0};
    henka_authoring_vertex_id old_endpoints[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_triangulate_face(mesh, 1U, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (size_t slot = 0U; slot < desc.max_edges; ++slot)
    {
        henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge == NULL) goto cleanup;
        if (edge->face_count == 2U && interior_edge_id == HENKA_AUTHORING_INVALID_ID)
        {
            interior_edge_id = edge_id;
            old_endpoints[0] = edge->vertices[0];
            old_endpoints[1] = edge->vertices[1];
            incident_face_ids[0] = edge->faces[0];
            incident_face_ids[1] = edge->faces[1];
        }
        if (edge->face_count == 1U && boundary_edge_id == HENKA_AUTHORING_INVALID_ID)
        {
            boundary_edge_id = edge_id;
        }
    }
    if (interior_edge_id == HENKA_AUTHORING_INVALID_ID ||
        boundary_edge_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    for (size_t face_index = 0U; face_index < 2U; ++face_index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, incident_face_ids[face_index]);
        if (face == NULL || face->corner_count != 3U ||
            henka_authoring_mesh_set_face_material_region(
                mesh, incident_face_ids[face_index], 13U) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_face_smoothing(
                mesh, incident_face_ids[face_index], false) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (size_t corner = 0U; corner < 3U; ++corner)
        {
            const henka_authoring_vertex_id vertex_id = face->vertices[corner];
            const henka_vec2 uv = vertex_id == old_endpoints[0]
                ? (henka_vec2){0.0f, 0.0f}
                : vertex_id == old_endpoints[1]
                    ? (henka_vec2){1.0f, 0.0f}
                    : face_index == 0U
                        ? (henka_vec2){0.0f, 1.0f}
                        : (henka_vec2){1.0f, 1.0f};
            if (vertex_id != old_endpoints[0] && vertex_id != old_endpoints[1])
            {
                opposite_vertices[face_index] = vertex_id;
            }
            if (henka_authoring_mesh_set_face_corner_uv(
                    mesh, incident_face_ids[face_index], corner, uv) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    if (opposite_vertices[0] == HENKA_AUTHORING_INVALID_ID ||
        opposite_vertices[1] == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_flip_edge(
            mesh, interior_edge_id, &new_edge_id, &report) != HENKA_SUCCESS ||
        !report.changed || new_edge_id == HENKA_AUTHORING_INVALID_ID ||
        new_edge_id == interior_edge_id ||
        henka_authoring_mesh_get_edge(mesh, interior_edge_id) != NULL ||
        henka_authoring_mesh_get_edge(mesh, new_edge_id) == NULL ||
        henka_authoring_mesh_get_edge(mesh, new_edge_id)->face_count != 2U ||
        henka_authoring_mesh_get_edge(mesh, new_edge_id)->vertices[0] == old_endpoints[0] ||
        henka_authoring_mesh_get_edge(mesh, new_edge_id)->vertices[0] == old_endpoints[1] ||
        henka_authoring_mesh_get_edge(mesh, new_edge_id)->vertices[1] == old_endpoints[0] ||
        henka_authoring_mesh_get_edge(mesh, new_edge_id)->vertices[1] == old_endpoints[1] ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0)
    {
        goto cleanup;
    }
    for (size_t slot = 0U; slot < desc.max_faces; ++slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != 3U) goto cleanup;
    }
    for (size_t face_index = 0U; face_index < 2U; ++face_index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, incident_face_ids[face_index]);
        if (face == NULL || face->material_region != 13U || face->smooth)
        {
            goto cleanup;
        }
        for (size_t corner = 0U; corner < 3U; ++corner)
        {
            const henka_authoring_vertex_id vertex_id = face->vertices[corner];
            const henka_vec2 expected_uv = vertex_id == old_endpoints[0]
                ? (henka_vec2){0.0f, 0.0f}
                : vertex_id == old_endpoints[1]
                    ? (henka_vec2){1.0f, 0.0f}
                    : vertex_id == opposite_vertices[0]
                        ? (henka_vec2){0.0f, 1.0f}
                        : vertex_id == opposite_vertices[1]
                            ? (henka_vec2){1.0f, 1.0f}
                            : (henka_vec2){NAN, NAN};
            if (!isfinite(expected_uv.x) || !isfinite(expected_uv.y) ||
                fabsf(face->uvs[corner].x - expected_uv.x) > 0.0001f ||
                fabsf(face->uvs[corner].y - expected_uv.y) > 0.0001f)
            {
                goto cleanup;
            }
        }
    }

    before = after;
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_flip_edge(mesh, boundary_edge_id, &new_edge_id, &report) == HENKA_SUCCESS ||
        report.changed ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    rejected = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &rejected, sizeof(before)) != 0)
    {
        goto cleanup;
    }
    {
        henka_authoring_edge_id seam_edge_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_edge_id seam_new_edge_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_mesh_counts seam_before;
        henka_authoring_mesh_counts seam_after;
        bool seam_uv_changed = false;
        if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &seam_mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_triangulate_face(seam_mesh, 1U, &report) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (size_t slot = 0U; slot < desc.max_edges; ++slot)
        {
            henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
            const henka_authoring_edge* edge;
            if (henka_authoring_mesh_get_edge_id_at(seam_mesh, slot, &edge_id) != HENKA_SUCCESS)
            {
                continue;
            }
            edge = henka_authoring_mesh_get_edge(seam_mesh, edge_id);
            if (edge != NULL && edge->face_count == 2U)
            {
                seam_edge_id = edge_id;
                break;
            }
        }
        if (seam_edge_id == HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
        {
            const henka_authoring_edge* seam_edge = henka_authoring_mesh_get_edge(
                seam_mesh, seam_edge_id);
            const henka_authoring_face_id seam_face_id = seam_edge->faces[1];
            const henka_authoring_face* seam_face = henka_authoring_mesh_get_face(
                seam_mesh, seam_face_id);
            for (size_t corner = 0U; corner < 3U; ++corner)
            {
                if (seam_face->vertices[corner] == seam_edge->vertices[0])
                {
                    if (henka_authoring_mesh_set_face_corner_uv(
                            seam_mesh, seam_face_id, corner, (henka_vec2){9.0f, 9.0f}) !=
                        HENKA_SUCCESS)
                    {
                        goto cleanup;
                    }
                    seam_uv_changed = true;
                    break;
                }
            }
        }
        if (!seam_uv_changed)
        {
            goto cleanup;
        }
        seam_before = henka_authoring_mesh_get_counts(seam_mesh);
        report = (henka_authoring_modeling_report){0};
        if (henka_authoring_mesh_flip_edge(
                seam_mesh, seam_edge_id, &seam_new_edge_id, &report) == HENKA_SUCCESS ||
            report.changed ||
            !henka_authoring_mesh_validate(seam_mesh))
        {
            goto cleanup;
        }
        seam_after = henka_authoring_mesh_get_counts(seam_mesh);
        if (memcmp(&seam_before, &seam_after, sizeof(seam_before)) != 0)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(seam_mesh);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("interior triangle edge flip operation");
}

static int test_vertex_bevel_operations(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id result_vertices[16];
    henka_authoring_modeling_report report;
    size_t result_count = 0U;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bevel_vertices(
            mesh, (const henka_authoring_vertex_id[]){1U}, 1U, 0.2f,
            result_vertices, 16U, &result_count, &report) != HENKA_SUCCESS ||
        !report.changed || result_count != 2U ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices + 1U ||
        henka_authoring_mesh_get_vertex(mesh, 1U) != NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_vec3 positions[3] = {
            {1.0f, 0.0f, 0.0f}, {-0.5f, 0.0f, 0.8660254f}, {-0.5f, 0.0f, -0.8660254f}};
        const henka_authoring_vertex_id faces[3][3] = {{1U, 2U, 3U}, {1U, 3U, 4U}, {1U, 4U, 2U}};
        size_t index;
        for (index = 0U; index < 3U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS) goto cleanup;
        }
        for (index = 0U; index < 3U; ++index)
        {
            if (henka_authoring_mesh_add_face(mesh, faces[index], 3U, 0U, false, &(henka_authoring_face_id){0U}) != HENKA_SUCCESS) goto cleanup;
        }
    }
    if (henka_authoring_mesh_bevel_vertices(
            mesh, (const henka_authoring_vertex_id[]){1U}, 1U, 0.1f,
            result_vertices, 16U, &result_count, &report) != HENKA_SUCCESS ||
        result_count != 3U || henka_authoring_mesh_get_counts(mesh).faces != 4U ||
        henka_authoring_mesh_get_vertex(mesh, 1U) != NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bevel_vertices(
            mesh, (const henka_authoring_vertex_id[]){1U}, 1U, 0.0f,
            result_vertices, 16U, &result_count, &report) == HENKA_SUCCESS ||
        (after = henka_authoring_mesh_get_counts(mesh), memcmp(&before, &after, sizeof(before)) != 0) ||
        henka_authoring_mesh_get_vertex(mesh, 1U) == NULL)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("vertex bevel operations");
}

static int test_history_rejects_foreign_mesh(void)
{
    const henka_authoring_mesh_desc desc = {8U, 12U, 4U, 4U};
    henka_authoring_mesh* owner = NULL;
    henka_authoring_mesh* foreign = NULL;
    henka_authoring_mesh_history* history = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    const henka_authoring_face* foreign_face;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &owner) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_create(owner, 4U, &history) != HENKA_SUCCESS ||
        henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &foreign) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_id_at(owner, 0U, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_remove_face(owner, face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_checkpoint(history, owner) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    foreign_face = henka_authoring_mesh_get_face(foreign, 1U);
    if (foreign_face != NULL)
    {
        face_id = foreign_face->id;
    }
    if (foreign_face == NULL ||
        henka_authoring_mesh_history_checkpoint(history, foreign) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_history_undo(history, foreign) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_get_face(foreign, face_id) == NULL ||
        !henka_authoring_mesh_validate(foreign))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_history_destroy(history);
    henka_authoring_mesh_destroy(foreign);
    henka_authoring_mesh_destroy(owner);
    return result ? 1 : fail("history rejects foreign mesh");
}

static int test_history_accepts_same_lineage_clone(void)
{
    const henka_authoring_mesh_desc desc = {8U, 12U, 4U, 4U};
    henka_authoring_mesh* owner = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_history* history = NULL;
    henka_authoring_vertex_id vertex_id = HENKA_AUTHORING_INVALID_ID;
    const henka_authoring_vertex* vertex;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &owner) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_create(owner, 4U, &history) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(owner, &candidate) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_vertex_id_at(candidate, 0U, &vertex_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_vertex_position(
            candidate, vertex_id, (henka_vec3){0.25f, 0.0f, 0.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_checkpoint(history, candidate) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_undo(history, candidate) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    vertex = henka_authoring_mesh_get_vertex(candidate, vertex_id);
    if (vertex == NULL || fabsf(vertex->position.x + 1.0f) > 0.0001f ||
        !henka_authoring_mesh_validate(candidate))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_history_destroy(history);
    henka_authoring_mesh_destroy(candidate);
    henka_authoring_mesh_destroy(owner);
    return result ? 1 : fail("history accepts same-lineage clone");
}

static int test_boundary_edge_bevel_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t face_slot;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bevel_edge(mesh, 1U, 0.2f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 2U || report.created_faces != 1U ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices + 2U ||
        henka_authoring_mesh_get_counts(mesh).edges != before.edges + 3U ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces + 1U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < henka_authoring_mesh_get_desc(mesh).max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_bevel_edge(mesh, 1U, 2.0f, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        henka_authoring_mesh_get_vertex(mesh, 1U) == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_edge(mesh, 1U) == NULL ||
        henka_authoring_mesh_get_edge(mesh, 1U)->face_count != 2U)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_bevel_edge(mesh, 1U, 0.2f, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("boundary edge bevel operation");
}

static int test_boundary_edge_batch_bevel_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[8] = {
        {-1.5f, -1.0f, 0.0f}, {-0.5f, -1.0f, 0.0f}, {-0.5f, 0.0f, 0.0f},
        {-1.5f, 0.0f, 0.0f}, {1.5f, -1.0f, 0.0f}, {2.5f, -1.0f, 0.0f},
        {2.5f, 0.0f, 0.0f}, {1.5f, 0.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id adjacent_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge_id;
    henka_result batch_result;
    size_t edge_slot;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (edge_slot = 0U; edge_slot < 8U; ++edge_slot)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[edge_slot], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, face_vertices[0], 4U, 0U, true, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, face_vertices[1], 4U, 0U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (edge_slot = 0U; edge_slot < henka_authoring_mesh_get_desc(mesh).max_edges; ++edge_slot)
    {
        if (henka_authoring_mesh_get_edge_id_at(mesh, edge_slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
            if (edge == NULL || edge->face_count != 1U)
            {
                goto cleanup;
            }
            if ((edge->vertices[0] == 1U && edge->vertices[1] == 2U) ||
                (edge->vertices[0] == 2U && edge->vertices[1] == 1U))
            {
                selected_edges[0] = edge_id;
            }
            else if ((edge->vertices[0] == 5U && edge->vertices[1] == 6U) ||
                (edge->vertices[0] == 6U && edge->vertices[1] == 5U))
            {
                selected_edges[1] = edge_id;
            }
            else if ((edge->vertices[0] == 2U && edge->vertices[1] == 3U) ||
                (edge->vertices[0] == 3U && edge->vertices[1] == 2U))
            {
                adjacent_edges[0] = edge_id;
            }
            else if ((edge->vertices[0] == 6U && edge->vertices[1] == 7U) ||
                (edge->vertices[0] == 7U && edge->vertices[1] == 6U))
            {
                adjacent_edges[1] = edge_id;
            }
        }
    }
    if (selected_edges[0] == HENKA_AUTHORING_INVALID_ID ||
        selected_edges[1] == HENKA_AUTHORING_INVALID_ID ||
        adjacent_edges[0] == HENKA_AUTHORING_INVALID_ID ||
        adjacent_edges[1] == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    batch_result = henka_authoring_mesh_bevel_edges(
        mesh, selected_edges, 2U, 0.1f, &report);
    if (batch_result != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 4U || report.created_faces != 2U ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices + 4U ||
        henka_authoring_mesh_get_counts(mesh).edges != before.edges + 6U ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces + 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    batch_result = henka_authoring_mesh_bevel_edges(
        mesh, adjacent_edges, 2U, 0.1f, &report);
    if (batch_result == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("boundary edge batch bevel operation");
}

static int test_same_face_boundary_edge_batch_bevel_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[4] = {
        {-1.0f, -1.0f, 0.0f}, {1.0f, -1.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {-1.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[4] = {1U, 2U, 3U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge_id;
    size_t edge_slot;
    size_t selected_count = 0U;
    size_t vertex_slot;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (vertex_slot = 0U; vertex_slot < 4U; ++vertex_slot)
    {
        henka_authoring_vertex_id vertex_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[vertex_slot], (henka_vec2){0.0f, 0.0f}, 0U,
                &vertex_id) != HENKA_SUCCESS || vertex_id != vertex_slot + 1U)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, face_vertices, 4U, 0U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, edge_slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge == NULL || edge->face_count != 1U)
        {
            goto cleanup;
        }
        if ((edge->vertices[0] == 1U && edge->vertices[1] == 2U) ||
            (edge->vertices[0] == 2U && edge->vertices[1] == 1U) ||
            (edge->vertices[0] == 2U && edge->vertices[1] == 3U) ||
            (edge->vertices[0] == 3U && edge->vertices[1] == 2U))
        {
            if (selected_count >= 2U)
            {
                goto cleanup;
            }
            selected_edges[selected_count++] = edge_id;
        }
    }
    if (selected_count != 2U)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bevel_edges(
            mesh, selected_edges, 2U, 2.0f, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_bevel_edges(
            mesh, selected_edges, 2U, 0.1f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 4U ||
        report.created_faces != 3U ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices + 4U ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces + 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.edges <= before.edges)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("same-face boundary edge batch bevel operation");
}


static int test_same_face_boundary_bevel_supports_large_configured_face(void)
{
    enum { CORNER_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {
        160U, 256U, 128U, CORNER_COUNT * 2U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_edge_id selected_edges[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    clock_t start;
    clock_t finish;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 25U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, CORNER_COUNT, 25U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != CORNER_COUNT)
        {
            goto cleanup;
        }
        memcpy(selected_edges, face->edges, sizeof(selected_edges));
    }

    before = henka_authoring_mesh_get_counts(mesh);
    start = clock();
    if (henka_authoring_mesh_bevel_edges(
            mesh, selected_edges, CORNER_COUNT, 0.02f, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    finish = clock();
    if ((double)(finish - start) / (double)CLOCKS_PER_SEC > 4.0)
    {
        (void)fprintf(stderr,
            "40-edge same-face boundary bevel exceeded 4 CPU seconds\n");
        goto cleanup;
    }

    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_face* source_face =
            henka_authoring_mesh_get_face(mesh, face_id);
        if (!report.changed ||
            report.created_vertices != CORNER_COUNT * 2U ||
            report.created_faces != CORNER_COUNT * 2U ||
            after.vertices != before.vertices + CORNER_COUNT * 2U ||
            after.faces != before.faces + CORNER_COUNT * 2U ||
            source_face == NULL ||
            source_face->corner_count != CORNER_COUNT * 2U ||
            source_face->material_region != 25U || !source_face->smooth ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }

    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("large configured same-face boundary bevel");
}

static int test_single_quad_face_cut_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_modeling_report report = {0};
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t face_slot;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_loop_cut_face(
            mesh, 1U, 0U, 0.5f, &new_face_id, &report) != HENKA_SUCCESS ||
        !report.changed || new_face_id == HENKA_AUTHORING_INVALID_ID ||
        report.created_vertices != 2U || report.created_faces != 1U ||
        henka_authoring_mesh_get_face(mesh, new_face_id) == NULL ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices + 2U ||
        henka_authoring_mesh_get_counts(mesh).edges != before.edges + 3U ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces + 1U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < henka_authoring_mesh_get_desc(mesh).max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_loop_cut_face(
            mesh, 1U, 0U, 0.0f, &new_face_id, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_loop_cut_face(
            mesh, 1U, 0U, 0.5f, &new_face_id, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("single quad face cut operation");
}

static int test_multi_cut_single_quad_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[4] = {
        {-1.0f, -1.0f, 0.0f}, {1.0f, -1.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {-1.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[4] = {1U, 2U, 3U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t face_slot;
    size_t vertex_slot;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (size_t index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, face_vertices, 4U, 0U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_loop_cut_face_multi(
            mesh, face_id, 0U, 2U, &last_face_id, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 4U ||
        report.created_edges != 6U || report.created_faces != 2U ||
        last_face_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 4U ||
        after.edges != before.edges + 6U || after.faces != before.faces + 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (vertex_slot = 0U; vertex_slot < henka_authoring_mesh_get_desc(mesh).max_vertices;
         ++vertex_slot)
    {
        henka_authoring_vertex_id vertex_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_vertex* vertex;
        if (henka_authoring_mesh_get_vertex_id_at(mesh, vertex_slot, &vertex_id) != HENKA_SUCCESS ||
            vertex_id <= 4U)
        {
            continue;
        }
        vertex = henka_authoring_mesh_get_vertex(mesh, vertex_id);
        if (vertex == NULL || fabsf(fabsf(vertex->position.x) - (1.0f / 3.0f)) > 0.0001f ||
            (fabsf(vertex->position.y + 1.0f) > 0.0001f &&
             fabsf(vertex->position.y - 1.0f) > 0.0001f))
        {
            goto cleanup;
        }
    }
    for (face_slot = 0U; face_slot < henka_authoring_mesh_get_desc(mesh).max_faces; ++face_slot)
    {
        henka_authoring_face_id active_face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &active_face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, active_face_id);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_loop_cut_face_multi(
            mesh, face_id, 0U, 0U, &last_face_id, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    last_face_id = HENKA_AUTHORING_INVALID_ID;
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_loop_cut_face_multi(
            mesh, face_id, 0U, 1U, &last_face_id, &report) == HENKA_SUCCESS ||
        report.changed || last_face_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("multi-cut single quad operation");
}

static int test_interior_edge_bevel_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[6] = {
        {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {-1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}};
    const henka_vec2 uvs[6] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
        {0.0f, 1.0f}, {2.0f, 0.0f}, {2.0f, 1.0f}};
    const henka_authoring_vertex_id first_face[] = {1U, 2U, 3U, 4U};
    const henka_authoring_vertex_id second_face[] = {2U, 5U, 6U, 3U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_edge_id shared_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id face_id;
    henka_authoring_edge_id edge_id;
    size_t index;
    size_t face_slot;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 6U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(mesh, first_face, 4U, 0U, true, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh, second_face, 4U, 0U, true, &face_id) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < henka_authoring_mesh_get_desc(mesh).max_edges; ++index)
    {
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
            if (edge != NULL && edge->face_count == 2U &&
                ((edge->vertices[0] == 2U && edge->vertices[1] == 3U) ||
                 (edge->vertices[0] == 3U && edge->vertices[1] == 2U)))
            {
                shared_edge = edge_id;
                break;
            }
        }
    }
    if (shared_edge == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bevel_edges(
            mesh, &shared_edge, 1U, 0.2f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 2U || report.removed_vertices != 0U ||
        report.created_faces != 1U ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices + 2U ||
        henka_authoring_mesh_get_counts(mesh).edges != before.edges + 3U ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces + 1U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < henka_authoring_mesh_get_desc(mesh).max_faces; ++face_slot)
    {
        henka_authoring_face_id active_face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &active_face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, active_face_id);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_bevel_edge(mesh, shared_edge, 0.0f, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("interior edge bevel operation");
}

static int test_multi_interior_edge_bevel_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 8U};
    const henka_vec3 positions[12] = {
        {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {-1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 1.0f, 0.0f},
        {3.0f, 1.0f, 0.0f}, {4.25f, 0.0f, 0.0f}, {4.25f, 1.0f, 0.0f}};
    const henka_vec2 uvs[12] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f},
        {2.0f, 0.0f}, {2.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f},
        {1.0f, 1.0f}, {0.0f, 1.0f}, {2.0f, 0.0f}, {2.0f, 1.0f}};
    const henka_authoring_vertex_id faces[4][4] = {
        {1U, 2U, 3U, 4U}, {2U, 5U, 6U, 3U},
        {7U, 8U, 9U, 10U}, {8U, 11U, 12U, 9U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_edge_id interior_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id boundary_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge_id;
    size_t index;
    size_t face_slot;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 12U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 0U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < henka_authoring_mesh_get_desc(mesh).max_edges; ++index)
    {
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
            if (edge == NULL)
            {
                continue;
            }
            if (edge->face_count == 2U &&
                ((edge->vertices[0] == 2U && edge->vertices[1] == 3U) ||
                 (edge->vertices[0] == 3U && edge->vertices[1] == 2U)))
            {
                interior_edges[0] = edge_id;
            }
            else if (edge->face_count == 2U &&
                ((edge->vertices[0] == 8U && edge->vertices[1] == 9U) ||
                 (edge->vertices[0] == 9U && edge->vertices[1] == 8U)))
            {
                interior_edges[1] = edge_id;
            }
            else if (boundary_edge == HENKA_AUTHORING_INVALID_ID && edge->face_count == 1U)
            {
                boundary_edge = edge_id;
            }
        }
    }
    if (interior_edges[0] == HENKA_AUTHORING_INVALID_ID ||
        interior_edges[1] == HENKA_AUTHORING_INVALID_ID ||
        boundary_edge == HENKA_AUTHORING_INVALID_ID ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_edge_id mixed_edges[2] = {
            interior_edges[0], boundary_edge};
        henka_authoring_mesh_counts mixed_after;
        report = (henka_authoring_modeling_report){0};
        if (henka_authoring_mesh_bevel_edges(
                mesh, mixed_edges, 2U, 0.2f, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
            report.changed)
        {
            goto cleanup;
        }
        mixed_after = henka_authoring_mesh_get_counts(mesh);
        if (memcmp(&before, &mixed_after, sizeof(before)) != 0)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_bevel_edges(
            mesh, interior_edges, 2U, 0.3f, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_bevel_edges(
            mesh, interior_edges, 2U, 0.2f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 4U ||
        report.removed_vertices != 0U || report.created_edges != 6U ||
        report.created_faces != 2U)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 4U ||
        after.edges != before.edges + 6U || after.faces != before.faces + 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < henka_authoring_mesh_get_desc(mesh).max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("multiple interior edge bevel operation");
}

static int test_connected_interior_edge_bevel_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {2.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id faces[3][4] = {
        {1U, 2U, 6U, 5U}, {2U, 3U, 7U, 6U}, {3U, 4U, 8U, 7U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_id;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 3U; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 0U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < desc.max_edges; ++index)
    {
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge == NULL || edge->face_count != 2U)
        {
            continue;
        }
        if ((edge->vertices[0] == 2U && edge->vertices[1] == 6U) ||
            (edge->vertices[0] == 6U && edge->vertices[1] == 2U))
        {
            selected_edges[0] = edge_id;
        }
        else if ((edge->vertices[0] == 3U && edge->vertices[1] == 7U) ||
            (edge->vertices[0] == 7U && edge->vertices[1] == 3U))
        {
            selected_edges[1] = edge_id;
        }
    }
    if (selected_edges[0] == HENKA_AUTHORING_INVALID_ID ||
        selected_edges[1] == HENKA_AUTHORING_INVALID_ID ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bevel_edges(
            mesh, selected_edges, 2U, 0.9f, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_bevel_edges(
            mesh, selected_edges, 2U, 0.1f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 4U ||
        report.created_edges != 6U || report.created_faces != 2U)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 4U ||
        after.edges != before.edges + 6U || after.faces != before.faces + 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("connected interior edge bevel operation");
}

static int test_branching_interior_edge_bevel_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 8U};
    const henka_vec3 positions[7] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {-1.0f, 0.0f, 0.0f}, {1.5f, 1.0f, 0.0f}, {-0.5f, 1.5f, 0.0f},
        {-1.5f, -0.5f, 0.0f}};
    const henka_authoring_vertex_id faces[3][4] = {
        {1U, 2U, 5U, 3U}, {1U, 3U, 6U, 4U}, {1U, 4U, 7U, 2U}};
    const henka_authoring_vertex_id selected_pairs[3][2] = {
        {1U, 2U}, {1U, 3U}, {1U, 4U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* extrusion_mesh = NULL;
    henka_authoring_edge_id selected_edges[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    henka_result branch_result;
    size_t index;
    size_t corner;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 7U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 3U; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 7U, false, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (corner = 0U; corner < 4U; ++corner)
        {
            const float vertex_uv = (float)faces[index][corner] * 0.25f;
            if (henka_authoring_mesh_set_face_corner_uv(
                    mesh, face_id, corner,
                    (henka_vec2){vertex_uv, vertex_uv * 2.0f}) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    for (index = 0U; index < desc.max_edges; ++index)
    {
        const henka_authoring_edge* edge;
        henka_authoring_edge_id edge_id;
        size_t pair_index;
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge == NULL || edge->face_count != 2U)
        {
            continue;
        }
        for (pair_index = 0U; pair_index < 3U; ++pair_index)
        {
            if ((edge->vertices[0] == selected_pairs[pair_index][0] &&
                 edge->vertices[1] == selected_pairs[pair_index][1]) ||
                (edge->vertices[0] == selected_pairs[pair_index][1] &&
                 edge->vertices[1] == selected_pairs[pair_index][0]))
            {
                selected_edges[pair_index] = edge_id;
            }
        }
    }
    if (selected_edges[0] == HENKA_AUTHORING_INVALID_ID ||
        selected_edges[1] == HENKA_AUTHORING_INVALID_ID ||
        selected_edges[2] == HENKA_AUTHORING_INVALID_ID ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_clone(mesh, &extrusion_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_mesh_counts extrusion_before =
            henka_authoring_mesh_get_counts(extrusion_mesh);
        henka_authoring_mesh_counts extrusion_after;
        report = (henka_authoring_modeling_report){0};
        branch_result = henka_authoring_mesh_extrude_interior_edges(
            extrusion_mesh, selected_edges, 3U, 0.0f, &report);
        extrusion_after = henka_authoring_mesh_get_counts(extrusion_mesh);
        if (branch_result != HENKA_ERROR_INVALID_ARGUMENT || report.changed ||
            memcmp(&extrusion_before, &extrusion_after,
                   sizeof(extrusion_before)) != 0 ||
            !henka_authoring_mesh_validate(extrusion_mesh))
        {
            goto cleanup;
        }
        report = (henka_authoring_modeling_report){0};
        branch_result = henka_authoring_mesh_extrude_interior_edges(
            extrusion_mesh, selected_edges, 3U, 0.25f, &report);
        if (branch_result != HENKA_SUCCESS || !report.changed ||
            report.created_vertices != 7U || report.created_edges != 15U ||
            report.created_faces != 9U ||
            !henka_authoring_mesh_validate(extrusion_mesh))
        {
            goto cleanup;
        }
        extrusion_after = henka_authoring_mesh_get_counts(extrusion_mesh);
        if (extrusion_after.vertices != extrusion_before.vertices + 7U ||
            extrusion_after.edges != extrusion_before.edges + 15U ||
            extrusion_after.faces != extrusion_before.faces + 9U)
        {
            goto cleanup;
        }
    }
    henka_authoring_mesh_destroy(extrusion_mesh);
    extrusion_mesh = NULL;
    report = (henka_authoring_modeling_report){0};
    branch_result = henka_authoring_mesh_bevel_edges(
        mesh, selected_edges, 3U, 2.0f, &report);
    if (branch_result == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    branch_result = henka_authoring_mesh_bevel_edges(
            mesh, selected_edges, 3U, 0.1f, &report);
    if (branch_result != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 8U ||
        report.created_edges != 15U || report.created_faces != 4U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 8U ||
        after.faces != before.faces + 4U)
    {
        goto cleanup;
    }
    for (index = 0U; index < desc.max_faces; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, index, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->material_region != 7U || face->smooth)
        {
            goto cleanup;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            if (!isfinite(face->uvs[corner].x) || !isfinite(face->uvs[corner].y))
            {
                goto cleanup;
            }
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(extrusion_mesh);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("branching interior edge bevel operation");
}

static int test_quad_strip_loop_cut_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_vec2 uvs[8] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f},
        {2.0f, 0.0f}, {2.0f, 1.0f}, {3.0f, 0.0f}, {3.0f, 1.0f}};
    const henka_authoring_vertex_id faces[3][4] = {
        {1U, 2U, 3U, 4U}, {2U, 5U, 6U, 3U}, {5U, 7U, 8U, 6U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge_id;
    henka_authoring_edge_id start_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id primary_cut_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    bool closed = true;
    size_t index;
    size_t face_slot;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 3U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 0U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < henka_authoring_mesh_get_desc(mesh).max_edges; ++index)
    {
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
            if (edge != NULL && edge->face_count == 1U &&
                ((edge->vertices[0] == 1U && edge->vertices[1] == 4U) ||
                 (edge->vertices[0] == 4U && edge->vertices[1] == 1U)))
            {
                start_edge_id = edge_id;
                break;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (start_edge_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_loop_cut_quad_strip(
            mesh, start_edge_id, 0.5f, &new_face_id, &primary_cut_edge_id,
            &closed, &report) != HENKA_SUCCESS || closed || !report.changed ||
        report.created_vertices != 4U || report.created_edges != 7U ||
        report.created_faces != 3U || new_face_id == HENKA_AUTHORING_INVALID_ID ||
        primary_cut_edge_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 4U ||
        after.edges != before.edges + 7U || after.faces != before.faces + 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < henka_authoring_mesh_get_desc(mesh).max_faces; ++face_slot)
    {
        henka_authoring_face_id active_face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &active_face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, active_face_id);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("quad strip loop cut operation");
}

static int test_multi_face_loop_cut_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f},
        {4.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id faces[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    const henka_authoring_face_id selected_faces[2] = {1U, 2U};
    const henka_authoring_face_id duplicate_faces[2] = {1U, 1U};
    henka_authoring_face_id new_face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts unchanged;
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    size_t result_count = 0U;
    size_t index;
    henka_result duplicate_result;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){(float)(index % 4U),
                    (float)(index / 4U)}, 0U, &(henka_authoring_vertex_id){0U}) !=
            HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 2U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 0U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    unchanged = before;
    duplicate_result = henka_authoring_mesh_loop_cut_faces(
            mesh, duplicate_faces, 2U, 0U, 0.5f, new_face_ids, 2U,
            &result_count, &report);
    after = henka_authoring_mesh_get_counts(mesh);
    if (duplicate_result != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed ||
        memcmp(&unchanged, &after, sizeof(unchanged)) != 0)
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    {
        if (henka_authoring_mesh_loop_cut_faces(
                mesh, selected_faces, 2U, 0U, 0.5f, new_face_ids, 2U,
                &result_count, &report) != HENKA_SUCCESS ||
            result_count != 2U || !report.changed || report.created_vertices != 4U ||
            report.created_edges != 6U || report.created_faces != 2U ||
            new_face_ids[0] == HENKA_AUTHORING_INVALID_ID ||
            new_face_ids[1] == HENKA_AUTHORING_INVALID_ID ||
            new_face_ids[0] == new_face_ids[1] ||
            henka_authoring_mesh_get_face(mesh, new_face_ids[0]) == NULL ||
            henka_authoring_mesh_get_face(mesh, new_face_ids[1]) == NULL)
        {
            goto cleanup;
        }
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 4U ||
        after.edges != before.edges + 6U ||
        after.faces != before.faces + 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    {
        const henka_authoring_mesh_desc limited_desc = {32U, 64U, 3U, 8U};
        henka_authoring_mesh* limited_mesh = NULL;
        henka_authoring_mesh_counts limited_before;
        henka_authoring_mesh_counts limited_after;
        henka_authoring_face_id limited_new_faces[2] = {1U, 2U};
        henka_authoring_modeling_report limited_report = {0};
        size_t limited_result_count = 99U;
        bool limited_ok = true;

        if (henka_authoring_mesh_create(&limited_desc, &limited_mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 8U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    limited_mesh,
                    positions[index],
                    (henka_vec2){(float)(index % 4U), (float)(index / 4U)},
                    0U,
                    &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
            {
                limited_ok = false;
                break;
            }
        }
        for (index = 0U; limited_ok && index < 2U; ++index)
        {
            if (henka_authoring_mesh_add_face(
                    limited_mesh,
                    faces[index],
                    4U,
                    0U,
                    true,
                    &face_id) != HENKA_SUCCESS)
            {
                limited_ok = false;
            }
        }
        limited_before = henka_authoring_mesh_get_counts(limited_mesh);
        if (limited_ok &&
            (henka_authoring_mesh_loop_cut_faces(
                 limited_mesh,
                 selected_faces,
                 2U,
                 0U,
                 0.5f,
                 limited_new_faces,
                 2U,
                 &limited_result_count,
                 &limited_report) != HENKA_ERROR_LIMIT ||
             limited_result_count != 0U || limited_report.changed ||
             limited_new_faces[0] != HENKA_AUTHORING_INVALID_ID ||
             limited_new_faces[1] != HENKA_AUTHORING_INVALID_ID))
        {
            limited_ok = false;
        }
        limited_after = henka_authoring_mesh_get_counts(limited_mesh);
        if (!limited_ok ||
            memcmp(&limited_before, &limited_after, sizeof(limited_before)) != 0 ||
            !henka_authoring_mesh_validate(limited_mesh))
        {
            henka_authoring_mesh_destroy(limited_mesh);
            goto cleanup;
        }
        henka_authoring_mesh_destroy(limited_mesh);
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("multi-face loop cut operation");
}

static int test_closed_quad_ring_loop_cut_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 1.0f}};
    const henka_vec2 uvs[8] = {
        {0.00f, 0.0f}, {0.25f, 0.0f}, {0.50f, 0.0f}, {0.75f, 0.0f},
        {0.00f, 1.0f}, {0.25f, 1.0f}, {0.50f, 1.0f}, {0.75f, 1.0f}};
    const henka_authoring_vertex_id faces[4][4] = {
        {1U, 5U, 6U, 2U}, {2U, 6U, 7U, 3U},
        {3U, 7U, 8U, 4U}, {4U, 8U, 5U, 1U}};
    const henka_vec2 face_uvs[4][4] = {
        {{0.00f, 0.0f}, {0.00f, 1.0f}, {0.00f, 1.0f}, {0.00f, 0.0f}},
        {{0.00f, 0.0f}, {0.00f, 1.0f}, {0.00f, 1.0f}, {0.00f, 0.0f}},
        {{0.00f, 0.0f}, {0.00f, 1.0f}, {0.00f, 1.0f}, {0.00f, 0.0f}},
        {{0.00f, 0.0f}, {0.00f, 1.0f}, {0.00f, 1.0f}, {0.00f, 0.0f}}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id;
    henka_authoring_edge_id start_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id primary_cut_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id slide_edges[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    bool closed = false;
    size_t index;
    size_t corner;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 0U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (corner = 0U; corner < 4U; ++corner)
        {
            if (henka_authoring_mesh_set_face_corner_uv(
                    mesh, face_id, corner, face_uvs[index][corner]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    for (index = 0U; index < henka_authoring_mesh_get_desc(mesh).max_edges; ++index)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge != NULL && edge->face_count == 2U &&
            ((edge->vertices[0] == 1U && edge->vertices[1] == 5U) ||
             (edge->vertices[0] == 5U && edge->vertices[1] == 1U)))
        {
            start_edge_id = edge_id;
            break;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    {
        henka_authoring_quad_strip_step steps[8];
        size_t step_count = 0U;
        bool walk_closed = false;
        const henka_result walk_result = henka_authoring_topology_walk_quad_strip(
            mesh, start_edge_id, steps, 8U, &step_count, &walk_closed);
        if (walk_result != HENKA_SUCCESS || step_count != 4U || !walk_closed)
        {
            goto cleanup;
        }
    }
    if (start_edge_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_loop_cut_quad_strip(
            mesh, start_edge_id, 0.5f, &new_face_id, &primary_cut_edge_id,
            &closed, &report) != HENKA_SUCCESS || !closed || !report.changed ||
        report.created_vertices != 4U || report.created_edges != 8U ||
        report.created_faces != 4U || new_face_id == HENKA_AUTHORING_INVALID_ID ||
        primary_cut_edge_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 4U ||
        after.edges != before.edges + 8U || after.faces != before.faces + 4U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    {
        size_t slide_edge_count = 0U;
        henka_result slide_result;
        for (index = 0U; index < henka_authoring_mesh_get_desc(mesh).max_edges; ++index)
        {
            henka_authoring_edge_id edge_id;
            const henka_authoring_edge* edge;
            if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
            {
                continue;
            }
            edge = henka_authoring_mesh_get_edge(mesh, edge_id);
            if (edge != NULL && edge->face_count == 2U &&
                edge->vertices[0] >= 9U && edge->vertices[0] <= 12U &&
                edge->vertices[1] >= 9U && edge->vertices[1] <= 12U)
            {
                if (slide_edge_count >= 4U)
                {
                    goto cleanup;
                }
                slide_edges[slide_edge_count++] = edge_id;
            }
        }
        {
            henka_authoring_edge_id ordered_edges[4];
            size_t ordered_count = 0U;
            bool ordered_closed = false;
            if (slide_edge_count != 4U ||
                henka_authoring_topology_order_edge_loop(
                    mesh, slide_edges, slide_edge_count, ordered_edges, 4U,
                    &ordered_count, &ordered_closed) != HENKA_SUCCESS ||
                ordered_count != 4U || !ordered_closed)
            {
                goto cleanup;
            }
        }
        slide_result = henka_authoring_mesh_slide_edge_loop(
            mesh, slide_edges, slide_edge_count, 0.5f, &report);
        if (slide_edge_count != 4U || slide_result != HENKA_SUCCESS ||
            !report.changed || report.created_vertices != 0U ||
            report.created_edges != 0U || report.created_faces != 0U)
        {
            goto cleanup;
        }
        for (index = 9U; index <= 12U; ++index)
        {
            const henka_authoring_vertex* vertex =
                henka_authoring_mesh_get_vertex(mesh, (henka_authoring_vertex_id)index);
            if (vertex == NULL ||
                (fabsf(vertex->position.y - 0.25f) > 0.0001f &&
                 fabsf(vertex->position.y - 0.75f) > 0.0001f))
            {
                goto cleanup;
            }
        }
        before = after;
        after = henka_authoring_mesh_get_counts(mesh);
        if (!henka_authoring_mesh_validate(mesh) ||
            memcmp(&before, &after, sizeof(before)) != 0)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("closed quad ring loop cut operation");
}

static int test_quad_strip_multi_cut_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 96U, 32U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_vec2 uvs[8] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f},
        {2.0f, 0.0f}, {2.0f, 1.0f}, {3.0f, 0.0f}, {3.0f, 1.0f}};
    const henka_authoring_vertex_id faces[3][4] = {
        {1U, 2U, 3U, 4U}, {2U, 5U, 6U, 3U}, {5U, 7U, 8U, 6U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge_id;
    henka_authoring_edge_id start_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id primary_cut_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    bool closed = true;
    size_t index;
    size_t face_slot;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 3U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 7U, false, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < henka_authoring_mesh_get_desc(mesh).max_edges; ++index)
    {
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
            if (edge != NULL && edge->face_count == 1U &&
                ((edge->vertices[0] == 1U && edge->vertices[1] == 4U) ||
                 (edge->vertices[0] == 4U && edge->vertices[1] == 1U)))
            {
                start_edge_id = edge_id;
                break;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    last_face_id = HENKA_AUTHORING_INVALID_ID;
    primary_cut_edge_id = HENKA_AUTHORING_INVALID_ID;
    closed = true;
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_loop_cut_quad_strip_multi(
            mesh, start_edge_id, SIZE_MAX, &last_face_id,
            &primary_cut_edge_id, &closed, &report) != HENKA_ERROR_LIMIT ||
        report.changed || closed ||
        last_face_id != HENKA_AUTHORING_INVALID_ID ||
        primary_cut_edge_id != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0)
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    {
        const henka_result multi_result = henka_authoring_mesh_loop_cut_quad_strip_multi(
            mesh, start_edge_id, 2U, &last_face_id, &primary_cut_edge_id,
            &closed, &report);
        if (start_edge_id == HENKA_AUTHORING_INVALID_ID ||
            multi_result != HENKA_SUCCESS || closed || !report.changed ||
            report.created_vertices != 8U || report.created_faces != 6U ||
            last_face_id == HENKA_AUTHORING_INVALID_ID ||
            primary_cut_edge_id == HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 8U ||
        after.faces != before.faces + 6U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < henka_authoring_mesh_get_desc(mesh).max_faces; ++face_slot)
    {
        henka_authoring_face_id active_face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &active_face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, active_face_id);
        if (face == NULL || face->corner_count != 4U ||
            face->material_region != 7U || face->smooth)
        {
            goto cleanup;
        }
    }

    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_loop_cut_quad_strip_multi(
            mesh, start_edge_id, 0U, &last_face_id, &primary_cut_edge_id,
            &closed, &report) == HENKA_SUCCESS || report.changed)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("quad strip multi-cut operation");
}

static int test_closed_quad_ring_multi_cut_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 96U, 32U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 1.0f}};
    const henka_authoring_vertex_id faces[4][4] = {
        {1U, 5U, 6U, 2U}, {2U, 6U, 7U, 3U},
        {3U, 7U, 8U, 4U}, {4U, 8U, 5U, 1U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge_id;
    henka_authoring_edge_id start_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id primary_cut_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    bool closed = false;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 0U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < henka_authoring_mesh_get_desc(mesh).max_edges; ++index)
    {
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
            if (edge != NULL && edge->face_count == 2U &&
                ((edge->vertices[0] == 1U && edge->vertices[1] == 5U) ||
                 (edge->vertices[0] == 5U && edge->vertices[1] == 1U)))
            {
                start_edge_id = edge_id;
                break;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (start_edge_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_loop_cut_quad_strip_multi(
            mesh, start_edge_id, 2U, &last_face_id, &primary_cut_edge_id,
            &closed, &report) != HENKA_SUCCESS || !closed || !report.changed ||
        report.created_vertices != 8U || report.created_faces != 8U ||
        last_face_id == HENKA_AUTHORING_INVALID_ID ||
        primary_cut_edge_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 8U ||
        after.faces != before.faces + 8U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("closed quad ring multi-cut operation");
}

static int test_edge_loop_slide_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[12] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f},
        {0.0f, 2.0f, 0.0f}, {1.0f, 2.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
        {0.0f, 3.0f, 0.0f}, {1.0f, 3.0f, 0.0f}, {2.0f, 3.0f, 0.0f}};
    const henka_authoring_vertex_id faces[6][4] = {
        {1U, 2U, 5U, 4U}, {2U, 3U, 6U, 5U},
        {4U, 5U, 8U, 7U}, {5U, 6U, 9U, 8U},
        {7U, 8U, 11U, 10U}, {8U, 9U, 12U, 11U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id loop_edges[3] = {
        HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id ordered_edges_first[3];
    henka_authoring_edge_id ordered_edges_second[3];
    henka_authoring_edge_id boundary_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id duplicate_edges[2];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    henka_authoring_face_id face_id;
    henka_authoring_edge_id edge_id;
    size_t row;
    size_t edge_slot;
    size_t ordered_count = 0U;
    bool ordered_closed = false;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (row = 0U; row < 12U; ++row)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[row], (henka_vec2){positions[row].x, positions[row].y},
                0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (row = 0U; row < 6U; ++row)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[row], 4U, 0U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (row = 0U; row < 3U; ++row)
    {
        if (test_find_edge_between_vertices(
                mesh, (henka_authoring_vertex_id)(2U + row * 3U),
                (henka_authoring_vertex_id)(5U + row * 3U), &loop_edges[row]) !=
            HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_topology_order_edge_loop(
            mesh, loop_edges, 3U, ordered_edges_first, 3U,
            &ordered_count, &ordered_closed) != HENKA_SUCCESS ||
        ordered_count != 3U || ordered_closed ||
        henka_authoring_topology_order_edge_loop(
            mesh, loop_edges, 3U, ordered_edges_second, 3U,
            &ordered_count, &ordered_closed) != HENKA_SUCCESS ||
        ordered_count != 3U || ordered_closed ||
        memcmp(ordered_edges_first, ordered_edges_second,
            sizeof(ordered_edges_first)) != 0)
    {
        goto cleanup;
    }
    for (edge_slot = 0U;
         edge_slot < henka_authoring_mesh_get_desc(mesh).max_edges;
         ++edge_slot)
    {
        if (henka_authoring_mesh_get_edge_id_at(mesh, edge_slot, &edge_id) ==
                HENKA_SUCCESS &&
            henka_authoring_mesh_get_edge(mesh, edge_id)->face_count == 1U)
        {
            boundary_edge = edge_id;
            break;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_slide_edge_loop(
            mesh, loop_edges, 3U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 0U ||
        report.created_edges != 0U || report.created_faces != 0U)
    {
        goto cleanup;
    }
    for (row = 0U; row < 4U; ++row)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            mesh, (henka_authoring_vertex_id)(2U + row * 3U));
        if (vertex == NULL || fabsf(vertex->position.x - 1.5f) > 0.0001f ||
            fabsf(vertex->position.y - (float)row) > 0.0001f)
        {
            goto cleanup;
        }
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    duplicate_edges[0] = loop_edges[0];
    duplicate_edges[1] = loop_edges[0];
    before = after;
    if (henka_authoring_mesh_slide_edge_loop(
            mesh, duplicate_edges, 2U, 0.25f, &report) == HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        (boundary_edge != HENKA_AUTHORING_INVALID_ID &&
         henka_authoring_mesh_slide_edge_loop(
             mesh, &boundary_edge, 1U, 0.25f, &report) == HENKA_SUCCESS))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("edge loop slide operation");
}

static int test_edge_loop_batch_slide_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[24];
    henka_authoring_edge_id selected_edges[6] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id mixed_edges[7];
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    henka_authoring_edge_id boundary_edge = HENKA_AUTHORING_INVALID_ID;
    float selected_center_x[8];
    size_t grid_index;
    size_t row;
    size_t column;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (grid_index = 0U; grid_index < 2U; ++grid_index)
    {
        for (row = 0U; row < 4U; ++row)
        {
            for (column = 0U; column < 3U; ++column)
            {
                const size_t vertex_index = grid_index * 12U + row * 3U + column;
                if (henka_authoring_mesh_add_vertex(
                        mesh,
                        (henka_vec3){
                            (float)column + (grid_index == 0U ? 0.0f : 4.0f),
                            (float)row, 0.0f},
                        (henka_vec2){(float)column / 2.0f, (float)row / 3.0f},
                        0U, &vertices[vertex_index]) != HENKA_SUCCESS)
                {
                    goto cleanup;
                }
            }
        }
        for (row = 0U; row < 3U; ++row)
        {
            for (column = 0U; column < 2U; ++column)
            {
                const size_t base = grid_index * 12U + row * 3U + column;
                const henka_authoring_vertex_id face_vertices[4] = {
                    vertices[base], vertices[base + 1U],
                    vertices[base + 4U], vertices[base + 3U]};
                if (henka_authoring_mesh_add_face(
                        mesh, face_vertices, 4U, 0U, true,
                        &(henka_authoring_face_id){0U}) != HENKA_SUCCESS)
                {
                    goto cleanup;
                }
            }
        }
        for (row = 0U; row < 3U; ++row)
        {
            if (test_find_edge_between_vertices(
                    mesh,
                    vertices[grid_index * 12U + row * 3U + 1U],
                    vertices[grid_index * 12U + (row + 1U) * 3U + 1U],
                    &selected_edges[grid_index * 3U + row]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    for (size_t edge_index = 0U; edge_index < desc.max_edges; ++edge_index)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, edge_index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge != NULL && edge->face_count == 1U)
        {
            boundary_edge = edge_id;
            break;
        }
    }
    if (boundary_edge == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_slide_edge_loops(
            mesh, selected_edges, 6U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 0U ||
        report.created_edges != 0U || report.created_faces != 0U)
    {
        goto cleanup;
    }
    for (grid_index = 0U; grid_index < 2U; ++grid_index)
    {
        for (row = 0U; row < 4U; ++row)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                mesh, vertices[grid_index * 12U + row * 3U + 1U]);
            const float expected_x = (grid_index == 0U ? 1.0f : 5.0f) + 0.5f;
            if (vertex == NULL || fabsf(vertex->position.x - expected_x) > 0.0001f ||
                fabsf(vertex->position.y - (float)row) > 0.0001f)
            {
                goto cleanup;
            }
        }
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (size_t edge_index = 0U; edge_index < 6U; ++edge_index)
    {
        mixed_edges[edge_index] = selected_edges[edge_index];
    }
    for (grid_index = 0U; grid_index < 2U; ++grid_index)
    {
        for (row = 0U; row < 4U; ++row)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                mesh, vertices[grid_index * 12U + row * 3U + 1U]);
            if (vertex == NULL)
            {
                goto cleanup;
            }
            selected_center_x[grid_index * 4U + row] = vertex->position.x;
        }
    }
    mixed_edges[6] = boundary_edge;
    before = after;
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_slide_edge_loops(
            mesh, mixed_edges, 7U, 0.25f, &report) == HENKA_SUCCESS ||
        report.changed ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &rejected, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    for (grid_index = 0U; grid_index < 2U; ++grid_index)
    {
        for (row = 0U; row < 4U; ++row)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                mesh, vertices[grid_index * 12U + row * 3U + 1U]);
            if (vertex == NULL ||
                fabsf(vertex->position.x - selected_center_x[grid_index * 4U + row]) >
                    0.0001f)
            {
                goto cleanup;
            }
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("batch edge loop slide operation");
}

static int test_uv_authoring(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    const char* island_path = "authoring_uv_island.hams";
    henka_authoring_mesh* mesh = NULL;
    henka_vec2 uv;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_project_face_uv(mesh, 1U, HENKA_AUTHORING_UV_PROJECT_Y) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_corner_uv(mesh, 1U, 2U, &uv) != HENKA_SUCCESS ||
        fabsf(uv.x - 1.0f) > 0.0001f || fabsf(uv.y - 1.0f) > 0.0001f ||
        henka_authoring_mesh_transform_face_uv(mesh, 1U, (henka_vec2){2.0f, 2.0f}, (henka_vec2){-1.0f, -1.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_pack_face_uv(mesh, 1U, 0.1f) != HENKA_SUCCESS ||
        !henka_authoring_mesh_face_uvs_are_finite(mesh, 1U) ||
        henka_authoring_mesh_get_face_corner_uv(mesh, 1U, 0U, &uv) != HENKA_SUCCESS ||
        uv.x < 0.099f || uv.y < 0.099f)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(mesh, 1U, 1U, (henka_vec2){9.0f, 9.0f}) != HENKA_SUCCESS ||
        !henka_authoring_mesh_faces_share_uv_seam(mesh, 1U, 3U))
    {
        goto cleanup;
    }

    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_vec3 positions[6] = {
            {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f}};
        const henka_authoring_vertex_id first_vertices[4] = {1U, 2U, 5U, 4U};
        const henka_authoring_vertex_id second_vertices[4] = {2U, 3U, 6U, 5U};
        const henka_vec2 first_uvs[4] = {
            {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
        const henka_vec2 second_uvs[4] = {
            {1.0f, 0.0f}, {2.0f, 0.0f}, {2.0f, 1.0f}, {1.0f, 1.0f}};
        henka_authoring_face_id first_face = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_face_id second_face = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_edge_id shared_edge = HENKA_AUTHORING_INVALID_ID;
        size_t index;

        if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 6U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, positions[index],
                    (henka_vec2){positions[index].x, positions[index].y},
                    0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (henka_authoring_mesh_add_face(
                mesh, first_vertices, 4U, 0U, true, &first_face) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_face(
                mesh, second_vertices, 4U, 0U, true, &second_face) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 4U; ++index)
        {
            if (henka_authoring_mesh_set_face_corner_uv(
                    mesh, first_face, index, first_uvs[index]) != HENKA_SUCCESS ||
                henka_authoring_mesh_set_face_corner_uv(
                    mesh, second_face, index, second_uvs[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (test_find_edge_between_vertices(mesh, 2U, 5U, &shared_edge) != HENKA_SUCCESS ||
            henka_authoring_mesh_faces_share_uv_seam(mesh, first_face, second_face) ||
            henka_authoring_mesh_set_edge_seam(mesh, shared_edge, true) != HENKA_SUCCESS ||
            !henka_authoring_mesh_edge_is_seam(mesh, shared_edge) ||
            !henka_authoring_mesh_faces_share_uv_seam(mesh, first_face, second_face) ||
            henka_authoring_mesh_transform_uv_island(
                mesh, first_face, (henka_vec2){0.5f, 0.5f}, (henka_vec2){0.1f, 0.2f}) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_corner_uv(mesh, second_face, 1U, &uv) != HENKA_SUCCESS ||
            fabsf(uv.x - 2.0f) > 0.0001f || fabsf(uv.y) > 0.0001f ||
            henka_authoring_mesh_pack_uv_island(mesh, first_face, 0.1f) != HENKA_SUCCESS ||
            !henka_authoring_mesh_face_uvs_are_finite(mesh, first_face) ||
            !henka_authoring_mesh_face_uvs_are_finite(mesh, second_face) ||
            henka_authoring_mesh_save_file(mesh, island_path) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        {
            const henka_authoring_topology_options options =
                henka_authoring_topology_options_default();
            henka_authoring_topology_report report = {0};
            if (henka_authoring_topology_analyze(mesh, &options, &report) != HENKA_SUCCESS ||
                report.uv_seam_edge_count != 1U)
            {
                goto cleanup;
            }
        }
        if (henka_authoring_mesh_set_face_corner_uv(
                mesh, first_face, 0U, (henka_vec2){9.0f, 9.0f}) != HENKA_SUCCESS ||
            henka_authoring_mesh_load_file(mesh, island_path) != HENKA_SUCCESS ||
            !henka_authoring_mesh_edge_is_seam(mesh, shared_edge) ||
            henka_authoring_mesh_get_face_corner_uv(mesh, first_face, 0U, &uv) != HENKA_SUCCESS ||
            fabsf(uv.x - 0.1f) > 0.0001f || fabsf(uv.y - 0.1f) > 0.0001f ||
            henka_authoring_mesh_set_face_corner_uv(
                mesh, second_face, 0U, (henka_vec2){1.25f, 0.1f}) != HENKA_SUCCESS ||
            !henka_authoring_mesh_faces_share_uv_seam(mesh, first_face, second_face))
        {
            goto cleanup;
        }
        {
            henka_vec2 unchanged_uv;
            if (henka_authoring_mesh_get_face_corner_uv(
                    mesh, second_face, 1U, &unchanged_uv) != HENKA_SUCCESS ||
                henka_authoring_mesh_transform_uv_island(
                    mesh, first_face, (henka_vec2){2.0f, 2.0f}, (henka_vec2){0.0f, 0.0f}) != HENKA_SUCCESS ||
                henka_authoring_mesh_get_face_corner_uv(mesh, second_face, 1U, &uv) != HENKA_SUCCESS ||
                fabsf(uv.x - unchanged_uv.x) > 0.0001f ||
                fabsf(uv.y - unchanged_uv.y) > 0.0001f)
            {
                goto cleanup;
            }
        }
    }
    result = 1;

cleanup:
    remove(island_path);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("UV authoring");
}

static bool test_uv_face_bounds(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_vec2* out_minimum,
    henka_vec2* out_maximum)
{
    const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_id);
    henka_vec2 minimum = {0.0f, 0.0f};
    henka_vec2 maximum = {0.0f, 0.0f};
    size_t corner;

    if (face == NULL || face->uvs == NULL || face->corner_count == 0U ||
        out_minimum == NULL || out_maximum == NULL)
    {
        return false;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_vec2 uv = face->uvs[corner];
        if (!isfinite(uv.x) || !isfinite(uv.y))
        {
            return false;
        }
        if (corner == 0U || uv.x < minimum.x) minimum.x = uv.x;
        if (corner == 0U || uv.y < minimum.y) minimum.y = uv.y;
        if (corner == 0U || uv.x > maximum.x) maximum.x = uv.x;
        if (corner == 0U || uv.y > maximum.y) maximum.y = uv.y;
    }
    *out_minimum = minimum;
    *out_maximum = maximum;
    return true;
}

static int test_uv_global_packing(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {5.0f, 0.0f, 0.0f},
        {5.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_vec2 uvs[8] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f},
        {3.0f, 0.0f}, {5.0f, 0.0f}, {5.0f, 1.0f}, {3.0f, 1.0f}};
    const henka_authoring_vertex_id first_face_vertices[4] = {1U, 2U, 3U, 4U};
    const henka_authoring_vertex_id second_face_vertices[4] = {5U, 6U, 7U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* repeat = NULL;
    henka_authoring_face_id first_face = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id second_face = HENKA_AUTHORING_INVALID_ID;
    henka_vec2 first_minimum;
    henka_vec2 first_maximum;
    henka_vec2 second_minimum;
    henka_vec2 second_maximum;
    henka_vec2 before_invalid;
    henka_vec2 after_invalid;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, first_face_vertices, 4U, 0U, true, &first_face) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, second_face_vertices, 4U, 0U, true, &second_face) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(mesh, &repeat) != HENKA_SUCCESS ||
        henka_authoring_mesh_pack_uv_islands(mesh, 0.05f) != HENKA_SUCCESS ||
        henka_authoring_mesh_pack_uv_islands(repeat, 0.05f) != HENKA_SUCCESS ||
        !test_uv_face_bounds(mesh, first_face, &first_minimum, &first_maximum) ||
        !test_uv_face_bounds(mesh, second_face, &second_minimum, &second_maximum) ||
        first_minimum.x < 0.049f || first_minimum.y < 0.049f ||
        first_maximum.x > 0.951f || first_maximum.y > 0.951f ||
        second_minimum.x < 0.049f || second_minimum.y < 0.049f ||
        second_maximum.x > 0.951f || second_maximum.y > 0.951f ||
        second_minimum.x - first_maximum.x < 0.099f ||
        fabsf((second_maximum.x - second_minimum.x) /
              (second_maximum.y - second_minimum.y) - 2.0f) > 0.01f)
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        henka_vec2 actual;
        henka_vec2 expected;
        if (henka_authoring_mesh_get_face_corner_uv(
                mesh, first_face, index, &actual) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_corner_uv(
                repeat, first_face, index, &expected) != HENKA_SUCCESS ||
            fabsf(actual.x - expected.x) > 0.0001f ||
            fabsf(actual.y - expected.y) > 0.0001f ||
            henka_authoring_mesh_get_face_corner_uv(
                mesh, second_face, index, &actual) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_corner_uv(
                repeat, second_face, index, &expected) != HENKA_SUCCESS ||
            fabsf(actual.x - expected.x) > 0.0001f ||
            fabsf(actual.y - expected.y) > 0.0001f)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_get_face_corner_uv(
            mesh, first_face, 0U, &before_invalid) != HENKA_SUCCESS ||
        henka_authoring_mesh_pack_uv_islands(mesh, 0.5f) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_get_face_corner_uv(
            mesh, first_face, 0U, &after_invalid) != HENKA_SUCCESS ||
        fabsf(before_invalid.x - after_invalid.x) > 0.0001f ||
        fabsf(before_invalid.y - after_invalid.y) > 0.0001f ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(repeat);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("global UV island packing");
}

static int test_uv_planar_unwrap(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    const char* path = "authoring_uv_planar_unwrap.hams";
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {5.0f, 0.0f, 0.0f},
        {5.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id first_vertices[4] = {1U, 2U, 3U, 4U};
    const henka_authoring_vertex_id second_vertices[4] = {5U, 6U, 7U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* repeat = NULL;
    henka_authoring_mesh* non_planar = NULL;
    henka_authoring_face_id first_face = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id second_face = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id preserved_seam = HENKA_AUTHORING_INVALID_ID;
    henka_vec2 first_minimum;
    henka_vec2 first_maximum;
    henka_vec2 second_minimum;
    henka_vec2 second_maximum;
    henka_vec2 before_invalid;
    henka_vec2 after_invalid;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){7.0f, -3.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, first_vertices, 4U, 0U, true, &first_face) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, second_vertices, 4U, 0U, true, &second_face) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_get_face(mesh, first_face) == NULL ||
        (preserved_seam = henka_authoring_mesh_get_face(mesh, first_face)->edges[0U]) ==
            HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_set_edge_seam(mesh, preserved_seam, true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_clone(mesh, &repeat) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_unwrap_planar_faces(mesh, 0.05f) != HENKA_SUCCESS ||
        henka_authoring_mesh_unwrap_planar_faces(repeat, 0.05f) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (
        !test_uv_face_bounds(mesh, first_face, &first_minimum, &first_maximum) ||
        !test_uv_face_bounds(mesh, second_face, &second_minimum, &second_maximum) ||
        first_minimum.x < 0.049f || first_minimum.y < 0.049f ||
        first_maximum.x > 0.951f || first_maximum.y > 0.951f ||
        second_minimum.x < 0.049f || second_minimum.y < 0.049f ||
        second_maximum.x > 0.951f || second_maximum.y > 0.951f ||
        second_minimum.x - first_maximum.x < 0.099f ||
        fabsf((second_maximum.x - second_minimum.x) /
              (second_maximum.y - second_minimum.y) - 2.0f) > 0.01f)
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        henka_vec2 actual;
        henka_vec2 expected;
        if (henka_authoring_mesh_get_face_corner_uv(
                mesh, first_face, index, &actual) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_corner_uv(
                repeat, first_face, index, &expected) != HENKA_SUCCESS ||
            fabsf(actual.x - expected.x) > 0.0001f ||
            fabsf(actual.y - expected.y) > 0.0001f ||
            henka_authoring_mesh_get_face_corner_uv(
                mesh, second_face, index, &actual) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_corner_uv(
                repeat, second_face, index, &expected) != HENKA_SUCCESS ||
            fabsf(actual.x - expected.x) > 0.0001f ||
            fabsf(actual.y - expected.y) > 0.0001f)
        {
            goto cleanup;
        }
    }
    if (!henka_authoring_mesh_edge_is_seam(mesh, preserved_seam) ||
        !henka_authoring_mesh_edge_is_seam(repeat, preserved_seam) ||
        henka_authoring_mesh_save_file(mesh, path) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(
            mesh, first_face, 0U, (henka_vec2){9.0f, 9.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_load_file(mesh, path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        henka_vec2 restored;
        henka_vec2 expected;
        if (henka_authoring_mesh_get_face_corner_uv(mesh, first_face, 0U, &restored) !=
                HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_corner_uv(repeat, first_face, 0U, &expected) !=
                HENKA_SUCCESS ||
            fabsf(restored.x - expected.x) > 0.0001f ||
            fabsf(restored.y - expected.y) > 0.0001f ||
            !henka_authoring_mesh_edge_is_seam(mesh, preserved_seam) ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_clone(mesh, &non_planar) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_set_vertex_position(
            non_planar, 3U, (henka_vec3){1.0f, 1.0f, 0.25f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_corner_uv(
            non_planar, first_face, 0U, &before_invalid) != HENKA_SUCCESS ||
        henka_authoring_mesh_unwrap_planar_faces(
            non_planar, 0.05f) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_get_face_corner_uv(
            non_planar, first_face, 0U, &after_invalid) != HENKA_SUCCESS ||
        fabsf(before_invalid.x - after_invalid.x) > 0.0001f ||
        fabsf(before_invalid.y - after_invalid.y) > 0.0001f ||
        !henka_authoring_mesh_validate(non_planar))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    remove(path);
    henka_authoring_mesh_destroy(non_planar);
    henka_authoring_mesh_destroy(repeat);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("planar UV unwrap");
}

static int test_uv_cylindrical_unwrap(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 8U};
    const henka_vec3 positions[8] = {
        {1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f},
        {-1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, -1.0f},
        {1.0f, 2.0f, 0.0f},
        {0.0f, 2.0f, 1.0f},
        {-1.0f, 2.0f, 0.0f},
        {0.0f, 2.0f, -1.0f}};
    const henka_authoring_vertex_id faces[4][4] = {
        {1U, 2U, 6U, 5U},
        {2U, 3U, 7U, 6U},
        {3U, 4U, 8U, 7U},
        {4U, 1U, 5U, 8U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* repeat = NULL;
    henka_authoring_mesh* flat = NULL;
    henka_authoring_face_id face_ids[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec2 before_invalid;
    henka_vec2 after_invalid;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){4.0f, -2.0f}, 0U,
                &vertex_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 0U, true, &face_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_clone(mesh, &repeat) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_unwrap_cylindrical_faces(
            mesh, HENKA_AUTHORING_UV_PROJECT_Y, 0.1f) != HENKA_SUCCESS ||
        henka_authoring_mesh_unwrap_cylindrical_faces(
            repeat, HENKA_AUTHORING_UV_PROJECT_Y, 0.1f) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh) ||
        !henka_authoring_mesh_validate(repeat))
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        size_t corner;
        for (corner = 0U; corner < 4U; ++corner)
        {
            henka_vec2 actual;
            henka_vec2 expected;
            if (henka_authoring_mesh_get_face_corner_uv(
                    mesh, face_ids[index], corner, &actual) != HENKA_SUCCESS ||
                henka_authoring_mesh_get_face_corner_uv(
                    repeat, face_ids[index], corner, &expected) != HENKA_SUCCESS ||
                actual.x < 0.099f || actual.x > 0.901f ||
                actual.y < 0.099f || actual.y > 0.901f ||
                fabsf(actual.x - expected.x) > 0.0001f ||
                fabsf(actual.y - expected.y) > 0.0001f)
            {
                goto cleanup;
            }
        }
    }
    if (henka_authoring_mesh_get_face(mesh, face_ids[2]) == NULL ||
        !henka_authoring_mesh_edge_is_seam(
            mesh, henka_authoring_mesh_get_face(mesh, face_ids[2])->edges[0U]))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_create(&desc, &flat) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            flat, (henka_vec3){-1.0f, 0.0f, -1.0f},
            (henka_vec2){3.0f, 3.0f}, 0U, &vertex_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            flat, (henka_vec3){1.0f, 0.0f, -1.0f},
            (henka_vec2){3.0f, 3.0f}, 0U, &vertex_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            flat, (henka_vec3){1.0f, 0.0f, 1.0f},
            (henka_vec2){3.0f, 3.0f}, 0U, &vertex_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            flat, (henka_vec3){-1.0f, 0.0f, 1.0f},
            (henka_vec2){3.0f, 3.0f}, 0U, &vertex_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            flat, (henka_authoring_vertex_id[]){1U, 2U, 3U, 4U}, 4U, 0U, true,
            &(henka_authoring_face_id){0U}) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_corner_uv(flat, 1U, 0U, &before_invalid) !=
            HENKA_SUCCESS ||
        henka_authoring_mesh_unwrap_cylindrical_faces(
            flat, HENKA_AUTHORING_UV_PROJECT_Y, 0.1f) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_get_face_corner_uv(flat, 1U, 0U, &after_invalid) !=
            HENKA_SUCCESS ||
        fabsf(before_invalid.x - after_invalid.x) > 0.0001f ||
        fabsf(before_invalid.y - after_invalid.y) > 0.0001f ||
        !henka_authoring_mesh_validate(flat))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(flat);
    henka_authoring_mesh_destroy(repeat);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("cylindrical UV unwrap");
}

static int test_uv_spherical_unwrap(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 128U, 16U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* repeat = NULL;
    henka_authoring_mesh* flat = NULL;
    henka_authoring_mesh_counts counts;
    henka_vec2 before_invalid;
    henka_vec2 after_invalid;
    size_t edge_slot;
    size_t face_slot;
    size_t corner;
    size_t seam_count = 0U;
    int result = 0;

    if (henka_authoring_mesh_create_uv_sphere(&desc, 1.0f, 8U, 4U, &mesh) !=
            HENKA_SUCCESS ||
        henka_authoring_mesh_clone(mesh, &repeat) != HENKA_SUCCESS ||
        henka_authoring_mesh_unwrap_spherical_faces(
            mesh, HENKA_AUTHORING_UV_PROJECT_Y, 0.05f) != HENKA_SUCCESS ||
        henka_authoring_mesh_unwrap_spherical_faces(
            repeat, HENKA_AUTHORING_UV_PROJECT_Y, 0.05f) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh) ||
        !henka_authoring_mesh_validate(repeat))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 26U || counts.faces != 32U ||
        henka_authoring_mesh_get_counts(repeat).vertices != counts.vertices ||
        henka_authoring_mesh_get_counts(repeat).faces != counts.faces)
    {
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) !=
                HENKA_SUCCESS ||
            face_id == HENKA_AUTHORING_INVALID_ID)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL)
        {
            goto cleanup;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            henka_vec2 actual;
            henka_vec2 expected;
            if (henka_authoring_mesh_get_face_corner_uv(
                    mesh, face_id, corner, &actual) != HENKA_SUCCESS ||
                henka_authoring_mesh_get_face_corner_uv(
                    repeat, face_id, corner, &expected) != HENKA_SUCCESS ||
                actual.x < 0.049f || actual.x > 0.951f ||
                actual.y < 0.049f || actual.y > 0.951f ||
                fabsf(actual.x - expected.x) > 0.0001f ||
                fabsf(actual.y - expected.y) > 0.0001f)
            {
                goto cleanup;
            }
        }
    }
    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        henka_authoring_edge_id edge_id;
        if (henka_authoring_mesh_get_edge_id_at(mesh, edge_slot, &edge_id) ==
                HENKA_SUCCESS &&
            edge_id != HENKA_AUTHORING_INVALID_ID &&
            henka_authoring_mesh_edge_is_seam(mesh, edge_id))
        {
            ++seam_count;
        }
    }
    if (seam_count == 0U)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_create(&desc, &flat) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            flat, (henka_vec3){-1.0f, 0.0f, -1.0f}, (henka_vec2){3.0f, 3.0f},
            0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            flat, (henka_vec3){1.0f, 0.0f, -1.0f}, (henka_vec2){3.0f, 3.0f},
            0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            flat, (henka_vec3){1.0f, 0.0f, 1.0f}, (henka_vec2){3.0f, 3.0f},
            0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            flat, (henka_vec3){-1.0f, 0.0f, 1.0f}, (henka_vec2){3.0f, 3.0f},
            0U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            flat, (henka_authoring_vertex_id[]){1U, 2U, 3U, 4U}, 4U, 0U, true,
            &(henka_authoring_face_id){0U}) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_corner_uv(flat, 1U, 0U, &before_invalid) !=
            HENKA_SUCCESS ||
        henka_authoring_mesh_unwrap_spherical_faces(
            flat, HENKA_AUTHORING_UV_PROJECT_Y, 0.1f) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_get_face_corner_uv(flat, 1U, 0U, &after_invalid) !=
            HENKA_SUCCESS ||
        fabsf(before_invalid.x - after_invalid.x) > 0.0001f ||
        fabsf(before_invalid.y - after_invalid.y) > 0.0001f ||
        !henka_authoring_mesh_validate(flat))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(flat);
    henka_authoring_mesh_destroy(repeat);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("spherical UV unwrap");
}

static int test_modeling_material_region_and_uv_continuity(void)
{
    const char* path = "authoring_material_regions.hams";
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    const henka_vec3 positions[4] =
    {
        {0.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}
    };
    const henka_vec2 vertex_uvs[4] =
    {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}
    };
    const henka_authoring_vertex_id face_vertices[4] = {1U, 2U, 3U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertex_ids[4];
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_render_vertex render_vertices[24];
    uint32_t render_indices[36];
    henka_authoring_render_data render =
        {render_vertices, 24U, 0U, render_indices, 36U, 0U, NULL, 0U, 0U};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], vertex_uvs[index], 7U, &vertex_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(mesh, face_vertices, 4U, 11U, true, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_material_region(mesh, face_id, 13U) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(mesh, face_id, 0U, (henka_vec2){0.2f, 0.3f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(mesh, face_id, 1U, (henka_vec2){1.2f, 0.3f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(mesh, face_id, 2U, (henka_vec2){1.2f, 1.3f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(mesh, face_id, 3U, (henka_vec2){0.2f, 1.3f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_extrude_face(mesh, face_id, 0.25f, &new_face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_get_counts(mesh).faces != 6U ||
        henka_authoring_mesh_get_face(mesh, new_face_id) == NULL ||
        henka_authoring_mesh_get_face(mesh, new_face_id)->material_region != 13U)
    {
        goto cleanup;
    }
    for (index = 1U; index <= henka_authoring_mesh_get_counts(mesh).faces + 2U; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, (henka_authoring_face_id)index);
        if (face != NULL && face->material_region != 13U)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_evaluate(mesh, &render) != HENKA_SUCCESS ||
        render.vertex_count != 24U || render.index_count != 36U)
    {
        goto cleanup;
    }
    for (index = 0U; index < render.vertex_count; ++index)
    {
        if (render.vertices[index].material_region != 13U)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_save_file(mesh, path) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(mesh, new_face_id, 0U, (henka_vec2){9.0f, 9.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_load_file(mesh, path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        henka_vec2 restored_uv;
        const henka_authoring_face* restored_face = henka_authoring_mesh_get_face(mesh, new_face_id);
        if (restored_face == NULL || restored_face->material_region != 13U ||
            henka_authoring_mesh_get_face_corner_uv(mesh, new_face_id, 0U, &restored_uv) != HENKA_SUCCESS ||
            fabsf(restored_uv.x - 0.2f) > 0.0001f || fabsf(restored_uv.y - 0.3f) > 0.0001f)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    remove(path);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("modeling material-region/UV continuity");
}

static int test_bounded_primitive_constructors(void)
{
    const henka_authoring_mesh_desc desc = {128U, 256U, 128U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh_counts counts;
    henka_vec3 center;
    henka_vec3 extents;
    size_t slot;
    int result = 0;

    if (henka_authoring_mesh_create_cylinder(&desc, 1.0f, 2.0f, 8U, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 16U || counts.faces != 10U ||
        henka_authoring_mesh_get_bounds(mesh, &center, &extents) != HENKA_SUCCESS ||
        fabsf(center.x) > 0.0001f || fabsf(center.y) > 0.0001f || fabsf(center.z) > 0.0001f ||
        fabsf(extents.x - 1.0f) > 0.0001f || fabsf(extents.y - 1.0f) > 0.0001f ||
        fabsf(extents.z - 1.0f) > 0.0001f)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    if (henka_authoring_mesh_create_cone(&desc, 1.0f, 2.0f, 8U, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 9U || counts.faces != 9U)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    if (henka_authoring_mesh_create_uv_sphere(&desc, 1.0f, 8U, 4U, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 26U || counts.faces != 32U ||
        henka_authoring_mesh_get_bounds(mesh, &center, &extents) != HENKA_SUCCESS ||
        fabsf(extents.x - 1.0f) > 0.0001f || fabsf(extents.y - 1.0f) > 0.0001f ||
        fabsf(extents.z - 1.0f) > 0.0001f)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    if (henka_authoring_mesh_create_quad_sphere(&desc, 1.0f, 4U, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 98U || counts.edges != 192U || counts.faces != 96U ||
        counts.vertices + counts.faces != counts.edges + 2U ||
        henka_authoring_mesh_get_bounds(mesh, &center, &extents) != HENKA_SUCCESS ||
        fabsf(center.x) > 0.0001f || fabsf(center.y) > 0.0001f || fabsf(center.z) > 0.0001f ||
        fabsf(extents.x - 1.0f) > 0.0001f || fabsf(extents.y - 1.0f) > 0.0001f ||
        fabsf(extents.z - 1.0f) > 0.0001f)
    {
        goto cleanup;
    }
    for (slot = 0U; slot < desc.max_vertices; ++slot)
    {
        henka_authoring_vertex_id vertex_id;
        const henka_authoring_vertex* vertex;
        if (henka_authoring_mesh_get_vertex_id_at(mesh, slot, &vertex_id) != HENKA_SUCCESS)
        {
            continue;
        }
        vertex = henka_authoring_mesh_get_vertex(mesh, vertex_id);
        if (vertex == NULL || fabsf(henka_vec3_length(vertex->position) - 1.0f) > 0.0001f)
        {
            goto cleanup;
        }
    }
    for (slot = 0U; slot < desc.max_edges; ++slot)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge == NULL || edge->face_count != 2U)
        {
            goto cleanup;
        }
    }
    for (slot = 0U; slot < desc.max_faces; ++slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != 4U || !face->smooth)
        {
            goto cleanup;
        }
        {
            const henka_authoring_vertex* first =
                henka_authoring_mesh_get_vertex(mesh, face->vertices[0]);
            const henka_authoring_vertex* second =
                henka_authoring_mesh_get_vertex(mesh, face->vertices[1]);
            const henka_authoring_vertex* third =
                henka_authoring_mesh_get_vertex(mesh, face->vertices[2]);
            henka_vec3 normal;
            size_t corner;
            if (first == NULL || second == NULL || third == NULL)
            {
                goto cleanup;
            }
            normal = henka_vec3_cross(
                henka_vec3_subtract(second->position, first->position),
                henka_vec3_subtract(third->position, first->position));
            if (henka_vec3_dot(normal, first->position) <= 0.0f)
            {
                goto cleanup;
            }
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                henka_vec2 uv;
                if (henka_authoring_mesh_get_face_corner_uv(
                        mesh, face_id, corner, &uv) != HENKA_SUCCESS ||
                    !isfinite(uv.x) || !isfinite(uv.y) ||
                    uv.x < 0.0f || uv.x > 1.0f ||
                    uv.y < 0.0f || uv.y > 1.0f)
                {
                    goto cleanup;
                }
            }
        }
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    if (henka_authoring_mesh_create_cylinder(&desc, 0.0f, 2.0f, 8U, &mesh) != HENKA_ERROR_INVALID_ARGUMENT ||
        mesh != NULL ||
        henka_authoring_mesh_create_cone(&desc, 1.0f, -2.0f, 8U, &mesh) != HENKA_ERROR_INVALID_ARGUMENT ||
        mesh != NULL ||
        henka_authoring_mesh_create_uv_sphere(&desc, 1.0f, 2U, 4U, &mesh) != HENKA_ERROR_INVALID_ARGUMENT ||
        mesh != NULL ||
        henka_authoring_mesh_create_quad_sphere(&desc, 1.0f, 0U, &mesh) != HENKA_ERROR_INVALID_ARGUMENT ||
        mesh != NULL ||
        henka_authoring_mesh_create_quad_sphere(
            &desc, 1.0f, SIZE_MAX, &mesh) != HENKA_ERROR_LIMIT ||
        mesh != NULL ||
        henka_authoring_mesh_create_quad_sphere(
            &(henka_authoring_mesh_desc){97U, 192U, 96U, 4U},
            1.0f,
            4U,
            &mesh) != HENKA_ERROR_LIMIT ||
        mesh != NULL)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("bounded primitive constructors");
}


static int test_large_segment_primitive_constructors(void)
{
    const henka_authoring_mesh_desc desc = {512U, 1024U, 512U, 64U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh_counts counts;
    int result = 0;

    if (henka_authoring_mesh_create_cylinder(
            &desc, 1.0f, 2.0f, 40U, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 80U || counts.edges != 120U || counts.faces != 42U)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    if (henka_authoring_mesh_create_cone(
            &desc, 1.0f, 2.0f, 40U, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 41U || counts.edges != 80U || counts.faces != 41U)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    if (henka_authoring_mesh_create_uv_sphere(
            &desc, 1.0f, 40U, 6U, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices != 202U || counts.edges != 440U || counts.faces != 240U)
    {
        goto cleanup;
    }

    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("large-segment primitive constructors");
}

static int test_edge_dissolve_operation(void)
{
    const henka_authoring_mesh_desc desc = {128U, 256U, 128U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id selected_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    size_t slot;
    bool dissolved = false;
    int result = 0;

    if (henka_authoring_mesh_create_quad_sphere(&desc, 1.0f, 2U, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (slot = 0U; slot < desc.max_edges; ++slot)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        henka_result dissolve_result;
        if (henka_authoring_mesh_get_edge_id_at(mesh, slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge == NULL || edge->face_count != 2U || edge->hard)
        {
            continue;
        }
        before = henka_authoring_mesh_get_counts(mesh);
        dissolve_result = henka_authoring_mesh_dissolve_edge(mesh, edge_id, &report);
        after = henka_authoring_mesh_get_counts(mesh);
        if (dissolve_result == HENKA_SUCCESS)
        {
            const henka_authoring_face* merged_face =
                henka_authoring_mesh_get_face(mesh, report.primary_face_id);
            if (merged_face == NULL || merged_face->corner_count != 6U ||
                henka_authoring_mesh_get_edge(mesh, edge_id) != NULL ||
                !report.changed || report.removed_edges != 1U ||
                report.removed_faces != 1U || after.vertices != before.vertices ||
                after.edges + 1U != before.edges || after.faces + 1U != before.faces ||
                !henka_authoring_mesh_validate(mesh))
            {
                goto cleanup;
            }
            selected_edge = edge_id;
            dissolved = true;
            break;
        }
        if (dissolve_result != HENKA_ERROR_INVALID_ARGUMENT || report.changed ||
            after.vertices != before.vertices || after.edges != before.edges ||
            after.faces != before.faces || !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    if (!dissolved || selected_edge == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    if (henka_authoring_mesh_create_quad_sphere(&desc, 1.0f, 2U, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (slot = 0U; slot < desc.max_edges; ++slot)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        henka_authoring_mesh_counts before;
        henka_authoring_mesh_counts after;
        if (henka_authoring_mesh_get_edge_id_at(mesh, slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge == NULL || edge->face_count != 2U)
        {
            continue;
        }
        if (henka_authoring_mesh_set_edge_hard(mesh, edge_id, true) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        before = henka_authoring_mesh_get_counts(mesh);
        if (henka_authoring_mesh_dissolve_edge(mesh, edge_id, &report) != HENKA_ERROR_INVALID_ARGUMENT)
        {
            goto cleanup;
        }
        after = henka_authoring_mesh_get_counts(mesh);
        if (report.changed || after.vertices != before.vertices || after.edges != before.edges ||
            after.faces != before.faces || !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        result = 1;
        break;
    }

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional edge dissolve");
}

static int test_disjoint_edge_dissolve_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 24U, 8U, 8U};
    const henka_vec3 positions[12] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f},
        {5.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f}, {7.0f, 0.0f, 0.0f},
        {5.0f, 1.0f, 0.0f}, {6.0f, 1.0f, 0.0f}, {7.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[4][4] = {
        {1U, 2U, 5U, 4U}, {2U, 3U, 6U, 5U},
        {7U, 8U, 11U, 10U}, {8U, 9U, 12U, 11U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* baseline = NULL;
    henka_authoring_vertex_id vertices[12];
    henka_authoring_edge_id edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts unchanged;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 12U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){positions[index].x, positions[index].y},
                3U, &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        henka_authoring_vertex_id face[4];
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        size_t corner;
        for (corner = 0U; corner < 4U; ++corner)
        {
            face[corner] = vertices[face_vertices[index][corner] - 1U];
        }
        if (henka_authoring_mesh_add_face(mesh, face, 4U, 3U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (!henka_authoring_mesh_validate(mesh) ||
        test_find_edge_between_vertices(mesh, vertices[1], vertices[4], &edge_ids[0]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, vertices[7], vertices[10], &edge_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(mesh, &baseline) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_dissolve_edges(
            mesh, edge_ids, 2U, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || before.vertices != after.vertices ||
        before.faces != after.faces + 2U || before.edges != after.edges + 2U ||
        henka_authoring_mesh_get_edge(mesh, edge_ids[0]) != NULL ||
        henka_authoring_mesh_get_edge(mesh, edge_ids[1]) != NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    unchanged = henka_authoring_mesh_get_counts(baseline);
    if (henka_authoring_mesh_dissolve_edges(
            baseline, (const henka_authoring_edge_id[]){edge_ids[0], edge_ids[0]},
            2U, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed ||
        (before = henka_authoring_mesh_get_counts(baseline),
         before.vertices != unchanged.vertices || before.edges != unchanged.edges ||
         before.faces != unchanged.faces) ||
        !henka_authoring_mesh_validate(baseline))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(baseline);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional disjoint edge dissolve batch");
}

static int test_edge_delete_operation(void)
{
    const henka_authoring_mesh_desc desc = {128U, 256U, 128U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t slot;
    int result = 0;

    if (henka_authoring_mesh_create_quad_sphere(&desc, 1.0f, 2U, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (slot = 0U; slot < desc.max_edges; ++slot)
    {
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge != NULL && edge->face_count == 2U)
        {
            break;
        }
        edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (edge_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_delete_edge(mesh, edge_id, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.removed_faces != 2U ||
        henka_authoring_mesh_get_edge(mesh, edge_id) != NULL ||
        after.vertices != before.vertices || after.faces + 2U != before.faces ||
        after.edges >= before.edges || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional edge delete");
}

static int test_face_delete_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* baseline = NULL;
    henka_authoring_face_id face_ids[6] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result operation_result;
    int result = 0;

    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (size_t index = 0; index < 6U; ++index)
    {
        if (henka_authoring_mesh_get_face_id_at(mesh, index, &face_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_clone(mesh, &baseline) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    operation_result = henka_authoring_mesh_delete_faces(mesh, face_ids, 2U, &report);
    if (operation_result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.removed_faces != 2U ||
        before.vertices != after.vertices ||
        before.faces != after.faces + 2U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(baseline);
    operation_result = henka_authoring_mesh_delete_faces(
            baseline, (const henka_authoring_face_id[]){face_ids[0], face_ids[0]},
            2U, &report);
    if (operation_result != HENKA_ERROR_INVALID_ARGUMENT || report.changed ||
        (after = henka_authoring_mesh_get_counts(baseline),
         before.vertices != after.vertices || before.edges != after.edges ||
         before.faces != after.faces) || !henka_authoring_mesh_validate(baseline))
    {
        goto cleanup;
    }
    operation_result = henka_authoring_mesh_delete_faces(baseline, face_ids, 6U, &report);
    if (operation_result != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed || !henka_authoring_mesh_validate(baseline))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(baseline);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional face delete batch");
}

static int test_loose_edge_delete_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {8U, 8U, 1U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[5] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id shared_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 5U,
            &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 5U,
            &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 1.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 5U,
            &vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 1.0f, 0.0f}, (henka_vec2){1.0f, 1.0f}, 5U,
            &vertices[3]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){2.0f, 0.0f}, 5U,
            &vertices[4]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(
            mesh, vertices[0], vertices[1], true, &edge_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(
            mesh, vertices[2], vertices[3], true, &edge_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(
            mesh, vertices[0], vertices[4], true, &shared_edge_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, edge_ids[0], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, edge_ids[1], true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_delete_loose_edges(
            mesh, (henka_authoring_edge_id[]){edge_ids[0], edge_ids[0]}, 2U, &report) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed ||
        (after = henka_authoring_mesh_get_counts(mesh), memcmp(&before, &after, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_delete_loose_edges(
            mesh, (henka_authoring_edge_id[]){edge_ids[0], shared_edge_id}, 2U, &report) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed ||
        (after = henka_authoring_mesh_get_counts(mesh), memcmp(&before, &after, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_delete_loose_edges(
            mesh, edge_ids, 2U, &report) != HENKA_SUCCESS ||
        !report.changed || report.removed_edges != 2U || report.removed_faces != 0U)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices || after.edges + 2U != before.edges ||
        after.faces != before.faces || henka_authoring_mesh_get_edge(mesh, edge_ids[0]) != NULL ||
        henka_authoring_mesh_get_edge(mesh, edge_ids[1]) != NULL ||
        henka_authoring_mesh_get_edge(mesh, shared_edge_id) == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("loose edge delete batch");
}

static int test_delete_many_loose_edges_operation(void)
{
    enum { EDGE_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {128U, 64U, 1U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id endpoints[EDGE_COUNT][2];
    henka_authoring_vertex_id retained_endpoints[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[EDGE_COUNT];
    henka_authoring_edge_id retained_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)EDGE_COUNT; ++index)
    {
        const float x = (float)index * 3.0f;
        if (henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x, 0.0f, 0.0f}, (henka_vec2){x, 0.0f}, 61U,
                &endpoints[index][0]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x + 1.0f, 0.0f, 0.0f}, (henka_vec2){x + 1.0f, 0.0f},
                61U, &endpoints[index][1]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_edge(
                mesh, endpoints[index][0], endpoints[index][1], true,
                &edge_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){200.0f, 0.0f, 0.0f}, (henka_vec2){200.0f, 0.0f}, 62U,
            &retained_endpoints[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){201.0f, 0.0f, 0.0f}, (henka_vec2){201.0f, 0.0f}, 62U,
            &retained_endpoints[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(
            mesh, retained_endpoints[0], retained_endpoints[1], true,
            &retained_edge_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != (size_t)EDGE_COUNT * 2U + 2U ||
        before.edges != (size_t)EDGE_COUNT + 1U || before.faces != 0U ||
        henka_authoring_mesh_delete_loose_edges(
            mesh, edge_ids, (size_t)EDGE_COUNT, &report) != HENKA_SUCCESS ||
        !report.changed || report.removed_edges != (size_t)EDGE_COUNT ||
        report.removed_faces != 0U)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices || after.edges != 1U || after.faces != 0U ||
        henka_authoring_mesh_get_edge(mesh, retained_edge_id) == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)EDGE_COUNT; ++index)
    {
        if (henka_authoring_mesh_get_edge(mesh, edge_ids[index]) != NULL)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("delete many loose edges");
}

static int test_delete_loose_edges_large_batch_scales(void)
{
    enum { EDGE_COUNT = 16384U };
    const henka_authoring_mesh_desc desc = {65536U, 32768U, 1U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id* edge_ids = NULL;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    clock_t start;
    clock_t finish;
    size_t index;
    int result = 0;

    edge_ids = henka_malloc((size_t)EDGE_COUNT * sizeof(*edge_ids));
    if (edge_ids == NULL || henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)EDGE_COUNT; ++index)
    {
        const float x = (float)index * 3.0f;
        henka_authoring_vertex_id first_vertex_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_vertex_id second_vertex_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x, 0.0f, 0.0f}, (henka_vec2){x, 0.0f}, 72U,
                &first_vertex_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x + 1.0f, 0.0f, 0.0f},
                (henka_vec2){x + 1.0f, 0.0f}, 72U, &second_vertex_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_edge(
                mesh, first_vertex_id, second_vertex_id, true, &edge_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    start = clock();
    if (start == (clock_t)-1 || henka_authoring_mesh_delete_loose_edges(
            mesh, edge_ids, (size_t)EDGE_COUNT, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    finish = clock();
    if (finish == (clock_t)-1 || finish < start)
    {
        goto cleanup;
    }
    if (((double)(finish - start) / (double)CLOCKS_PER_SEC) > 8.0)
    {
        (void)fprintf(stderr,
            "large loose-edge delete batch exceeded 8 CPU seconds: %.3f\n",
            (double)(finish - start) / (double)CLOCKS_PER_SEC);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.removed_edges != (size_t)EDGE_COUNT ||
        report.removed_faces != 0U || after.vertices != before.vertices ||
        after.edges + (size_t)EDGE_COUNT != before.edges || after.faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < (size_t)EDGE_COUNT; ++index)
    {
        if (henka_authoring_mesh_get_edge(mesh, edge_ids[index]) != NULL)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    henka_free(edge_ids);
    return result ? 1 : fail("large loose-edge delete batch scaling");
}

static int test_face_edge_delete_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 24U, 8U, 8U};
    const henka_vec3 positions[9] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {3.0f, 1.0f, 0.0f},
        {6.0f, 0.0f, 0.0f}, {7.0f, 0.0f, 0.0f}, {6.0f, 1.0f, 0.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[9] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id shared_face_edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 9U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh,
                positions[index],
                (henka_vec2){positions[index].x, positions[index].y},
                4U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2]},
            3U, 4U, true, &face_id) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, vertices[0], vertices[1], &edge_ids[0]) !=
            HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, vertices[1], vertices[2],
                                        &shared_face_edge_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[3], vertices[4], vertices[5]},
            3U, 4U, true, &face_id) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, vertices[3], vertices[4], &edge_ids[1]) !=
            HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[6], vertices[7], vertices[8]},
            3U, 4U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_delete_face_edges(
            mesh, (henka_authoring_edge_id[]){edge_ids[0], shared_face_edge_ids[0]}, 2U,
            &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed ||
        (after = henka_authoring_mesh_get_counts(mesh), memcmp(&before, &after, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_delete_face_edges(
            mesh, edge_ids, 2U, &report) != HENKA_SUCCESS ||
        !report.changed || report.removed_faces != 2U)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices || after.faces + 2U != before.faces ||
        henka_authoring_mesh_get_edge(mesh, edge_ids[0]) != NULL ||
        henka_authoring_mesh_get_edge(mesh, edge_ids[1]) != NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional face edge delete batch");
}

static int test_face_edge_delete_batch_supports_more_than_32_edges(void)
{
    enum { DELETE_COUNT = 33U, FACE_COUNT = DELETE_COUNT + 1U };
    const henka_authoring_mesh_desc desc = {FACE_COUNT * 3U, FACE_COUNT * 3U, FACE_COUNT, 3U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* baseline_mesh = NULL;
    henka_authoring_vertex_id vertices[FACE_COUNT][3];
    henka_authoring_edge_id edge_ids[DELETE_COUNT];
    henka_authoring_face_id face_ids[FACE_COUNT];
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    henka_result delete_result = HENKA_ERROR_UNKNOWN;
    size_t failure_index;
    bool observed_success = false;
    bool observed_failure = false;
    size_t face_index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (face_index = 0U; face_index < FACE_COUNT; ++face_index)
    {
        const float x = (float)face_index * 3.0f;
        const henka_vec3 positions[3] = {
            {x, 0.0f, 0.0f}, {x + 1.0f, 0.0f, 0.0f}, {x, 1.0f, 0.0f}};
        size_t corner;
        const henka_authoring_face* face;
        for (corner = 0U; corner < 3U; ++corner)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, positions[corner],
                    (henka_vec2){positions[corner].x, positions[corner].y},
                    4U, &vertices[face_index][corner]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (henka_authoring_mesh_add_face(
                mesh, vertices[face_index], 3U, 4U, true,
                &face_ids[face_index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        face = henka_authoring_mesh_get_face(mesh, face_ids[face_index]);
        if (face == NULL || face->corner_count != 3U)
        {
            goto cleanup;
        }
        if (face_index < DELETE_COUNT)
        {
            edge_ids[face_index] = face->edges[0];
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != FACE_COUNT * 3U || before.edges != FACE_COUNT * 3U ||
        before.faces != FACE_COUNT || !henka_authoring_mesh_validate(mesh) ||
        henka_authoring_mesh_clone(mesh, &baseline_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    for (failure_index = 0U; failure_index < 512U; ++failure_index)
    {
        const size_t allocations_before = henka_memory_get_allocation_count();
        report = (henka_authoring_modeling_report){0};
        henka_memory_test_fail_after(failure_index);
        delete_result = henka_authoring_mesh_delete_face_edges(
            mesh, edge_ids, DELETE_COUNT, &report);
        henka_memory_test_disable_failures();
        if (delete_result == HENKA_SUCCESS)
        {
            observed_success = true;
            break;
        }
        after = henka_authoring_mesh_get_counts(mesh);
        if (delete_result != HENKA_ERROR_OUT_OF_MEMORY || report.changed ||
            report.created_vertices != 0U || report.removed_vertices != 0U ||
            report.created_edges != 0U || report.removed_edges != 0U ||
            report.created_faces != 0U || report.removed_faces != 0U ||
            report.primary_vertex_id != HENKA_AUTHORING_INVALID_ID ||
            report.primary_edge_id != HENKA_AUTHORING_INVALID_ID ||
            report.primary_face_id != HENKA_AUTHORING_INVALID_ID ||
            memcmp(&before, &after, sizeof(before)) != 0 ||
            henka_memory_get_allocation_count() != allocations_before ||
            !henka_authoring_mesh_validate(mesh) ||
            !test_authoring_mesh_content_equal(mesh, baseline_mesh))
        {
            (void)fprintf(stderr,
                "33-edge face delete allocation failure %zu returned %d or changed state\n",
                failure_index, (int)delete_result);
            goto cleanup;
        }
        observed_failure = true;
    }
    if (!observed_failure || !observed_success)
    {
        (void)fprintf(stderr,
            "33-edge face delete did not cover allocation failures and success within 512 checkpoints\n");
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.removed_faces != DELETE_COUNT ||
        report.removed_edges != DELETE_COUNT * 3U ||
        after.vertices != before.vertices || after.edges + DELETE_COUNT * 3U != before.edges ||
        after.faces + DELETE_COUNT != before.faces ||
        henka_authoring_mesh_get_face(mesh, face_ids[FACE_COUNT - 1U]) == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (face_index = 0U; face_index < DELETE_COUNT; ++face_index)
    {
        if (henka_authoring_mesh_get_edge(mesh, edge_ids[face_index]) != NULL ||
            henka_authoring_mesh_get_face(mesh, face_ids[face_index]) != NULL)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(baseline_mesh);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("face edge delete batch with 33 disjoint edges");
}

static int test_face_edge_delete_rejects_disjoint_edges_from_same_face(void)
{
    const henka_authoring_mesh_desc desc = {7U, 7U, 2U, 4U};
    const henka_vec3 positions[7] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* baseline_mesh = NULL;
    henka_authoring_vertex_id vertices[7];
    henka_authoring_face_id quad_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id retained_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 7U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){positions[index].x, positions[index].y},
                (uint32_t)(index + 1U), &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, 4U, 5U, true, &quad_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, &vertices[4], 3U, 9U, false, &retained_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* quad = henka_authoring_mesh_get_face(mesh, quad_id);
        if (quad == NULL || quad->corner_count != 4U)
        {
            goto cleanup;
        }
        selected_edges[0] = quad->edges[0];
        selected_edges[1] = quad->edges[2];
    }
    if (henka_authoring_mesh_set_face_corner_uv(
            mesh, quad_id, 1U, (henka_vec2){0.25f, 0.75f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_hard(mesh, selected_edges[0], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, selected_edges[1], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(mesh, &baseline_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_delete_face_edges(
            mesh, selected_edges, 2U, &report) != HENKA_ERROR_INVALID_ARGUMENT)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (report.changed || memcmp(&before, &after, sizeof(before)) != 0 ||
        !test_authoring_mesh_content_equal(mesh, baseline_mesh) ||
        henka_authoring_mesh_get_face(mesh, retained_id) == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(baseline_mesh);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("reject disjoint selected edges sharing a face");
}

static int test_face_edge_delete_batch_scales_with_batch_size(void)
{
    enum {
        LARGE_DELETE_COUNT = 16384U,
        SMALL_DELETE_COUNT = 1024U,
        FACE_COUNT = LARGE_DELETE_COUNT + 1U
    };
    const henka_authoring_mesh_desc desc = {
        FACE_COUNT * 3U, FACE_COUNT * 3U, FACE_COUNT, 3U};
    henka_authoring_mesh* large_mesh = NULL;
    henka_authoring_mesh* small_mesh = NULL;
    henka_authoring_edge_id* edge_ids = NULL;
    henka_authoring_modeling_report large_report = {0};
    henka_authoring_modeling_report small_report = {0};
    henka_authoring_mesh_counts large_after;
    henka_authoring_mesh_counts small_after;
    clock_t small_start;
    clock_t small_finish;
    clock_t large_start;
    clock_t large_finish;
    double small_seconds;
    double large_seconds;
    size_t face_index;
    int result = 0;

    edge_ids = (henka_authoring_edge_id*)henka_malloc(
        (size_t)LARGE_DELETE_COUNT * sizeof(*edge_ids));
    if (edge_ids == NULL || henka_authoring_mesh_create(&desc, &large_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (face_index = 0U; face_index < (size_t)FACE_COUNT; ++face_index)
    {
        const float x = (float)face_index * 3.0f;
        const henka_vec3 positions[3] = {
            {x, 0.0f, 0.0f}, {x + 1.0f, 0.0f, 0.0f}, {x, 1.0f, 0.0f}};
        henka_authoring_vertex_id vertices[3] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
            HENKA_AUTHORING_INVALID_ID};
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        size_t corner;
        for (corner = 0U; corner < 3U; ++corner)
        {
            if (henka_authoring_mesh_add_vertex(
                    large_mesh, positions[corner],
                    (henka_vec2){positions[corner].x, positions[corner].y},
                    4U, &vertices[corner]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (henka_authoring_mesh_add_face(
                large_mesh, vertices, 3U, 4U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        face = henka_authoring_mesh_get_face(large_mesh, face_id);
        if (face == NULL || face->corner_count != 3U)
        {
            goto cleanup;
        }
        if (face_index < (size_t)LARGE_DELETE_COUNT)
        {
            edge_ids[face_index] = face->edges[0];
        }
    }
    if (!henka_authoring_mesh_validate(large_mesh) ||
        henka_authoring_mesh_clone(large_mesh, &small_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    small_start = clock();
    if (small_start == (clock_t)-1 ||
        henka_authoring_mesh_delete_face_edges(
            small_mesh, edge_ids, (size_t)SMALL_DELETE_COUNT, &small_report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    small_finish = clock();
    large_start = clock();
    if (small_finish == (clock_t)-1 || large_start == (clock_t)-1 ||
        henka_authoring_mesh_delete_face_edges(
            large_mesh, edge_ids, (size_t)LARGE_DELETE_COUNT, &large_report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    large_finish = clock();
    if (large_finish == (clock_t)-1 || large_finish < large_start ||
        small_finish < small_start)
    {
        goto cleanup;
    }
    small_seconds = (double)(small_finish - small_start) / (double)CLOCKS_PER_SEC;
    large_seconds = (double)(large_finish - large_start) / (double)CLOCKS_PER_SEC;
    if (large_seconds > (small_seconds * 8.0) + 0.15)
    {
        (void)fprintf(stderr,
            "face-edge delete scaled superlinearly: 1024 edges %.3f CPU s, "
            "16384 edges %.3f CPU s\n",
            small_seconds, large_seconds);
        goto cleanup;
    }
    large_after = henka_authoring_mesh_get_counts(large_mesh);
    small_after = henka_authoring_mesh_get_counts(small_mesh);
    if (!large_report.changed || large_report.removed_faces != (size_t)LARGE_DELETE_COUNT ||
        large_report.removed_edges != (size_t)LARGE_DELETE_COUNT * 3U ||
        large_after.vertices != (size_t)FACE_COUNT * 3U || large_after.edges != 3U ||
        large_after.faces != 1U || !henka_authoring_mesh_validate(large_mesh) ||
        !small_report.changed || small_report.removed_faces != (size_t)SMALL_DELETE_COUNT ||
        small_report.removed_edges != (size_t)SMALL_DELETE_COUNT * 3U ||
        small_after.vertices != (size_t)FACE_COUNT * 3U ||
        small_after.edges != (size_t)(FACE_COUNT - SMALL_DELETE_COUNT) * 3U ||
        small_after.faces != (size_t)(FACE_COUNT - SMALL_DELETE_COUNT) ||
        !henka_authoring_mesh_validate(small_mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(small_mesh);
    henka_authoring_mesh_destroy(large_mesh);
    henka_free(edge_ids);
    return result ? 1 : fail("face-edge delete batch scaling");
}

static int test_vertex_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_vertex* new_vertex;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_vertex(
            mesh, 1U, 0.5f, &new_vertex_id, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    new_vertex = henka_authoring_mesh_get_vertex(mesh, new_vertex_id);
    if (!report.changed || report.created_vertices != 1U || report.created_faces != 2U ||
        new_vertex_id == HENKA_AUTHORING_INVALID_ID || new_vertex == NULL ||
        after.vertices != before.vertices + 1U || after.faces != before.faces + 2U ||
        after.edges <= before.edges || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    {
        henka_authoring_mesh* box = NULL;
        henka_authoring_modeling_report rejected_report = {0};
        henka_authoring_mesh_counts box_before;
        henka_authoring_mesh_counts box_after;
        henka_authoring_vertex_id rejected_vertex_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &box) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        box_before = henka_authoring_mesh_get_counts(box);
        if (henka_authoring_mesh_extrude_vertex(
                box, 1U, 0.5f, &rejected_vertex_id, &rejected_report) == HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(box);
            goto cleanup;
        }
        box_after = henka_authoring_mesh_get_counts(box);
        if (rejected_vertex_id != HENKA_AUTHORING_INVALID_ID || rejected_report.changed ||
            box_after.vertices != box_before.vertices || box_after.edges != box_before.edges ||
            box_after.faces != box_before.faces || !henka_authoring_mesh_validate(box))
        {
            henka_authoring_mesh_destroy(box);
            goto cleanup;
        }
        henka_authoring_mesh_destroy(box);
    }
    {
        const henka_authoring_mesh_desc limited_desc = {5U, 8U, 4U, 3U};
        const henka_vec3 ring_positions[4] = {
            {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
            {-1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
        henka_authoring_mesh* limited = NULL;
        henka_authoring_vertex_id center_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_vertex_id ring_ids[4] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_face_id face_ids[4] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_vertex_id face_vertices[3];
        henka_authoring_vertex_id output_vertex_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_modeling_report limited_report = {0};
        henka_authoring_mesh_counts limited_before;
        henka_authoring_mesh_counts limited_after;
        const henka_authoring_vertex* center;
        size_t index;
        bool intact = true;

        if (henka_authoring_mesh_create(&limited_desc, &limited) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                limited, (henka_vec3){0.0f, 0.0f, 0.0f},
                (henka_vec2){0.5f, 0.5f}, 3U, &center_id) != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(limited);
            goto cleanup;
        }
        for (index = 0U; index < 4U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    limited, ring_positions[index], (henka_vec2){0.0f, 0.0f},
                    3U, &ring_ids[index]) != HENKA_SUCCESS)
            {
                henka_authoring_mesh_destroy(limited);
                goto cleanup;
            }
        }
        for (index = 0U; index < 4U; ++index)
        {
            face_vertices[0] = center_id;
            face_vertices[1] = ring_ids[index];
            face_vertices[2] = ring_ids[(index + 1U) % 4U];
            if (henka_authoring_mesh_add_face(
                    limited, face_vertices, 3U, 3U, true, &face_ids[index]) != HENKA_SUCCESS)
            {
                henka_authoring_mesh_destroy(limited);
                goto cleanup;
            }
        }
        limited_before = henka_authoring_mesh_get_counts(limited);
        if (limited_before.vertices != limited_desc.max_vertices ||
            limited_before.edges != limited_desc.max_edges ||
            limited_before.faces != limited_desc.max_faces ||
            henka_authoring_mesh_extrude_vertex(
                limited, center_id, 0.5f, &output_vertex_id, &limited_report) !=
                HENKA_ERROR_LIMIT)
        {
            henka_authoring_mesh_destroy(limited);
            goto cleanup;
        }
        limited_after = henka_authoring_mesh_get_counts(limited);
        center = henka_authoring_mesh_get_vertex(limited, center_id);
        intact = output_vertex_id == HENKA_AUTHORING_INVALID_ID &&
            !limited_report.changed &&
            memcmp(&limited_before, &limited_after, sizeof(limited_before)) == 0 &&
            center != NULL && center->position.x == 0.0f && center->position.y == 0.0f &&
            center->position.z == 0.0f && center->uv.x == 0.5f && center->uv.y == 0.5f &&
            center->material_region == 3U &&
            henka_authoring_mesh_get_vertex_edge_count(limited, center_id) == 4U &&
            henka_authoring_mesh_validate(limited);
        for (index = 0U; intact && index < 4U; ++index)
        {
            const henka_authoring_face* face =
                henka_authoring_mesh_get_face(limited, face_ids[index]);
            intact = face != NULL && face->corner_count == 3U &&
                face->material_region == 3U && face->smooth &&
                face->vertices[0] == center_id &&
                face->vertices[1] == ring_ids[index] &&
                face->vertices[2] == ring_ids[(index + 1U) % 4U];
        }
        henka_authoring_mesh_destroy(limited);
        if (!intact) goto cleanup;
    }
    {
        henka_authoring_mesh* closed_fan = NULL;
        henka_authoring_vertex_id center_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_vertex_id ring_ids[4] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_vertex_id face_vertices[3];
        henka_authoring_face_id face_ids[4] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_vertex_id closed_new_vertex_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_modeling_report closed_report = {0};
        henka_authoring_modeling_report boundary_report = {0};
        henka_authoring_mesh_counts closed_before;
        henka_authoring_mesh_counts closed_after;
        const henka_vec3 ring_positions[4] = {
            {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
            {-1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
        size_t index;
        if (henka_authoring_mesh_create(&desc, &closed_fan) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                closed_fan, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.5f, 0.5f},
                3U, &center_id) != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(closed_fan);
            goto cleanup;
        }
        for (index = 0U; index < 4U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    closed_fan, ring_positions[index], (henka_vec2){0.0f, 0.0f},
                    3U, &ring_ids[index]) != HENKA_SUCCESS)
            {
                henka_authoring_mesh_destroy(closed_fan);
                goto cleanup;
            }
        }
        for (index = 0U; index < 4U; ++index)
        {
            face_vertices[0] = center_id;
            face_vertices[1] = ring_ids[index];
            face_vertices[2] = ring_ids[(index + 1U) % 4U];
            if (henka_authoring_mesh_add_face(
                    closed_fan, face_vertices, 3U,
                    index % 2U == 0U ? 3U : 4U,
                    index % 2U == 0U,
                    &face_ids[index]) != HENKA_SUCCESS)
            {
                henka_authoring_mesh_destroy(closed_fan);
                goto cleanup;
            }
        }
        closed_before = henka_authoring_mesh_get_counts(closed_fan);
        if (henka_authoring_mesh_extrude_boundary_vertices(
                closed_fan, &center_id, 1U, 0.5f, &boundary_report) !=
                HENKA_ERROR_INVALID_ARGUMENT ||
            boundary_report.changed ||
            henka_authoring_mesh_get_counts(closed_fan).vertices != closed_before.vertices ||
            henka_authoring_mesh_get_counts(closed_fan).edges != closed_before.edges ||
            henka_authoring_mesh_get_counts(closed_fan).faces != closed_before.faces ||
            !henka_authoring_mesh_validate(closed_fan))
        {
            henka_authoring_mesh_destroy(closed_fan);
            goto cleanup;
        }
        {
            bool saw_allocation_failure = false;
            bool saw_success_after_failure_window = false;
            size_t failure_index;
            for (failure_index = 0U; failure_index < 128U; ++failure_index)
            {
                henka_authoring_mesh* attempt = NULL;
                henka_authoring_vertex_id attempted_vertex_id = HENKA_AUTHORING_INVALID_ID;
                henka_authoring_modeling_report attempted_report = {0};
                henka_authoring_mesh_counts attempt_before;
                henka_authoring_mesh_counts attempt_after;
                henka_result operation_result;
                size_t face_index;
                bool unchanged = true;

                if (henka_authoring_mesh_clone(closed_fan, &attempt) != HENKA_SUCCESS)
                {
                    henka_authoring_mesh_destroy(attempt);
                    henka_authoring_mesh_destroy(closed_fan);
                    goto cleanup;
                }
                attempt_before = henka_authoring_mesh_get_counts(attempt);
                henka_memory_test_fail_after(failure_index);
                operation_result = henka_authoring_mesh_extrude_vertex(
                    attempt, center_id, 0.5f, &attempted_vertex_id, &attempted_report);
                henka_memory_test_disable_failures();
                attempt_after = henka_authoring_mesh_get_counts(attempt);
                if (operation_result == HENKA_ERROR_OUT_OF_MEMORY)
                {
                    const henka_authoring_vertex* source_center =
                        henka_authoring_mesh_get_vertex(closed_fan, center_id);
                    const henka_authoring_vertex* after_center =
                        henka_authoring_mesh_get_vertex(attempt, center_id);
                    saw_allocation_failure = true;
                    unchanged = attempted_vertex_id == HENKA_AUTHORING_INVALID_ID &&
                        !attempted_report.changed &&
                        memcmp(&attempt_before, &attempt_after, sizeof(attempt_before)) == 0 &&
                        source_center != NULL && after_center != NULL &&
                        source_center->position.x == after_center->position.x &&
                        source_center->position.y == after_center->position.y &&
                        source_center->position.z == after_center->position.z &&
                        source_center->uv.x == after_center->uv.x &&
                        source_center->uv.y == after_center->uv.y &&
                        source_center->material_region == after_center->material_region &&
                        henka_authoring_mesh_get_vertex_edge_count(attempt, center_id) == 4U &&
                        henka_authoring_mesh_validate(attempt);
                    for (face_index = 0U; unchanged && face_index < 4U; ++face_index)
                    {
                        const henka_authoring_face* source_face =
                            henka_authoring_mesh_get_face(closed_fan, face_ids[face_index]);
                        const henka_authoring_face* after_face =
                            henka_authoring_mesh_get_face(attempt, face_ids[face_index]);
                        size_t corner_index;
                        if (source_face == NULL || after_face == NULL ||
                            source_face->corner_count != after_face->corner_count ||
                            source_face->material_region != after_face->material_region ||
                            source_face->smooth != after_face->smooth)
                        {
                            unchanged = false;
                            break;
                        }
                        for (corner_index = 0U; corner_index < source_face->corner_count;
                             ++corner_index)
                        {
                            if (source_face->vertices[corner_index] !=
                                    after_face->vertices[corner_index] ||
                                source_face->edges[corner_index] !=
                                    after_face->edges[corner_index] ||
                                source_face->uvs[corner_index].x !=
                                    after_face->uvs[corner_index].x ||
                                source_face->uvs[corner_index].y !=
                                    after_face->uvs[corner_index].y)
                            {
                                unchanged = false;
                                break;
                            }
                        }
                    }
                    henka_authoring_mesh_destroy(attempt);
                    if (!unchanged)
                    {
                        henka_authoring_mesh_destroy(closed_fan);
                        goto cleanup;
                    }
                }
                else if (operation_result == HENKA_SUCCESS)
                {
                    saw_success_after_failure_window = true;
                    henka_authoring_mesh_destroy(attempt);
                    break;
                }
                else
                {
                    henka_authoring_mesh_destroy(attempt);
                    henka_authoring_mesh_destroy(closed_fan);
                    goto cleanup;
                }
            }
            if (!saw_allocation_failure || !saw_success_after_failure_window)
            {
                henka_authoring_mesh_destroy(closed_fan);
                goto cleanup;
            }
        }
        {
            const henka_result closed_result = henka_authoring_mesh_extrude_vertex(
                closed_fan, center_id, 0.5f, &closed_new_vertex_id, &closed_report);
            closed_after = henka_authoring_mesh_get_counts(closed_fan);
            if (closed_result != HENKA_SUCCESS)
            {
                henka_authoring_mesh_destroy(closed_fan);
                goto cleanup;
            }
        }
        {
            const henka_authoring_vertex* closed_new_vertex =
                henka_authoring_mesh_get_vertex(closed_fan, closed_new_vertex_id);
            size_t face_slot;
            size_t active_face_count = 0U;
            size_t material_three_faces = 0U;
            size_t material_four_faces = 0U;
            size_t smooth_faces = 0U;
            size_t flat_faces = 0U;
            if (closed_new_vertex == NULL ||
                fabsf(closed_new_vertex->position.z - 0.5f) > 0.0001f ||
                closed_new_vertex->material_region != 3U ||
                fabsf(closed_new_vertex->uv.x - 0.5f) > 0.0001f ||
                fabsf(closed_new_vertex->uv.y - 0.5f) > 0.0001f)
            {
                henka_authoring_mesh_destroy(closed_fan);
                goto cleanup;
            }
            for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
            {
                henka_authoring_face_id active_face_id;
                const henka_authoring_face* active_face;
                size_t corner_index;
                if (henka_authoring_mesh_get_face_id_at(
                        closed_fan, face_slot, &active_face_id) != HENKA_SUCCESS)
                {
                    continue;
                }
                active_face = henka_authoring_mesh_get_face(closed_fan, active_face_id);
                if (active_face == NULL ||
                    (active_face->material_region != 3U && active_face->material_region != 4U))
                {
                    henka_authoring_mesh_destroy(closed_fan);
                    goto cleanup;
                }
                for (corner_index = 0U; corner_index < active_face->corner_count; ++corner_index)
                {
                    const henka_authoring_vertex* corner_vertex =
                        henka_authoring_mesh_get_vertex(closed_fan, active_face->vertices[corner_index]);
                    if (corner_vertex == NULL ||
                        fabsf(active_face->uvs[corner_index].x - corner_vertex->uv.x) > 0.0001f ||
                        fabsf(active_face->uvs[corner_index].y - corner_vertex->uv.y) > 0.0001f)
                    {
                        henka_authoring_mesh_destroy(closed_fan);
                        goto cleanup;
                    }
                }
                if (active_face->material_region == 3U) ++material_three_faces;
                if (active_face->material_region == 4U) ++material_four_faces;
                if (active_face->smooth) ++smooth_faces;
                else ++flat_faces;
                ++active_face_count;
            }
            if (active_face_count != 4U || material_three_faces != 2U ||
                material_four_faces != 2U || smooth_faces != 2U || flat_faces != 2U)
            {
                henka_authoring_mesh_destroy(closed_fan);
                goto cleanup;
            }
        }
        if (closed_new_vertex_id == HENKA_AUTHORING_INVALID_ID || !closed_report.changed ||
            closed_report.created_vertices != 1U || closed_report.created_faces != 0U ||
            closed_report.removed_faces != 0U ||
            closed_after.vertices != closed_before.vertices + 1U ||
            closed_after.edges != closed_before.edges ||
            closed_after.faces != closed_before.faces ||
            henka_authoring_mesh_get_vertex_edge_count(closed_fan, center_id) != 0U ||
            henka_authoring_mesh_get_vertex_edge_count(closed_fan, closed_new_vertex_id) != 4U ||
            !henka_authoring_mesh_validate(closed_fan))
        {
            henka_authoring_mesh_destroy(closed_fan);
            goto cleanup;
        }
        henka_authoring_mesh_destroy(closed_fan);
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional vertex extrude");
}

static int test_loose_vertex_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {8U, 8U, 4U, 4U};
    const henka_vec3 direction = {0.0f, 2.0f, 0.0f};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id source_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_vertex* source_vertex;
    const henka_authoring_vertex* new_vertex;
    const henka_authoring_edge* new_edge;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 2.0f, 3.0f}, (henka_vec2){0.25f, 0.75f}, 4U,
            &source_vertex_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_loose_vertex(
            mesh, source_vertex_id, direction, 0.5f,
            &new_vertex_id, &new_edge_id, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    source_vertex = henka_authoring_mesh_get_vertex(mesh, source_vertex_id);
    new_vertex = henka_authoring_mesh_get_vertex(mesh, new_vertex_id);
    new_edge = henka_authoring_mesh_get_edge(mesh, new_edge_id);
    if (!report.changed || report.created_vertices != 1U ||
        report.created_edges != 1U || report.created_faces != 0U ||
        source_vertex == NULL || new_vertex == NULL || new_edge == NULL ||
        source_vertex_id == new_vertex_id || new_vertex_id == HENKA_AUTHORING_INVALID_ID ||
        new_edge_id == HENKA_AUTHORING_INVALID_ID ||
        after.vertices != before.vertices + 1U || after.edges != before.edges + 1U ||
        after.faces != before.faces ||
        new_vertex->position.x != 1.0f || new_vertex->position.y != 2.5f ||
        new_vertex->position.z != 3.0f || new_vertex->uv.x != 0.25f ||
        new_vertex->uv.y != 0.75f || new_vertex->material_region != 4U ||
        new_edge->face_count != 0U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    {
        henka_authoring_mesh* rejected_mesh = NULL;
        henka_authoring_vertex_id rejected_source_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_vertex_id rejected_vertex_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_edge_id rejected_edge_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_modeling_report rejected_report = {0};
        henka_authoring_mesh_counts rejected_before;
        henka_authoring_mesh_counts rejected_after;
        if (henka_authoring_mesh_create(&desc, &rejected_mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                rejected_mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f},
                0U, &rejected_source_id) != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(rejected_mesh);
            goto cleanup;
        }
        rejected_before = henka_authoring_mesh_get_counts(rejected_mesh);
        if (henka_authoring_mesh_extrude_loose_vertex(
                rejected_mesh, rejected_source_id, (henka_vec3){0.0f, 0.0f, 0.0f},
                0.5f, &rejected_vertex_id, &rejected_edge_id, &rejected_report) == HENKA_SUCCESS ||
            rejected_vertex_id != HENKA_AUTHORING_INVALID_ID ||
            rejected_edge_id != HENKA_AUTHORING_INVALID_ID || rejected_report.changed ||
            (rejected_after = henka_authoring_mesh_get_counts(rejected_mesh)).vertices != rejected_before.vertices ||
            rejected_after.edges != rejected_before.edges || rejected_after.faces != rejected_before.faces ||
            !henka_authoring_mesh_validate(rejected_mesh))
        {
            henka_authoring_mesh_destroy(rejected_mesh);
            goto cleanup;
        }
        henka_authoring_mesh_destroy(rejected_mesh);
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional loose vertex extrude");
}

static int test_loose_vertex_batch_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 16U, 4U, 4U};
    const henka_vec3 direction = {0.0f, 0.0f, 2.0f};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id duplicate_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 3U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){(float)index, 0.0f, 0.0f},
                (henka_vec2){(float)index * 0.25f, 0.5f},
                (uint32_t)(index + 1U), &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    duplicate_ids[0] = vertices[0];
    duplicate_ids[1] = vertices[0];
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_loose_vertices(
            mesh, duplicate_ids, 2U, direction, 0.5f, &report) == HENKA_SUCCESS ||
        report.changed ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices ||
        henka_authoring_mesh_get_counts(mesh).edges != before.edges ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_extrude_loose_vertices(
            mesh, vertices, 3U, direction, 0.5f, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_vertices != 3U ||
        report.created_edges != 3U || report.created_faces != 0U ||
        after.vertices != before.vertices + 3U ||
        after.edges != before.edges + 3U || after.faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < 3U; ++index)
    {
        const henka_authoring_vertex* source =
            henka_authoring_mesh_get_vertex(mesh, vertices[index]);
        if (source == NULL || henka_authoring_mesh_get_vertex_edge_count(
                mesh, vertices[index]) != 1U)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional loose vertex batch extrude");
}

static int test_interior_vertex_batch_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 16U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id centers[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id rings[2][4];
    henka_authoring_vertex_id face_vertices[3];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    size_t component;
    size_t index;
    int result = 0;

    memset(rings, 0, sizeof(rings));
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (component = 0U; component < 2U; ++component)
    {
        const float origin_x = component == 0U ? 0.0f : 4.0f;
        const henka_vec3 ring_positions[4] = {
            {origin_x + 1.0f, 0.0f, 0.0f}, {origin_x, 1.0f, 0.0f},
            {origin_x - 1.0f, 0.0f, 0.0f}, {origin_x, -1.0f, 0.0f}};
        if (henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){origin_x, 0.0f, 0.0f},
                (henka_vec2){0.5f, 0.5f}, 7U, &centers[component]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 4U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, ring_positions[index], (henka_vec2){0.0f, 0.0f},
                    7U, &rings[component][index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        for (index = 0U; index < 4U; ++index)
        {
            face_vertices[0] = centers[component];
            face_vertices[1] = rings[component][index];
            face_vertices[2] = rings[component][(index + 1U) % 4U];
            if (henka_authoring_mesh_add_face(
                    mesh, face_vertices, 3U, 7U, true, &face_id) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_interior_vertices(
            mesh, centers, 2U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 2U ||
        before.vertices != 10U || before.faces != 8U ||
        (after = henka_authoring_mesh_get_counts(mesh)).vertices != 12U ||
        after.edges != before.edges || after.faces != before.faces ||
        henka_authoring_mesh_get_vertex_edge_count(mesh, centers[0]) != 0U ||
        henka_authoring_mesh_get_vertex_edge_count(mesh, centers[1]) != 0U ||
        henka_authoring_mesh_get_vertex_edge_count(mesh, 11U) != 4U ||
        henka_authoring_mesh_get_vertex_edge_count(mesh, 12U) != 4U ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 11U)->position.z - 0.5f) > 0.0001f ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 12U)->position.z - 0.5f) > 0.0001f ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_authoring_mesh_desc limited_desc = {11U, 32U, 16U, 16U};
        henka_authoring_modeling_report limited_report = {0};
        henka_authoring_mesh_counts limited_before;
        if (henka_authoring_mesh_create(&limited_desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (component = 0U; component < 2U; ++component)
        {
            const float origin_x = component == 0U ? 0.0f : 4.0f;
            const henka_vec3 ring_positions[4] = {
                {origin_x + 1.0f, 0.0f, 0.0f}, {origin_x, 1.0f, 0.0f},
                {origin_x - 1.0f, 0.0f, 0.0f}, {origin_x, -1.0f, 0.0f}};
            if (henka_authoring_mesh_add_vertex(
                    mesh, (henka_vec3){origin_x, 0.0f, 0.0f},
                    (henka_vec2){0.5f, 0.5f}, 7U, &centers[component]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            for (index = 0U; index < 4U; ++index)
            {
                if (henka_authoring_mesh_add_vertex(
                        mesh, ring_positions[index], (henka_vec2){0.0f, 0.0f},
                        7U, &rings[component][index]) != HENKA_SUCCESS)
                {
                    goto cleanup;
                }
            }
            for (index = 0U; index < 4U; ++index)
            {
                face_vertices[0] = centers[component];
                face_vertices[1] = rings[component][index];
                face_vertices[2] = rings[component][(index + 1U) % 4U];
                if (henka_authoring_mesh_add_face(
                        mesh, face_vertices, 3U, 7U, true, &face_id) != HENKA_SUCCESS)
                {
                    goto cleanup;
                }
            }
        }
        limited_before = henka_authoring_mesh_get_counts(mesh);
        if (henka_authoring_mesh_extrude_interior_vertices(
                mesh, centers, 2U, 0.5f, &limited_report) != HENKA_ERROR_LIMIT ||
            limited_report.changed ||
            henka_authoring_mesh_get_counts(mesh).vertices != limited_before.vertices ||
            henka_authoring_mesh_get_counts(mesh).edges != limited_before.edges ||
            henka_authoring_mesh_get_counts(mesh).faces != limited_before.faces ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional interior vertex batch extrude");
}

static int test_connected_interior_vertex_region_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 32U, 16U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[4][4] = {{0}};
    henka_authoring_vertex_id selected[2] = {HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id face_vertices[4];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    size_t row;
    size_t column;
    size_t slot;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (row = 0U; row < 4U; ++row)
    {
        for (column = 0U; column < 4U; ++column)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, (henka_vec3){(float)column, (float)row, 0.0f},
                    (henka_vec2){(float)column / 3.0f, (float)row / 3.0f},
                    13U, &vertices[row][column]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    for (row = 0U; row < 3U; ++row)
    {
        for (column = 0U; column < 3U; ++column)
        {
            face_vertices[0] = vertices[row][column];
            face_vertices[1] = vertices[row][column + 1U];
            face_vertices[2] = vertices[row + 1U][column + 1U];
            face_vertices[3] = vertices[row + 1U][column];
            if (henka_authoring_mesh_add_face(
                    mesh, face_vertices, 4U, 13U, true, &face_id) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    selected[0] = vertices[1][1];
    selected[1] = vertices[1][2];
    if (!henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_interior_vertices(
            mesh, selected, 2U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 2U ||
        (after = henka_authoring_mesh_get_counts(mesh)).vertices != before.vertices + 2U ||
        after.faces != before.faces || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (slot = 0U; slot < desc.max_faces; ++slot)
    {
        henka_authoring_face_id active_face_id;
        const henka_authoring_face* active_face;
        if (henka_authoring_mesh_get_face_id_at(mesh, slot, &active_face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        active_face = henka_authoring_mesh_get_face(mesh, active_face_id);
        if (active_face == NULL || active_face->material_region != 13U || !active_face->smooth)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional connected interior vertex region extrude");
}

static int test_boundary_vertex_batch_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[8] = {0};
    henka_authoring_vertex_id batch_ids[2];
    henka_authoring_vertex_id overlapping_ids[2];
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f},
        {4.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    henka_authoring_vertex_id first_face_vertices[4] = {0};
    henka_authoring_vertex_id second_face_vertices[4] = {0};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){positions[index].x, positions[index].y},
                index < 4U ? 1U : 2U, &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        first_face_vertices[index] = vertices[index];
        second_face_vertices[index] = vertices[index + 4U];
    }
    if (henka_authoring_mesh_add_face(
            mesh, first_face_vertices, 4U, 1U, false, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, second_face_vertices, 4U, 2U, false, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    before = henka_authoring_mesh_get_counts(mesh);
    overlapping_ids[0] = vertices[0];
    overlapping_ids[1] = vertices[1];
    if (henka_authoring_mesh_extrude_boundary_vertices(
            mesh, overlapping_ids, 2U, 0.5f, &report) == HENKA_SUCCESS ||
        report.changed ||
        henka_authoring_mesh_get_counts(mesh).vertices != before.vertices ||
        henka_authoring_mesh_get_counts(mesh).edges != before.edges ||
        henka_authoring_mesh_get_counts(mesh).faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    batch_ids[0] = vertices[0];
    batch_ids[1] = vertices[4];
    if (henka_authoring_mesh_extrude_boundary_vertices(
            mesh, batch_ids, 2U, 0.5f, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_vertices != 2U || report.created_faces != 4U ||
        after.vertices != before.vertices + 2U || after.faces != before.faces + 4U ||
        after.edges <= before.edges || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional boundary vertex batch extrude");
}

static int test_vertex_extrude_boundary_fan_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 4U};
    const henka_vec3 positions[6] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {-1.0f, 1.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}};
    const henka_vec2 uvs[6] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
        {0.0f, 1.0f}, {-1.0f, 1.0f}, {-1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {1U, 4U, 5U, 6U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[6];
    henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_vertex* new_vertex;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 6U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 0U, &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 2U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices[index], 4U, 0U, true, &(henka_authoring_face_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 6U || before.edges != 7U || before.faces != 2U ||
        henka_authoring_mesh_extrude_vertex(
            mesh, vertices[0], 0.5f, &new_vertex_id, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    new_vertex = henka_authoring_mesh_get_vertex(mesh, new_vertex_id);
    if (!report.changed || report.created_vertices != 1U || report.created_faces != 2U ||
        new_vertex_id == HENKA_AUTHORING_INVALID_ID || new_vertex == NULL ||
        fabsf(new_vertex->position.z - 0.5f) > 0.0001f ||
        after.vertices != before.vertices + 1U || after.faces != before.faces + 2U ||
        after.edges != before.edges + 3U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional vertex boundary fan extrude");
}


static int test_vertex_extrude_supports_configured_large_face(void)
{
    enum { CORNER_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {64U, 128U, 8U, 64U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_vertex* new_vertex;
    const henka_authoring_face* cap_face;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 24U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, CORNER_COUNT, 24U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_vertex(
            mesh, vertices[0], 0.5f, &new_vertex_id, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    new_vertex = henka_authoring_mesh_get_vertex(mesh, new_vertex_id);
    cap_face = henka_authoring_mesh_get_face(mesh, report.primary_face_id);
    if (!report.changed || report.created_vertices != 1U ||
        report.created_faces != 2U ||
        new_vertex == NULL || fabsf(new_vertex->position.z - 0.5f) > 0.0001f ||
        after.vertices != before.vertices + 1U ||
        after.faces != before.faces + 2U ||
        cap_face == NULL || cap_face->corner_count != CORNER_COUNT ||
        cap_face->material_region != 24U || !cap_face->smooth ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("configured large-face vertex extrude");
}

static int test_skewed_loose_edge_extrude_uv(void)
{
    const henka_authoring_mesh_desc desc={16,32,8,4};
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_vertex_id a=0,b=0;
    henka_authoring_edge_id edge=0,new_edge=0;
    henka_authoring_face_id side=0;
    henka_authoring_modeling_report report={0};
    const size_t baseline=henka_memory_get_allocation_count();
    bool ok=false;
    if(henka_authoring_mesh_create(&desc,&mesh)!=HENKA_SUCCESS||
       henka_authoring_mesh_add_vertex(mesh,(henka_vec3){0,0,0},(henka_vec2){.2f,.3f},7,&a)!=HENKA_SUCCESS||
       henka_authoring_mesh_add_vertex(mesh,(henka_vec3){2,0,0},(henka_vec2){1.2f,.3f},7,&b)!=HENKA_SUCCESS||
       henka_authoring_mesh_add_edge(mesh,a,b,false,&edge)!=HENKA_SUCCESS||
       henka_authoring_mesh_extrude_loose_edge(mesh,edge,(henka_vec3){.5f,1,0},sqrtf(1.25f),
           &new_edge,&side,&report)!=HENKA_SUCCESS)goto done;
    const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,side);
    const henka_vec2 expected[]={{.2f,.3f},{1.2f,.3f},{1.45f,.8f},{.45f,.8f}};
    if(!f||f->corner_count!=4U||!report.changed||!henka_authoring_mesh_validate(mesh))goto done;
    for(size_t k=0U;k<4U;++k)
        if(fabsf(f->uvs[k].x-expected[k].x)>1e-5f||fabsf(f->uvs[k].y-expected[k].y)>1e-5f)
            goto done;
    ok=true;
done:
    henka_authoring_mesh_destroy(mesh);
    return ok&&henka_memory_get_allocation_count()==baseline;
}

static int test_loose_edge_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 16U, 8U, 4U};
    const henka_vec3 direction = {0.0f, 2.0f, 0.0f};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id source_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_vertex* first_new_vertex;
    const henka_authoring_vertex* second_new_vertex;
    const henka_authoring_edge* source_edge;
    const henka_authoring_edge* new_edge;
    const henka_authoring_face* new_face;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 5U,
            &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 5U,
            &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(
            mesh, vertices[0], vertices[1], false, &source_edge_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_loose_edge(
            mesh, source_edge_id, direction, 0.5f, &new_edge_id, &new_face_id,
            &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    first_new_vertex = henka_authoring_mesh_get_vertex(mesh, 3U);
    second_new_vertex = henka_authoring_mesh_get_vertex(mesh, 4U);
    source_edge = henka_authoring_mesh_get_edge(mesh, source_edge_id);
    new_edge = henka_authoring_mesh_get_edge(mesh, new_edge_id);
    new_face = henka_authoring_mesh_get_face(mesh, new_face_id);
    if (!report.changed || report.created_vertices != 2U ||
        report.created_edges != 3U || report.created_faces != 1U ||
        new_edge_id == HENKA_AUTHORING_INVALID_ID ||
        new_face_id == HENKA_AUTHORING_INVALID_ID || first_new_vertex == NULL ||
        second_new_vertex == NULL || source_edge == NULL || new_edge == NULL ||
        new_face == NULL || after.vertices != before.vertices + 2U ||
        after.edges != before.edges + 3U || after.faces != before.faces + 1U ||
        first_new_vertex->position.x != 0.0f || first_new_vertex->position.y != 0.5f ||
        first_new_vertex->position.z != 0.0f || second_new_vertex->position.x != 1.0f ||
        second_new_vertex->position.y != 0.5f || second_new_vertex->position.z != 0.0f ||
        first_new_vertex->material_region != 5U || second_new_vertex->material_region != 5U ||
        source_edge->face_count != 1U || new_edge->face_count != 1U ||
        new_face->corner_count != 4U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional loose edge extrude");
}

static int test_loose_edge_extrude_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {12U, 12U, 4U, 16U};
    const henka_vec3 direction = {0.0f, 2.0f, 0.0f};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[6] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_edge* new_edge;
    const henka_authoring_face* new_face;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 6U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){(float)(index % 2U), 0.0f, (float)(index / 2U)},
                (henka_vec2){(float)(index % 2U), (float)(index / 2U)},
                9U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_edge(mesh, vertices[0], vertices[1], true,
                                      &edge_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[2], vertices[3], true,
                                      &edge_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[4], vertices[5], true,
                                      &edge_ids[2]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_loose_edges(
            mesh, (const henka_authoring_edge_id[]){edge_ids[0], edge_ids[0]},
            2U, direction, 0.5f, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_extrude_loose_edges(
            mesh, edge_ids, 3U, direction, 0.5f, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_vertices != 6U ||
        report.created_edges != 9U || report.created_faces != 3U ||
        after.vertices != before.vertices + 6U ||
        after.edges != before.edges + 9U || after.faces != before.faces + 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < 3U; ++index)
    {
        henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_get_edge_id_at(
                mesh, before.edges + index, &new_edge_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_id_at(
                mesh, before.faces + index, &new_face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        new_edge = henka_authoring_mesh_get_edge(mesh, new_edge_id);
        new_face = henka_authoring_mesh_get_face(mesh, new_face_id);
        if (new_edge == NULL || new_face == NULL ||
            new_edge->face_count != 1U || new_face->corner_count != 4U)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional loose edge batch extrude");
}


static int test_loose_edge_extrude_large_mixed_material_batch_scales(void)
{
    enum { EDGE_COUNT = 128U };
    const henka_authoring_mesh_desc desc = {
        EDGE_COUNT * 5U, EDGE_COUNT * 5U, EDGE_COUNT * 2U, 4U};
    const henka_vec3 direction = {0.0f, 1.0f, 0.0f};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id edge_ids[EDGE_COUNT];
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    clock_t start;
    clock_t finish;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < EDGE_COUNT; ++index)
    {
        const float x = (float)index * 3.0f;
        const uint32_t material_region = (uint32_t)(index % 11U);
        henka_authoring_vertex_id vertices[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        if (henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x, 0.0f, 0.0f},
                (henka_vec2){0.0f, 0.0f}, material_region,
                &vertices[0]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh, (henka_vec3){x + 1.0f, 0.0f, 0.0f},
                (henka_vec2){1.0f, 0.0f}, material_region,
                &vertices[1]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_edge(
                mesh, vertices[0], vertices[1], (index % 2U) == 0U,
                &edge_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }

    before = henka_authoring_mesh_get_counts(mesh);
    start = clock();
    if (henka_authoring_mesh_extrude_loose_edges(
            mesh, edge_ids, EDGE_COUNT, direction, 0.5f, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    finish = clock();
    if ((double)(finish - start) / (double)CLOCKS_PER_SEC > 4.0)
    {
        (void)fprintf(stderr,
            "128-edge loose-edge batch extrusion exceeded 4 CPU seconds\n");
        goto cleanup;
    }

    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed ||
        report.created_vertices != EDGE_COUNT * 2U ||
        report.created_edges != EDGE_COUNT * 3U ||
        report.created_faces != EDGE_COUNT ||
        after.vertices != before.vertices + EDGE_COUNT * 2U ||
        after.edges != before.edges + EDGE_COUNT * 3U ||
        after.faces != before.faces + EDGE_COUNT ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("large mixed-material loose-edge extrusion scaling");
}

static int test_loose_edge_extrude_batch_rejection_coverage(void)
{
    const henka_vec3 direction = {0.0f, 1.0f, 0.0f};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report;
    henka_authoring_vertex_id vertices[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id rejected_edge = HENKA_AUTHORING_INVALID_ID;
    int result = 0;

    /* Pairwise-disjointness: two otherwise valid loose edges may not share an
     * endpoint because one source vertex cannot be duplicated safely by the
     * pairwise candidate construction. */
    if (henka_authoring_mesh_create(
            &(henka_authoring_mesh_desc){8U, 8U, 2U, 8U}, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 7U,
            &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 7U,
            &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){2.0f, 0.0f}, 7U,
            &vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[0], vertices[1], true,
                                      &edge_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[1], vertices[2], true,
                                      &edge_ids[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    report.changed = true;
    if (henka_authoring_mesh_extrude_loose_edges(
            mesh, edge_ids, 2U, direction, 0.5f, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed || report.created_vertices != 0U || report.removed_vertices != 0U ||
        report.created_edges != 0U || report.removed_edges != 0U ||
        report.created_faces != 0U || report.removed_faces != 0U ||
        (after = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &after, sizeof(before)) != 0) ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    /* Independent edges may use different material regions, but each source
     * edge still requires matching material regions at its two endpoints. */
    if (henka_authoring_mesh_create(
            &(henka_authoring_mesh_desc){8U, 8U, 2U, 8U}, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 7U,
            &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 7U,
            &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){2.0f, 0.0f}, 9U,
            &vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){3.0f, 0.0f, 0.0f}, (henka_vec2){3.0f, 0.0f}, 10U,
            &vertices[3]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[0], vertices[1], true,
                                      &edge_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[2], vertices[3], true,
                                      &edge_ids[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    report.changed = true;
    if (henka_authoring_mesh_extrude_loose_edges(
            mesh, edge_ids, 2U, direction, 0.5f, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed || report.created_vertices != 0U || report.removed_vertices != 0U ||
        report.created_edges != 0U || report.removed_edges != 0U ||
        report.created_faces != 0U || report.removed_faces != 0U ||
        (after = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &after, sizeof(before)) != 0) ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    /* A face-backed edge is not a standalone wire edge and must fail closed. */
    if (henka_authoring_mesh_create(
            &(henka_authoring_mesh_desc){8U, 8U, 2U, 8U}, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 7U,
            &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 7U,
            &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 1.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 7U,
            &vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[0], vertices[1], true,
                                      &rejected_edge) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, vertices, 3U, 7U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    report.changed = true;
    if (henka_authoring_mesh_extrude_loose_edges(
            mesh, &rejected_edge, 1U, direction, 0.5f, &report) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed || report.created_vertices != 0U || report.removed_vertices != 0U ||
        report.created_edges != 0U || report.removed_edges != 0U ||
        report.created_faces != 0U || report.removed_faces != 0U ||
        (after = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &after, sizeof(before)) != 0) ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    /* Invalid IDs exercise the missing-source path. A same-vertex edge is
     * rejected by the public constructor, so that impossible internal state is
     * covered at the construction boundary rather than fabricated in a test. */
    if (henka_authoring_mesh_create(
            &(henka_authoring_mesh_desc){4U, 4U, 1U, 4U}, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 7U,
            &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[0], vertices[0], true,
                                      &rejected_edge) != HENKA_ERROR_INVALID_ARGUMENT ||
        rejected_edge != HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    report.changed = true;
    rejected_edge = HENKA_AUTHORING_INVALID_ID;
    if (henka_authoring_mesh_extrude_loose_edges(
            mesh, &rejected_edge, 1U, direction, 0.5f, &report) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        report.changed || report.created_vertices != 0U || report.removed_vertices != 0U ||
        report.created_edges != 0U || report.removed_edges != 0U ||
        report.created_faces != 0U || report.removed_faces != 0U ||
        (after = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &after, sizeof(before)) != 0) ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    /* Capacity preflight must reject before cloning or publishing any source
     * mutation. Four new vertices are required for this two-edge batch, while
     * the source already occupies the complete vertex budget. */
    if (henka_authoring_mesh_create(
            &(henka_authoring_mesh_desc){4U, 8U, 2U, 8U}, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 7U,
            &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 7U,
            &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){2.0f, 0.0f}, 7U,
            &vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){3.0f, 0.0f, 0.0f}, (henka_vec2){3.0f, 0.0f}, 7U,
            &vertices[3]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[0], vertices[1], true,
                                      &edge_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, vertices[2], vertices[3], true,
                                      &edge_ids[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    report.changed = true;
    if (henka_authoring_mesh_extrude_loose_edges(
            mesh, edge_ids, 2U, direction, 0.5f, &report) != HENKA_ERROR_LIMIT ||
        report.changed || report.created_vertices != 0U || report.removed_vertices != 0U ||
        report.created_edges != 0U || report.removed_edges != 0U ||
        report.created_faces != 0U || report.removed_faces != 0U ||
        (after = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &after, sizeof(before)) != 0) ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("loose edge batch rejection coverage");
}

static int test_loose_edge_split_operation(void)
{
    const henka_authoring_mesh_desc desc = {8U, 8U, 4U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* limited = NULL;
    henka_authoring_mesh* surface = NULL;
    henka_authoring_vertex_id first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id split_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id first_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id second_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts unchanged;
    const henka_authoring_edge* edge;
    const henka_authoring_vertex* vertex;
    henka_authoring_vertex_id limited_first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id limited_second = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id limited_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id surface_third = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id surface_face = HENKA_AUTHORING_INVALID_ID;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 7U,
            &first) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 7U,
            &second) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(mesh, first, second, true, &source_edge) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, source_edge, true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_split_loose_edge(
            mesh, source_edge, &split_vertex, &first_edge, &second_edge, &report) != HENKA_SUCCESS ||
        report.changed != true || report.created_vertices != 1U || report.created_edges != 1U ||
        report.removed_edges != 0U || report.primary_vertex_id != split_vertex ||
        report.primary_edge_id != first_edge)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    edge = henka_authoring_mesh_get_edge(mesh, source_edge);
    vertex = henka_authoring_mesh_get_vertex(mesh, split_vertex);
    if (before.vertices != 2U || before.edges != 1U || before.faces != 0U ||
        after.vertices != 3U || after.edges != 2U || after.faces != 0U ||
        edge != NULL || vertex == NULL ||
        fabsf(vertex->position.x - 1.0f) > 0.0001f ||
        fabsf(vertex->uv.x - 0.5f) > 0.0001f || vertex->material_region != 7U ||
        first_edge == second_edge ||
        henka_authoring_mesh_get_edge(mesh, first_edge) == NULL ||
        henka_authoring_mesh_get_edge(mesh, second_edge) == NULL ||
        !henka_authoring_mesh_get_edge(mesh, first_edge)->hard ||
        !henka_authoring_mesh_get_edge(mesh, second_edge)->hard ||
        !henka_authoring_mesh_edge_is_seam(mesh, first_edge) ||
        !henka_authoring_mesh_edge_is_seam(mesh, second_edge) ||
        henka_authoring_mesh_get_edge_face_count(mesh, first_edge) != 0U ||
        henka_authoring_mesh_get_edge_face_count(mesh, second_edge) != 0U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    if (henka_authoring_mesh_create(&(henka_authoring_mesh_desc){2U, 2U, 1U, 3U}, &limited) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            limited, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 1U,
            &limited_first) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            limited, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 1U,
            &limited_second) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(limited, limited_first, limited_second, false, &limited_edge) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(limited);
    split_vertex = HENKA_AUTHORING_INVALID_ID;
    first_edge = HENKA_AUTHORING_INVALID_ID;
    second_edge = HENKA_AUTHORING_INVALID_ID;
    if (henka_authoring_mesh_split_loose_edge(
            limited, limited_edge, &split_vertex, &first_edge, &second_edge, NULL) != HENKA_ERROR_LIMIT ||
        split_vertex != HENKA_AUTHORING_INVALID_ID || first_edge != HENKA_AUTHORING_INVALID_ID ||
        second_edge != HENKA_AUTHORING_INVALID_ID ||
        (unchanged = henka_authoring_mesh_get_counts(limited),
         memcmp(&before, &unchanged, sizeof(before)) != 0))
    {
        goto cleanup;
    }

    if (henka_authoring_mesh_create(&desc, &surface) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            surface, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U,
            &first) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            surface, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U,
            &second) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            surface, (henka_vec3){0.0f, 1.0f, 0.0f}, (henka_vec2){0.0f, 1.0f}, 0U,
            &surface_third) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(surface, first, second, false, &source_edge) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            surface, (henka_authoring_vertex_id[]){first, second, surface_third}, 3U, 0U, true,
            &surface_face) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(surface);
    if (henka_authoring_mesh_split_loose_edge(
            surface, source_edge, &split_vertex, &first_edge, &second_edge, NULL) != HENKA_ERROR_INVALID_ARGUMENT ||
        (unchanged = henka_authoring_mesh_get_counts(surface),
         memcmp(&before, &unchanged, sizeof(before)) != 0) ||
        !henka_authoring_mesh_validate(surface))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(surface);
    henka_authoring_mesh_destroy(limited);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("loose edge split operation");
}

static int test_loose_edge_split_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 16U, 4U, 8U};
    const henka_vec3 positions[6] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {0.0f, 2.0f, 0.0f}, {2.0f, 2.0f, 0.0f},
        {0.0f, 4.0f, 0.0f}, {2.0f, 4.0f, 0.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[6];
    henka_authoring_edge_id edge_ids[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id split_vertices[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id first_edges[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id second_edges[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("loose edge split batch setup");
    }
    for (size_t index = 0U; index < 6U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){(float)index, 0.0f}, 7U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (size_t index = 0U; index < 3U; ++index)
    {
        if (henka_authoring_mesh_add_edge(
                mesh, vertices[index * 2U], vertices[index * 2U + 1U], true,
                &edge_ids[index]) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(mesh, edge_ids[index], true) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_split_loose_edges(
            mesh, edge_ids, 3U, split_vertices, first_edges, second_edges, &report) !=
            HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 3U || report.created_edges != 3U)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 3U || after.edges != before.edges + 3U ||
        after.faces != before.faces || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (size_t index = 0U; index < 3U; ++index)
    {
        const henka_authoring_vertex* split =
            henka_authoring_mesh_get_vertex(mesh, split_vertices[index]);
        const henka_authoring_edge* first =
            henka_authoring_mesh_get_edge(mesh, first_edges[index]);
        const henka_authoring_edge* second =
            henka_authoring_mesh_get_edge(mesh, second_edges[index]);
        if (split == NULL || first == NULL || second == NULL ||
            !first->hard || !second->hard ||
            !henka_authoring_mesh_edge_is_seam(mesh, first->id) ||
            !henka_authoring_mesh_edge_is_seam(mesh, second->id) ||
            henka_authoring_mesh_get_edge_face_count(mesh, first->id) != 0U ||
            henka_authoring_mesh_get_edge_face_count(mesh, second->id) != 0U)
        {
            goto cleanup;
        }
    }
    before = after;
    if (henka_authoring_mesh_split_loose_edges(
            mesh, (henka_authoring_edge_id[]){first_edges[0], first_edges[0]}, 2U,
            split_vertices, first_edges, second_edges, NULL) != HENKA_ERROR_INVALID_ARGUMENT ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &rejected, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("loose edge split batch");
}

static int test_boundary_edge_extrude_operation(bool inverted)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* rejected_mesh = NULL;
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_modeling_report rejected_report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_edge* source_edge;
    const henka_authoring_edge* new_edge;
    const henka_authoring_face* new_face;
    const henka_authoring_vertex* new_first;
    const henka_authoring_vertex* new_second;
    size_t face_slot;
    int result = 0;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (inverted && henka_authoring_mesh_flip_face(mesh, 1U) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &source_face_id) == HENKA_SUCCESS)
        {
            break;
        }
    }
    if (source_face_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* source_face =
            henka_authoring_mesh_get_face(mesh, source_face_id);
        if (source_face == NULL || source_face->corner_count != 4U)
        {
            goto cleanup;
        }
        source_edge_id = source_face->edges[0];
    }
    if (henka_authoring_mesh_set_face_material_region(mesh, source_face_id, 7U) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_hard(mesh, source_edge_id, true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    source_edge = henka_authoring_mesh_get_edge(mesh, source_edge_id);
    if (source_edge == NULL || source_edge->face_count != 1U)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    /* Sweep actual native allocation sites; every rejected attempt must keep
     * the source, output handles, and allocation ownership unchanged. */
    {
        const size_t live = henka_memory_get_allocation_count();
        size_t budget = 0U;
        for (;; ++budget)
        {
            henka_memory_test_fail_after(budget);
            const henka_result attempt = henka_authoring_mesh_extrude_edge(
                mesh, source_edge_id, 0.5f, &new_edge_id, &new_face_id, &report);
            henka_memory_test_disable_failures();
            if (attempt == HENKA_SUCCESS) break;
            after = henka_authoring_mesh_get_counts(mesh);
            if (attempt != HENKA_ERROR_OUT_OF_MEMORY || report.changed ||
                new_edge_id != HENKA_AUTHORING_INVALID_ID ||
                new_face_id != HENKA_AUTHORING_INVALID_ID ||
                after.vertices != before.vertices || after.edges != before.edges ||
                after.faces != before.faces || !henka_authoring_mesh_validate(mesh) ||
                henka_memory_get_allocation_count() != live)
            {
                fprintf(stderr, "boundary edge allocation rollback failed at %zu\n", budget);
                goto cleanup;
            }
            if (budget == SIZE_MAX) goto cleanup;
        }
        printf("boundary edge native allocation rollback checkpoints=%zu\n", budget);
    }
    after = henka_authoring_mesh_get_counts(mesh);
    source_edge = henka_authoring_mesh_get_edge(mesh, source_edge_id);
    new_edge = henka_authoring_mesh_get_edge(mesh, new_edge_id);
    new_face = henka_authoring_mesh_get_face(mesh, new_face_id);
    new_first = new_edge == NULL ? NULL : henka_authoring_mesh_get_vertex(
        mesh, new_edge->vertices[0]);
    new_second = new_edge == NULL ? NULL : henka_authoring_mesh_get_vertex(
        mesh, new_edge->vertices[1]);
    if (!report.changed || report.created_vertices != 2U || report.created_edges != 3U ||
        report.created_faces != 1U || new_edge_id == HENKA_AUTHORING_INVALID_ID ||
        new_face_id == HENKA_AUTHORING_INVALID_ID || source_edge == NULL || new_edge == NULL ||
        new_face == NULL || new_first == NULL || new_second == NULL ||
        after.vertices != before.vertices + 2U || after.edges != before.edges + 3U ||
        after.faces != before.faces + 1U || source_edge->face_count != 1U ||
        new_edge->face_count != 2U || !new_edge->hard || new_face->corner_count != 4U ||
        new_face->material_region != 7U ||
        fabsf(new_first->position.y - (inverted ? -0.5f : 0.5f)) > 0.0001f ||
        fabsf(new_second->position.y - (inverted ? -0.5f : 0.5f)) > 0.0001f ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;

    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &rejected_mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(rejected_mesh);
    if (henka_authoring_mesh_set_edge_hard(rejected_mesh, 1U, true) != HENKA_SUCCESS ||
        henka_authoring_mesh_extrude_edge(
            rejected_mesh, 1U, 0.5f, &new_edge_id, &new_face_id, &rejected_report) == HENKA_SUCCESS ||
        rejected_report.changed ||
        (after = henka_authoring_mesh_get_counts(rejected_mesh), memcmp(&before, &after, sizeof(before)) != 0) ||
        !henka_authoring_mesh_validate(rejected_mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(rejected_mesh);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional boundary edge extrude");
}


static int test_boundary_edge_extrude_supports_configured_large_face(void)
{
    enum { CORNER_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {64U, 128U, 8U, CORNER_COUNT};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 12U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, CORNER_COUNT, 12U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != CORNER_COUNT)
        {
            goto cleanup;
        }
        source_edge_id = face->edges[0];
    }
    if (henka_authoring_mesh_set_edge_hard(mesh, source_edge_id, true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_edge(
            mesh, source_edge_id, 0.5f, &new_edge_id, &new_face_id, &report) !=
        HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_face* source_face =
            henka_authoring_mesh_get_face(mesh, face_id);
        const henka_authoring_face* side_face =
            henka_authoring_mesh_get_face(mesh, new_face_id);
        const henka_authoring_edge* new_edge =
            henka_authoring_mesh_get_edge(mesh, new_edge_id);
        if (!report.changed || report.created_vertices != 2U ||
            report.created_edges != 3U || report.created_faces != 1U ||
            after.vertices != before.vertices + 2U ||
            after.edges != before.edges + 3U ||
            after.faces != before.faces + 1U ||
            source_face == NULL || source_face->corner_count != CORNER_COUNT ||
            source_face->material_region != 12U || !source_face->smooth ||
            side_face == NULL || side_face->corner_count != 4U ||
            side_face->material_region != 12U ||
            new_edge == NULL || !new_edge->hard ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("configured large-face boundary edge extrude");
}

static henka_result test_create_interior_edge_fixture(
    const henka_authoring_mesh_desc* desc,
    henka_authoring_mesh** out_mesh,
    henka_authoring_face_id out_face_ids[2],
    henka_authoring_edge_id* out_edge_id)
{
    const henka_vec3 positions[6] = {
        {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {-1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}};
    const henka_vec2 uvs[6] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f},
        {0.0f, 1.0f}, {2.0f, 0.0f}, {2.0f, 1.0f}};
    const henka_authoring_vertex_id faces[2][4] = {
        {1U, 2U, 3U, 4U}, {2U, 5U, 6U, 3U}};
    henka_authoring_vertex_id vertex_ids[6];
    size_t index;

    if (out_mesh == NULL || out_face_ids == NULL || out_edge_id == NULL || desc == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_mesh = NULL;
    out_face_ids[0] = HENKA_AUTHORING_INVALID_ID;
    out_face_ids[1] = HENKA_AUTHORING_INVALID_ID;
    *out_edge_id = HENKA_AUTHORING_INVALID_ID;
    if (henka_authoring_mesh_create(desc, out_mesh) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (index = 0U; index < 6U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                *out_mesh, positions[index], uvs[index], 0U, &vertex_ids[index]) != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(*out_mesh);
            *out_mesh = NULL;
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    if (henka_authoring_mesh_add_face(
            *out_mesh, faces[0], 4U, 7U, true, &out_face_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            *out_mesh, faces[1], 4U, 7U, true, &out_face_ids[1]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(*out_mesh, 2U, 3U, out_edge_id) != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(*out_mesh);
        *out_mesh = NULL;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

static int test_interior_edge_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_authoring_vertex_id faces[2][4] = {
        {1U, 2U, 3U, 4U}, {2U, 5U, 6U, 3U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id source_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_edge* source_edge;
    const henka_authoring_edge* new_edge;
    const henka_authoring_face* new_face;
    const henka_authoring_face* first_source_face;
    const henka_authoring_face* second_source_face;
    const henka_authoring_vertex* new_first;
    const henka_authoring_vertex* new_second;
    int result = 0;

    if (test_create_interior_edge_fixture(
            &desc, &mesh, face_ids, &source_edge_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    source_edge = henka_authoring_mesh_get_edge(mesh, source_edge_id);
    if (source_edge == NULL || source_edge->face_count != 2U || source_edge->hard || source_edge->seam)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_edge(
            mesh, source_edge_id, 0.5f, &new_edge_id, &new_face_id, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    source_edge = henka_authoring_mesh_get_edge(mesh, source_edge_id);
    new_edge = henka_authoring_mesh_get_edge(mesh, new_edge_id);
    new_face = henka_authoring_mesh_get_face(mesh, new_face_id);
    first_source_face = henka_authoring_mesh_get_face(mesh, face_ids[0]);
    second_source_face = henka_authoring_mesh_get_face(mesh, face_ids[1]);
    new_first = new_edge == NULL ? NULL : henka_authoring_mesh_get_vertex(
        mesh, new_edge->vertices[0]);
    new_second = new_edge == NULL ? NULL : henka_authoring_mesh_get_vertex(
        mesh, new_edge->vertices[1]);
    if (!report.changed || report.created_vertices != 2U || report.created_edges != 3U ||
        report.created_faces != 1U || new_edge_id == HENKA_AUTHORING_INVALID_ID ||
        new_face_id == HENKA_AUTHORING_INVALID_ID || source_edge == NULL || new_edge == NULL ||
        new_face == NULL || first_source_face == NULL ||
        second_source_face == NULL || new_first == NULL || new_second == NULL ||
        after.vertices != before.vertices + 2U || after.edges != before.edges + 3U ||
        after.faces != before.faces + 1U || source_edge->face_count != 2U ||
        new_edge->face_count != 2U || new_face->corner_count != 4U ||
        new_face->material_region != 7U || !new_face->smooth ||
        new_face_id == face_ids[0] || new_face_id == face_ids[1] ||
        new_edge->vertices[0] <= 6U || new_edge->vertices[1] <= 6U ||
        fabsf(new_face->uvs[0].x - 1.0f) > 0.0001f ||
        fabsf(new_face->uvs[0].y - 0.0f) > 0.0001f ||
        fabsf(new_face->uvs[1].x - 1.0f) > 0.0001f ||
        fabsf(new_face->uvs[1].y - 1.0f) > 0.0001f ||
        fabsf(new_face->uvs[2].x - 0.5f) > 0.0001f ||
        fabsf(new_face->uvs[2].y - 1.0f) > 0.0001f ||
        fabsf(new_face->uvs[3].x - 0.5f) > 0.0001f ||
        fabsf(new_face->uvs[3].y - 0.0f) > 0.0001f ||
        second_source_face->vertices[0] != faces[1][0] ||
        second_source_face->vertices[1] != faces[1][1] ||
        second_source_face->vertices[2] != faces[1][2] ||
        second_source_face->vertices[3] != faces[1][3] ||
        fabsf(new_first->position.z - 0.5f) > 0.0001f ||
        fabsf(new_second->position.z - 0.5f) > 0.0001f ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_authoring_mesh_desc limited_desc = {8U, 10U, 2U, 8U};
        henka_authoring_mesh_counts rejected_before;
        henka_authoring_mesh_counts rejected_after;
        if (test_create_interior_edge_fixture(
                &limited_desc, &mesh, face_ids, &source_edge_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        rejected_before = henka_authoring_mesh_get_counts(mesh);
        report = (henka_authoring_modeling_report){0};
        new_edge_id = HENKA_AUTHORING_INVALID_ID;
        new_face_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_extrude_edge(
                mesh, source_edge_id, 0.5f, &new_edge_id, &new_face_id, &report) !=
                HENKA_ERROR_LIMIT || report.changed ||
            (rejected_after = henka_authoring_mesh_get_counts(mesh),
                memcmp(&rejected_before, &rejected_after, sizeof(rejected_before)) != 0) ||
            new_edge_id != HENKA_AUTHORING_INVALID_ID ||
            new_face_id != HENKA_AUTHORING_INVALID_ID || !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (test_create_interior_edge_fixture(
            &desc, &mesh, face_ids, &source_edge_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_hard(mesh, source_edge_id, true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    new_edge_id = HENKA_AUTHORING_INVALID_ID;
    new_face_id = HENKA_AUTHORING_INVALID_ID;
    if (henka_authoring_mesh_extrude_edge(
            mesh, source_edge_id, 0.5f, &new_edge_id, &new_face_id, &report) !=
            HENKA_ERROR_INVALID_ARGUMENT || report.changed ||
        (after = henka_authoring_mesh_get_counts(mesh),
            memcmp(&before, &after, sizeof(before)) != 0) ||
        new_edge_id != HENKA_AUTHORING_INVALID_ID ||
        new_face_id != HENKA_AUTHORING_INVALID_ID || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (test_create_interior_edge_fixture(
            &desc, &mesh, face_ids, &source_edge_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_material_region(mesh, face_ids[1], 8U) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    new_edge_id = HENKA_AUTHORING_INVALID_ID;
    new_face_id = HENKA_AUTHORING_INVALID_ID;
    if (henka_authoring_mesh_extrude_edge(
            mesh, source_edge_id, 0.5f, &new_edge_id, &new_face_id, &report) !=
            HENKA_ERROR_INVALID_ARGUMENT || report.changed ||
        (after = henka_authoring_mesh_get_counts(mesh),
            memcmp(&before, &after, sizeof(before)) != 0) ||
        new_edge_id != HENKA_AUTHORING_INVALID_ID ||
        new_face_id != HENKA_AUTHORING_INVALID_ID || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional interior edge extrude");
}

static int test_connected_interior_edge_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {2.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id faces[3][4] = {
        {1U, 2U, 6U, 5U}, {2U, 3U, 7U, 6U}, {3U, 4U, 8U, 7U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 3U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 0U, true,
                &(henka_authoring_face_id){HENKA_AUTHORING_INVALID_ID}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (test_find_edge_between_vertices(mesh, 2U, 6U, &edge_ids[0]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, 3U, 7U, &edge_ids[1]) != HENKA_SUCCESS ||
        edge_ids[0] == edge_ids[1] || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_interior_edges(
            mesh, edge_ids, 2U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 4U || report.created_edges != 6U ||
        report.created_faces != 2U ||
        (after = henka_authoring_mesh_get_counts(mesh),
            after.vertices != before.vertices + 4U ||
            after.edges != before.edges + 6U || after.faces != before.faces + 2U) ||
        henka_authoring_mesh_get_vertex(mesh, 9U) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, 10U) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, 11U) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, 12U) == NULL ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 9U)->position.z - 0.5f) > 0.0001f ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 10U)->position.z - 0.5f) > 0.0001f ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 11U)->position.z - 0.5f) > 0.0001f ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 12U)->position.z - 0.5f) > 0.0001f ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    {
        const henka_authoring_mesh_desc limited_desc = {11U, 128U, 32U, 8U};
        henka_authoring_mesh_counts rejected_before;
        henka_authoring_mesh_counts rejected_after;
        if (henka_authoring_mesh_create(&limited_desc, &mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 8U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                    &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        for (index = 0U; index < 3U; ++index)
        {
            if (henka_authoring_mesh_add_face(
                    mesh, faces[index], 4U, 0U, true,
                    &(henka_authoring_face_id){HENKA_AUTHORING_INVALID_ID}) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (test_find_edge_between_vertices(mesh, 2U, 6U, &edge_ids[0]) != HENKA_SUCCESS ||
            test_find_edge_between_vertices(mesh, 3U, 7U, &edge_ids[1]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        rejected_before = henka_authoring_mesh_get_counts(mesh);
        report = (henka_authoring_modeling_report){0};
        if (henka_authoring_mesh_extrude_interior_edges(
                mesh, edge_ids, 2U, 0.5f, &report) != HENKA_ERROR_LIMIT ||
            report.changed ||
            (rejected_after = henka_authoring_mesh_get_counts(mesh),
                memcmp(&rejected_before, &rejected_after, sizeof(rejected_before)) != 0) ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional connected interior edge extrude");
}

static int test_disjoint_interior_edge_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[12] = {
        {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f},
        {-1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {4.0f, 1.0f, 0.0f},
        {3.0f, 1.0f, 0.0f}, {5.0f, 0.0f, 0.0f}, {5.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id faces[4][4] = {
        {1U, 2U, 3U, 4U}, {2U, 5U, 6U, 3U},
        {7U, 8U, 9U, 10U}, {8U, 11U, 12U, 9U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 12U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 7U, true,
                &(henka_authoring_face_id){HENKA_AUTHORING_INVALID_ID}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (test_find_edge_between_vertices(mesh, 2U, 3U, &edge_ids[0]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, 8U, 9U, &edge_ids[1]) != HENKA_SUCCESS ||
        edge_ids[0] == edge_ids[1] || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_interior_edges(
            mesh, edge_ids, 2U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 4U ||
        report.created_edges != 6U || report.created_faces != 2U ||
        (after = henka_authoring_mesh_get_counts(mesh),
            after.vertices != before.vertices + 4U ||
            after.edges != before.edges + 6U || after.faces != before.faces + 2U) ||
        henka_authoring_mesh_get_vertex(mesh, 13U) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, 14U) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, 15U) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, 16U) == NULL ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 13U)->position.z - 0.5f) > 0.0001f ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 14U)->position.z - 0.5f) > 0.0001f ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 15U)->position.z - 0.5f) > 0.0001f ||
        fabsf(henka_authoring_mesh_get_vertex(mesh, 16U)->position.z - 0.5f) > 0.0001f ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional disjoint interior edge extrude");
}

static int test_multi_path_interior_edge_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 8U};
    const henka_vec3 positions[16] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {2.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f},
        {5.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f}, {7.0f, 0.0f, 0.0f},
        {8.0f, 0.0f, 0.0f}, {5.0f, 1.0f, 0.0f}, {6.0f, 1.0f, 0.0f},
        {7.0f, 1.0f, 0.0f}, {8.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id faces[6][4] = {
        {1U, 2U, 6U, 5U}, {2U, 3U, 7U, 6U}, {3U, 4U, 8U, 7U},
        {9U, 10U, 14U, 13U}, {10U, 11U, 15U, 14U}, {11U, 12U, 16U, 15U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id edge_ids[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 16U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 6U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 0U, true,
                &(henka_authoring_face_id){HENKA_AUTHORING_INVALID_ID}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (test_find_edge_between_vertices(mesh, 2U, 6U, &edge_ids[0]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, 3U, 7U, &edge_ids[1]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, 10U, 14U, &edge_ids[2]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, 11U, 15U, &edge_ids[3]) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_interior_edges(
            mesh, edge_ids, 4U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 8U ||
        report.created_edges != 12U || report.created_faces != 4U ||
        (after = henka_authoring_mesh_get_counts(mesh),
            after.vertices != before.vertices + 8U ||
            after.edges != before.edges + 12U || after.faces != before.faces + 4U) ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional multi-path interior edge extrude");
}

static int test_closed_interior_edge_loop_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 8U};
    const henka_vec3 positions[16] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {3.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {2.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {1.0f, 2.0f, 0.0f}, {2.0f, 2.0f, 0.0f}, {3.0f, 2.0f, 0.0f},
        {0.0f, 3.0f, 0.0f}, {1.0f, 3.0f, 0.0f}, {2.0f, 3.0f, 0.0f},
        {3.0f, 3.0f, 0.0f}};
    const henka_authoring_vertex_id faces[9][4] = {
        {1U, 2U, 6U, 5U}, {2U, 3U, 7U, 6U}, {3U, 4U, 8U, 7U},
        {5U, 6U, 10U, 9U}, {6U, 7U, 11U, 10U}, {7U, 8U, 12U, 11U},
        {9U, 10U, 14U, 13U}, {10U, 11U, 15U, 14U}, {11U, 12U, 16U, 15U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id edge_ids[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result operation_result;
    size_t index;
    char failure_buffer[128];
    const char* failure = "transactional closed interior edge loop extrude";
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 16U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 9U; ++index)
    {
        if (henka_authoring_mesh_add_face(
                mesh, faces[index], 4U, 7U, true,
                &(henka_authoring_face_id){HENKA_AUTHORING_INVALID_ID}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (test_find_edge_between_vertices(mesh, 6U, 7U, &edge_ids[0]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, 7U, 11U, &edge_ids[1]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, 11U, 10U, &edge_ids[2]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, 10U, 6U, &edge_ids[3]) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    operation_result = henka_authoring_mesh_extrude_interior_edges(
        mesh, edge_ids, 4U, 0.5f, &report);
    if (operation_result != HENKA_SUCCESS)
    {
        failure = "closed interior edge loop returned an error";
        goto cleanup;
    }
    if (!report.changed)
    {
        failure = "closed interior edge loop did not report a change";
        goto cleanup;
    }
    if (report.created_vertices != 4U)
    {
        failure = "closed interior edge loop vertex report mismatch";
        goto cleanup;
    }
    if (report.created_edges != 8U)
    {
        failure = "closed interior edge loop edge report mismatch";
        goto cleanup;
    }
    if (report.created_faces != 4U)
    {
        (void)snprintf(failure_buffer, sizeof(failure_buffer),
            "closed interior edge loop face report mismatch: %zu",
            report.created_faces);
        failure = failure_buffer;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 4U ||
            after.edges != before.edges + 8U || after.faces != before.faces + 4U)
    {
        failure = "closed interior edge loop count mismatch";
        goto cleanup;
    }
    if (report.primary_face_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_face(mesh, report.primary_face_id) == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        failure = "closed interior edge loop invalid result";
        goto cleanup;
    }
    {
        const henka_authoring_face* new_face =
            henka_authoring_mesh_get_face(mesh, report.primary_face_id);
        if (new_face == NULL || new_face->corner_count != 4U ||
            new_face->material_region != 7U || !new_face->smooth)
        {
            failure = "closed interior edge loop did not preserve face metadata";
            goto cleanup;
        }
    }

    {
        const henka_authoring_mesh_desc limited_desc = {19U, 128U, 32U, 8U};
        henka_authoring_mesh* limited_mesh = NULL;
        henka_authoring_edge_id limited_edge_ids[4] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_mesh_counts limited_before;
        henka_authoring_mesh_counts limited_after;
        henka_authoring_modeling_report limited_report = {0};

        if (henka_authoring_mesh_create(&limited_desc, &limited_mesh) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < 16U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    limited_mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                    &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
            {
                henka_authoring_mesh_destroy(limited_mesh);
                goto cleanup;
            }
        }
        for (index = 0U; index < 9U; ++index)
        {
            if (henka_authoring_mesh_add_face(
                    limited_mesh, faces[index], 4U, 7U, true,
                    &(henka_authoring_face_id){HENKA_AUTHORING_INVALID_ID}) != HENKA_SUCCESS)
            {
                henka_authoring_mesh_destroy(limited_mesh);
                goto cleanup;
            }
        }
        if (test_find_edge_between_vertices(limited_mesh, 6U, 7U, &limited_edge_ids[0]) != HENKA_SUCCESS ||
            test_find_edge_between_vertices(limited_mesh, 7U, 11U, &limited_edge_ids[1]) != HENKA_SUCCESS ||
            test_find_edge_between_vertices(limited_mesh, 11U, 10U, &limited_edge_ids[2]) != HENKA_SUCCESS ||
            test_find_edge_between_vertices(limited_mesh, 10U, 6U, &limited_edge_ids[3]) != HENKA_SUCCESS ||
            !henka_authoring_mesh_validate(limited_mesh))
        {
            henka_authoring_mesh_destroy(limited_mesh);
            goto cleanup;
        }
        limited_before = henka_authoring_mesh_get_counts(limited_mesh);
        operation_result = henka_authoring_mesh_extrude_interior_edges(
            limited_mesh, limited_edge_ids, 4U, 0.5f, &limited_report);
        limited_after = henka_authoring_mesh_get_counts(limited_mesh);
        if (operation_result != HENKA_ERROR_LIMIT || limited_report.changed ||
            limited_after.vertices != limited_before.vertices ||
            limited_after.edges != limited_before.edges ||
            limited_after.faces != limited_before.faces ||
            !henka_authoring_mesh_validate(limited_mesh))
        {
            failure = "closed interior edge loop capacity failure published a partial result";
            henka_authoring_mesh_destroy(limited_mesh);
            goto cleanup;
        }
        henka_authoring_mesh_destroy(limited_mesh);
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail(failure);
}

static int test_multi_face_closed_interior_edge_loop_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 64U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertex_ids[25];
    henka_authoring_edge_id edge_ids[8] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    const size_t edge_vertices[8][2] = {
        {7U, 8U}, {8U, 9U}, {9U, 14U}, {14U, 19U},
        {19U, 18U}, {18U, 17U}, {17U, 12U}, {12U, 7U}};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    henka_result operation_result;
    size_t row;
    size_t column;
    size_t index;
    const char* failure = "transactional multi-face closed interior edge loop extrude";
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (row = 0U; row < 5U; ++row)
    {
        for (column = 0U; column < 5U; ++column)
        {
            const size_t vertex_index = row * 5U + column;
            if (henka_authoring_mesh_add_vertex(
                    mesh, (henka_vec3){(float)column, 0.0f, (float)row},
                    (henka_vec2){(float)column, (float)row}, 7U,
                    &vertex_ids[vertex_index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    for (row = 0U; row < 4U; ++row)
    {
        for (column = 0U; column < 4U; ++column)
        {
            const henka_authoring_vertex_id face_vertices[4] = {
                vertex_ids[row * 5U + column],
                vertex_ids[row * 5U + column + 1U],
                vertex_ids[(row + 1U) * 5U + column + 1U],
                vertex_ids[(row + 1U) * 5U + column]};
            henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
            if (henka_authoring_mesh_add_face(
                    mesh, face_vertices, 4U, 7U, true, &face_id) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (test_find_edge_between_vertices(
                mesh, (henka_authoring_vertex_id)edge_vertices[index][0],
                (henka_authoring_vertex_id)edge_vertices[index][1],
                &edge_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        {
            const henka_authoring_edge* edge =
                henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
            if (edge == NULL || edge->face_count != 2U || edge->hard || edge->seam)
            {
                failure = "multi-face closed interior edge loop fixture is not interior";
                goto cleanup;
            }
        }
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    operation_result = henka_authoring_mesh_extrude_interior_edges(
        mesh, edge_ids, 8U, 0.5f, &report);
    if (operation_result != HENKA_SUCCESS)
    {
        failure = "multi-face closed interior edge loop returned an error";
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_vertices != 9U || report.created_faces != 8U ||
        after.vertices != before.vertices + 9U || after.faces != before.faces + 8U ||
        !henka_authoring_mesh_validate(mesh))
    {
        failure = "multi-face closed interior edge loop count or validity mismatch";
        goto cleanup;
    }
    {
        const henka_authoring_face* moved_face = henka_authoring_mesh_get_face(mesh, 6U);
        bool moved_face_is_offset = moved_face != NULL;
        size_t corner;
        for (corner = 0U; moved_face_is_offset && corner < moved_face->corner_count; ++corner)
        {
            const henka_authoring_vertex* vertex =
                henka_authoring_mesh_get_vertex(mesh, moved_face->vertices[corner]);
            moved_face_is_offset = vertex != NULL &&
                fabsf(fabsf(vertex->position.y) - 0.5f) <= 1.0e-5f;
        }
        if (!moved_face_is_offset || moved_face->material_region != 7U || !moved_face->smooth)
        {
            failure = "multi-face closed interior edge loop did not preserve region state";
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail(failure);
}

static int test_generalized_closed_interior_edge_fan_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {96U, 192U, 96U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertex_ids[25];
    henka_authoring_edge_id edge_ids[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    const size_t edge_vertices[4][2] = {
        {7U, 12U}, {12U, 13U}, {12U, 17U}, {11U, 12U}};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report report = {0};
    henka_result operation_result;
    size_t row;
    size_t column;
    size_t index;
    const char* failure = "transactional generalized closed interior edge fan extrude";
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (row = 0U; row < 5U; ++row)
    {
        for (column = 0U; column < 5U; ++column)
        {
            const size_t vertex_index = row * 5U + column;
            if (henka_authoring_mesh_add_vertex(
                    mesh, (henka_vec3){(float)column, 0.0f, (float)row},
                    (henka_vec2){(float)column, (float)row}, 9U,
                    &vertex_ids[vertex_index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    for (row = 0U; row < 4U; ++row)
    {
        for (column = 0U; column < 4U; ++column)
        {
            const henka_authoring_vertex_id face_vertices[4] = {
                vertex_ids[row * 5U + column],
                vertex_ids[row * 5U + column + 1U],
                vertex_ids[(row + 1U) * 5U + column + 1U],
                vertex_ids[(row + 1U) * 5U + column]};
            henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
            if (henka_authoring_mesh_add_face(
                    mesh, face_vertices, 4U, 9U, true, &face_id) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        const henka_authoring_edge* edge;
        if (test_find_edge_between_vertices(
                mesh, (henka_authoring_vertex_id)edge_vertices[index][0],
                (henka_authoring_vertex_id)edge_vertices[index][1],
                &edge_ids[index]) != HENKA_SUCCESS ||
            (edge = henka_authoring_mesh_get_edge(mesh, edge_ids[index])) == NULL ||
            edge->face_count != 2U || edge->hard || edge->seam)
        {
            failure = "generalized closed interior edge fan fixture is not interior";
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    operation_result = henka_authoring_mesh_extrude_interior_edges(
        mesh, edge_ids, 4U, 0.25f, &report);
    after = henka_authoring_mesh_get_counts(mesh);
    if (operation_result != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 9U ||
        report.created_edges != 16U || report.created_faces != 8U ||
        after.vertices != before.vertices + 9U ||
        after.edges != before.edges + 16U || after.faces != before.faces + 8U ||
        !henka_authoring_mesh_validate(mesh))
    {
        failure = "generalized closed interior edge fan did not publish a valid region";
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail(failure);
}

static int test_boundary_edge_batch_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {3.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f},
        {4.0f, 1.0f, 0.0f}, {3.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id rejected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 2U; ++index)
    {
        const henka_authoring_face* face;
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices[index], 4U, 0U, true, &face_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        face = henka_authoring_mesh_get_face(mesh, face_ids[index]);
        if (face == NULL || face->edges[0] == HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
        selected_edges[index] = face->edges[0];
        if (index == 0U)
        {
            rejected_edges[0] = face->edges[1];
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_boundary_edges(
            mesh, selected_edges, 2U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 4U || report.created_edges != 6U ||
        report.created_faces != 2U)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 4U || after.edges != before.edges + 6U ||
        after.faces != before.faces + 2U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    unsigned walls=0U;
    for(size_t slot=0U;slot<desc.max_faces;++slot)
    {
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(mesh,slot,&id)!=HENKA_SUCCESS||id==face_ids[0]||id==face_ids[1])continue;
        const henka_authoring_face* side=henka_authoring_mesh_get_face(mesh,id);
        if(!side||side->corner_count!=4U||
            fabsf(hypotf(side->uvs[1].x-side->uvs[0].x,side->uvs[1].y-side->uvs[0].y)-1.0f)>1e-5f||
            fabsf(hypotf(side->uvs[3].x-side->uvs[0].x,side->uvs[3].y-side->uvs[0].y)-.5f)>1e-5f)
            goto cleanup;
        ++walls;
    }
    if(walls!=2U)goto cleanup;
    before = after;
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_extrude_boundary_edges(
            mesh, (const henka_authoring_edge_id[]){selected_edges[0], rejected_edges[0]},
            2U, 0.5f, &report) == HENKA_SUCCESS || report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional boundary edge batch extrude");
}

static int test_boundary_edge_chain_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[6] = {
        {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {-1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 5U, 4U}, {2U, 3U, 6U, 5U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id selected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id disconnected_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id closed_edges[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_face_id closed_face_id = HENKA_AUTHORING_INVALID_ID;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 6U; ++index)
    {
        henka_authoring_vertex_id ignored_vertex = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &ignored_vertex) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 2U; ++index)
    {
        const henka_authoring_face* face;
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices[index], 4U, (uint32_t)(index + 1U), true,
                &face_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        face = henka_authoring_mesh_get_face(mesh, face_ids[index]);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
        if (index == 0U)
        {
            selected_edges[0] = face->edges[3];
            selected_edges[1] = face->edges[0];
        }
        else
        {
            disconnected_edges[1] = face->edges[2];
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_result chain_result = henka_authoring_mesh_extrude_boundary_edge_chain(
            mesh, selected_edges, 2U, 0.5f, &report);
        if (chain_result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_vertices != 3U || report.created_edges != 6U ||
        report.created_faces != 2U || after.vertices != before.vertices + 3U ||
        after.edges != before.edges + 6U || after.faces != before.faces + 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = after;
    disconnected_edges[0] = selected_edges[0];
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_extrude_boundary_edge_chain(
            mesh, disconnected_edges, 2U, 0.5f, &report) == HENKA_SUCCESS ||
        report.changed ||
        (after = henka_authoring_mesh_get_counts(mesh),
            memcmp(&before, &after, sizeof(before)) != 0) ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    henka_authoring_mesh_destroy(mesh);
    mesh = NULL;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_vec3 closed_positions[4] = {
            {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
            {1.0f, 1.0f, 0.0f}, {-1.0f, 1.0f, 0.0f}};
        henka_authoring_vertex_id closed_vertices[4] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        for (index = 0U; index < 4U; ++index)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, closed_positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                    &closed_vertices[index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (henka_authoring_mesh_add_face(
                mesh, closed_vertices, 4U, 0U, true, &closed_face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    {
        const henka_authoring_face* closed_face = henka_authoring_mesh_get_face(
            mesh, closed_face_id);
        if (closed_face == NULL || closed_face->corner_count != 4U)
        {
            goto cleanup;
        }
        for (index = 0U; index < 4U; ++index)
        {
            closed_edges[index] = closed_face->edges[index];
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_extrude_boundary_edge_chain(
            mesh, closed_edges, 4U, 0.5f, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_vertices != 4U || report.created_edges != 8U ||
        report.created_faces != 4U || after.vertices != before.vertices + 4U ||
        after.edges != before.edges + 8U || after.faces != before.faces + 4U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional boundary edge chain extrude");
}

static int test_boundary_edge_chain_extrude_supports_configured_large_face(void)
{
    enum { CORNER_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {96U, 160U, 64U, CORNER_COUNT};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_edge_id selected_edges[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 12U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, CORNER_COUNT, 12U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != CORNER_COUNT)
        {
            goto cleanup;
        }
        memcpy(selected_edges, face->edges, sizeof(selected_edges));
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != CORNER_COUNT || before.edges != CORNER_COUNT ||
        before.faces != 1U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    if (henka_authoring_mesh_extrude_boundary_edge_chain(
            mesh, selected_edges, CORNER_COUNT, 0.5f, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_id);
        if (!report.changed || report.created_vertices != CORNER_COUNT ||
            report.created_edges != CORNER_COUNT * 2U ||
            report.created_faces != CORNER_COUNT ||
            after.vertices != before.vertices + CORNER_COUNT ||
            after.edges != before.edges + CORNER_COUNT * 2U ||
            after.faces != before.faces + CORNER_COUNT ||
            face == NULL || face->corner_count != CORNER_COUNT ||
            face->material_region != 12U || !face->smooth ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("boundary edge-chain extrude with configured 40-corner face");
}


static int test_boundary_edge_chain_batch_extrude_large_selection_scales(void)
{
    enum { CORNER_COUNT = 512U };
    const henka_authoring_mesh_desc desc = {
        CORNER_COUNT * 2U, CORNER_COUNT * 4U, CORNER_COUNT * 2U, CORNER_COUNT};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_edge_id selected_edges[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    clock_t start;
    clock_t finish;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 13U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, CORNER_COUNT, 13U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != CORNER_COUNT)
        {
            goto cleanup;
        }
        memcpy(selected_edges, face->edges, sizeof(selected_edges));
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (!henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    start = clock();
    if (henka_authoring_mesh_extrude_boundary_edge_chains(
            mesh, selected_edges, CORNER_COUNT, 0.25f, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    finish = clock();
    if ((double)(finish - start) / (double)CLOCKS_PER_SEC > 4.0)
    {
        (void)fprintf(stderr,
            "512-edge boundary-chain component grouping exceeded 4 CPU seconds\n");
        goto cleanup;
    }

    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_id);
        if (!report.changed ||
            report.created_vertices != CORNER_COUNT ||
            report.created_edges != CORNER_COUNT * 2U ||
            report.created_faces != CORNER_COUNT ||
            after.vertices != before.vertices + CORNER_COUNT ||
            after.edges != before.edges + CORNER_COUNT * 2U ||
            after.faces != before.faces + CORNER_COUNT ||
            face == NULL || face->corner_count != CORNER_COUNT ||
            face->material_region != 13U || !face->smooth ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("large boundary-chain component grouping");
}


static int test_boundary_edge_chain_batch_extrude_many_components_scales(void)
{
    enum { COMPONENT_COUNT = 128U };
    const henka_authoring_mesh_desc desc = {
        COMPONENT_COUNT * 8U, COMPONENT_COUNT * 8U,
        COMPONENT_COUNT * 4U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id selected_edges[COMPONENT_COUNT];
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    clock_t start;
    clock_t finish;
    size_t component;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (component = 0U; component < COMPONENT_COUNT; ++component)
    {
        const float x = (float)component * 3.0f;
        const henka_vec3 positions[4] = {
            {x, 0.0f, 0.0f}, {x + 1.0f, 0.0f, 0.0f},
            {x + 1.0f, 1.0f, 0.0f}, {x, 1.0f, 0.0f}};
        henka_authoring_vertex_id vertices[4];
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        size_t corner;
        for (corner = 0U; corner < 4U; ++corner)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, positions[corner],
                    (henka_vec2){positions[corner].x, positions[corner].y},
                    (uint32_t)(component % 7U), &vertices[corner]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (henka_authoring_mesh_add_face(
                mesh, vertices, 4U, (uint32_t)(component % 7U), true,
                &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        {
            const henka_authoring_face* face =
                henka_authoring_mesh_get_face(mesh, face_id);
            if (face == NULL || face->corner_count != 4U)
            {
                goto cleanup;
            }
            selected_edges[component] = face->edges[0];
        }
    }

    before = henka_authoring_mesh_get_counts(mesh);
    if (!henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    start = clock();
    if (henka_authoring_mesh_extrude_boundary_edge_chains(
            mesh, selected_edges, COMPONENT_COUNT, 0.25f, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    finish = clock();
    if ((double)(finish - start) / (double)CLOCKS_PER_SEC > 4.0)
    {
        (void)fprintf(stderr,
            "128-component boundary-chain extrusion exceeded 4 CPU seconds\n");
        goto cleanup;
    }

    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed ||
        report.created_vertices != COMPONENT_COUNT * 2U ||
        report.created_edges != COMPONENT_COUNT * 3U ||
        report.created_faces != COMPONENT_COUNT ||
        after.vertices != before.vertices + COMPONENT_COUNT * 2U ||
        after.edges != before.edges + COMPONENT_COUNT * 3U ||
        after.faces != before.faces + COMPONENT_COUNT ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("many-component boundary-chain extrusion scaling");
}

static int test_boundary_edge_chain_batch_extrude_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f},
        {6.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    const henka_authoring_face* face;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("boundary edge chain batch extrude setup");
    }
    for (size_t index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 4U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2], vertices[3]},
            4U, 8U, true, &faces[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[4], vertices[5], vertices[6], vertices[7]},
            4U, 9U, false, &faces[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, faces[0]);
    if (face == NULL)
    {
        goto cleanup;
    }
    edge_ids[0] = face->edges[0];
    edge_ids[1] = face->edges[1];
    face = henka_authoring_mesh_get_face(mesh, faces[1]);
    if (face == NULL)
    {
        goto cleanup;
    }
    edge_ids[2] = face->edges[0];
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_extrude_boundary_edge_chains(
            mesh, edge_ids, 3U, 0.5f, &report) != HENKA_SUCCESS ||
        !report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 5U || after.edges != before.edges + 8U ||
        after.faces != before.faces + 3U || report.created_vertices != 5U ||
        report.created_edges != 8U || report.created_faces != 3U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = after;
    if (henka_authoring_mesh_extrude_boundary_edge_chains(
            mesh, (henka_authoring_edge_id[]){edge_ids[0], edge_ids[0]}, 2U,
            0.5f, NULL) != HENKA_ERROR_INVALID_ARGUMENT ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &rejected, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("boundary edge chain batch extrude");
}

static int test_boundary_bridge_preserves_geometric_tolerance(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    const henka_vec3 positions[8] = {
        {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {-1.0f, 1.0f, 0.0f},
        {7.5e-8f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {7.5e-8f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id edges[2];
    henka_authoring_face_id face_id;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    int passed = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
        goto cleanup;
    for (size_t i = 0U; i < 8U; ++i)
    {
        if (henka_authoring_mesh_add_vertex(mesh, positions[i], (henka_vec2){0}, 4U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
            goto cleanup;
    }
    for (size_t i = 0U; i < 2U; ++i)
    {
        const henka_authoring_face* face;
        if (henka_authoring_mesh_add_face(mesh, vertices[i], 4U, 4U, true, &face_id) != HENKA_SUCCESS)
            goto cleanup;
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL)
            goto cleanup;
        edges[i] = face->edges[i == 0U ? 1U : 3U];
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bridge_boundary_edges(mesh, edges[0], edges[1], &face_id, &report)
            != HENKA_ERROR_INVALID_ARGUMENT || report.changed)
        goto cleanup;
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 || !henka_authoring_mesh_validate(mesh))
        goto cleanup;
    passed = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return passed ? 1 : fail("boundary bridge preserves geometric tolerance and topology");
}

static int test_boundary_edge_bridge_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {3.0f, 0.0f, 0.0f},
        {3.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id bridge_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id bridge_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.25f * (float)index, 0.5f}, 4U,
                &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 2U; ++index)
    {
        const henka_authoring_face* face;
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices[index], 4U, 4U, true, &face_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        face = henka_authoring_mesh_get_face(mesh, face_ids[index]);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
        bridge_edges[index] = index == 0U ? face->edges[1] : face->edges[3];
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_set_face_material_region(mesh, face_ids[1], 5U) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bridge_boundary_edges(
            mesh, bridge_edges[0], bridge_edges[1], &bridge_face_id, &report) == HENKA_SUCCESS ||
        report.changed || memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_set_face_material_region(mesh, face_ids[1], 4U) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bridge_boundary_edges(
            mesh, bridge_edges[0], bridge_edges[1], &bridge_face_id, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_edge* first_edge =
            henka_authoring_mesh_get_edge(mesh, bridge_edges[0]);
        const henka_authoring_edge* second_edge =
            henka_authoring_mesh_get_edge(mesh, bridge_edges[1]);
        const henka_authoring_face* bridge_face =
            henka_authoring_mesh_get_face(mesh, bridge_face_id);
        if (!report.changed || report.created_edges != 2U || report.created_faces != 1U ||
            bridge_face_id == HENKA_AUTHORING_INVALID_ID || first_edge == NULL ||
            second_edge == NULL || bridge_face == NULL || first_edge->face_count != 2U ||
            second_edge->face_count != 2U || bridge_face->corner_count != 4U ||
            bridge_face->material_region != 4U || !bridge_face->smooth ||
            after.vertices != before.vertices || after.edges != before.edges + 2U ||
            after.faces != before.faces + 1U || !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    before = after;
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_bridge_boundary_edges(
            mesh, bridge_edges[0], bridge_edges[1], &bridge_face_id, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional boundary edge bridge");
}

static int test_boundary_edge_bridge_supports_configured_large_faces(void)
{
    enum { CORNER_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {80U, 128U, 8U, CORNER_COUNT};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id face_vertices[2][CORNER_COUNT];
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id bridge_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id bridge_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t ring;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (ring = 0U; ring < 2U; ++ring)
    {
        const float z = ring == 0U ? 0.0f : 2.0f;
        for (index = 0U; index < CORNER_COUNT; ++index)
        {
            const float angle = 6.2831853071795864769f *
                (float)index / (float)CORNER_COUNT;
            const henka_vec3 position = {cosf(angle), sinf(angle), z};
            if (henka_authoring_mesh_add_vertex(
                    mesh, position, (henka_vec2){position.x, position.y}, 6U,
                    &face_vertices[ring][index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices[ring], CORNER_COUNT, 6U, true,
                &face_ids[ring]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        {
            const henka_authoring_face* face =
                henka_authoring_mesh_get_face(mesh, face_ids[ring]);
            if (face == NULL || face->corner_count != CORNER_COUNT)
            {
                goto cleanup;
            }
            bridge_edges[ring] = face->edges[0];
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 80U || before.edges != 80U || before.faces != 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    if (henka_authoring_mesh_bridge_boundary_edges(
            mesh, bridge_edges[0], bridge_edges[1], &bridge_face_id, &report) !=
        HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_edge* first_edge =
            henka_authoring_mesh_get_edge(mesh, bridge_edges[0]);
        const henka_authoring_edge* second_edge =
            henka_authoring_mesh_get_edge(mesh, bridge_edges[1]);
        const henka_authoring_face* bridge_face =
            henka_authoring_mesh_get_face(mesh, bridge_face_id);
        if (!report.changed || report.created_edges != 2U ||
            report.created_faces != 1U ||
            bridge_face_id == HENKA_AUTHORING_INVALID_ID ||
            first_edge == NULL || second_edge == NULL || bridge_face == NULL ||
            first_edge->face_count != 2U || second_edge->face_count != 2U ||
            bridge_face->corner_count != 4U ||
            bridge_face->material_region != 6U || !bridge_face->smooth ||
            after.vertices != before.vertices || after.edges != before.edges + 2U ||
            after.faces != before.faces + 1U || !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("boundary edge bridge with configured 40-corner faces");
}

static int test_boundary_edge_chain_bridge_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 1.0f},
        {0.0f, 0.0f, 1.0f}, {3.0f, 0.0f, 0.0f}, {3.0f, 1.0f, 0.0f},
        {3.0f, 1.0f, 1.0f}, {3.0f, 0.0f, 1.0f}};
    const henka_authoring_vertex_id face_vertices[2][4] = {
        {1U, 2U, 3U, 4U}, {5U, 6U, 7U, 8U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id first_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id second_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id first_bridge_face = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.25f * (float)index, 0.5f},
                6U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 2U; ++index)
    {
        const henka_authoring_face* face;
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices[index], 4U, 6U, true, &face_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        face = henka_authoring_mesh_get_face(mesh, face_ids[index]);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
        if (index == 0U)
        {
            first_edges[0] = face->edges[0];
            first_edges[1] = face->edges[1];
        }
        else
        {
            second_edges[0] = face->edges[0];
            second_edges[1] = face->edges[1];
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_set_face_material_region(mesh, face_ids[1], 7U) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_bridge_boundary_edge_chains(
            mesh, first_edges, 2U, second_edges, 2U,
            &first_bridge_face, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    if (memcmp(&before, &after, sizeof(before)) != 0)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_set_face_material_region(mesh, face_ids[1], 6U) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_bridge_boundary_edge_chains(
            mesh, first_edges, 2U, second_edges, 1U,
            &first_bridge_face, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_bridge_boundary_edge_chains(
            mesh, first_edges, 2U, second_edges, 2U,
            &first_bridge_face, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_faces != 2U || report.created_edges != 3U ||
        first_bridge_face == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices || after.edges != before.edges + 3U ||
        after.faces != before.faces + 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional boundary edge-chain bridge");
}

static int test_boundary_edge_chain_bridge_supports_more_than_32_edges(void)
{
    enum { EDGE_COUNT = 33U, VERTEX_COUNT = EDGE_COUNT + 1U };
    const henka_authoring_mesh_desc desc = {136U, 512U, 128U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id lower[2][VERTEX_COUNT];
    henka_authoring_vertex_id upper[2][VERTEX_COUNT];
    henka_authoring_edge_id chain_edges[2][EDGE_COUNT];
    henka_authoring_edge chain_edge_snapshots[2][EDGE_COUNT];
    henka_authoring_face_id first_bridge_face = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result bridge_result = HENKA_ERROR_UNKNOWN;
    size_t strip;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (strip = 0U; strip < 2U; ++strip)
    {
        const float y = strip == 0U ? 0.0f : 3.0f;
        for (index = 0U; index < VERTEX_COUNT; ++index)
        {
            const float x = (float)index;
            if (henka_authoring_mesh_add_vertex(
                    mesh,
                    (henka_vec3){x, y, 0.0f},
                    (henka_vec2){x, 0.0f},
                    6U,
                    &lower[strip][index]) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_vertex(
                    mesh,
                    (henka_vec3){x, y, 1.0f},
                    (henka_vec2){x, 1.0f},
                    6U,
                    &upper[strip][index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        for (index = 0U; index < EDGE_COUNT; ++index)
        {
            const henka_authoring_vertex_id face_vertices[4] = {
                lower[strip][index],
                lower[strip][index + 1U],
                upper[strip][index + 1U],
                upper[strip][index]};
            henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
            const henka_authoring_face* face;
            if (henka_authoring_mesh_add_face(
                    mesh, face_vertices, 4U, 6U, true, &face_id) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            face = henka_authoring_mesh_get_face(mesh, face_id);
            if (face == NULL || face->corner_count != 4U)
            {
                goto cleanup;
            }
            chain_edges[strip][index] = face->edges[0];
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 136U || before.faces != 66U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    for (strip = 0U; strip < 2U; ++strip)
    {
        for (index = 0U; index < EDGE_COUNT; ++index)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                mesh, chain_edges[strip][index]);
            if (edge == NULL)
            {
                goto cleanup;
            }
            chain_edge_snapshots[strip][index] = *edge;
        }
    }
    /* Cover all public scratch allocations, both endpoint-index builds, and
     * the candidate clone before proving the operation succeeds. */
    for (index = 0U; index < 13U; ++index)
    {
        const size_t allocations_before = henka_memory_get_allocation_count();
        size_t strip_index;
        report = (henka_authoring_modeling_report){0};
        first_bridge_face = HENKA_AUTHORING_INVALID_ID;
        henka_memory_test_fail_after(index);
        bridge_result = henka_authoring_mesh_bridge_boundary_edge_chains(
            mesh,
            chain_edges[0], EDGE_COUNT,
            chain_edges[1], EDGE_COUNT,
            &first_bridge_face,
            &report);
        henka_memory_test_disable_failures();
        after = henka_authoring_mesh_get_counts(mesh);
        if (bridge_result != HENKA_ERROR_OUT_OF_MEMORY || report.changed ||
            first_bridge_face != HENKA_AUTHORING_INVALID_ID ||
            memcmp(&before, &after, sizeof(before)) != 0 ||
            henka_memory_get_allocation_count() != allocations_before ||
            !henka_authoring_mesh_validate(mesh))
        {
            (void)fprintf(stderr,
                "33-edge bridge allocation failure %zu returned %d or changed state\n",
                index, (int)bridge_result);
            goto cleanup;
        }
        for (strip_index = 0U; strip_index < 2U; ++strip_index)
        {
            size_t edge_index;
            for (edge_index = 0U; edge_index < EDGE_COUNT; ++edge_index)
            {
                const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                    mesh, chain_edges[strip_index][edge_index]);
                const henka_authoring_edge* snapshot =
                    &chain_edge_snapshots[strip_index][edge_index];
                if (edge == NULL || edge->id != snapshot->id ||
                    memcmp(edge->vertices, snapshot->vertices, sizeof(edge->vertices)) != 0 ||
                    memcmp(edge->faces, snapshot->faces, sizeof(edge->faces)) != 0 ||
                    edge->face_count != snapshot->face_count ||
                    edge->hard != snapshot->hard || edge->seam != snapshot->seam ||
                    edge->active != snapshot->active)
                {
                    goto cleanup;
                }
            }
        }
    }

    bridge_result = henka_authoring_mesh_bridge_boundary_edge_chains(
        mesh,
        chain_edges[0], EDGE_COUNT,
        chain_edges[1], EDGE_COUNT,
        &first_bridge_face,
        &report);
    if (bridge_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "33-edge boundary-chain bridge was rejected: result=%d\n",
            (int)bridge_result);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_faces != EDGE_COUNT ||
        first_bridge_face == HENKA_AUTHORING_INVALID_ID ||
        after.vertices != before.vertices || after.faces != before.faces + EDGE_COUNT ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("boundary edge-chain bridge with 33 edges");
}

static int test_boundary_edge_chain_bridge_large_batch_scales(void)
{
    enum { EDGE_COUNT = 4096U, VERTEX_COUNT = EDGE_COUNT + 1U, STRIP_COUNT = 2U };
    const henka_authoring_mesh_desc desc = {
        STRIP_COUNT * VERTEX_COUNT * 2U,
        EDGE_COUNT * 8U,
        EDGE_COUNT * 4U,
        8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id* lower = NULL;
    henka_authoring_vertex_id* upper = NULL;
    henka_authoring_edge_id* chain_edges = NULL;
    henka_authoring_face_id first_bridge_face = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result bridge_result = HENKA_ERROR_UNKNOWN;
    clock_t start;
    clock_t finish;
    size_t strip;
    size_t index;
    int result = 0;

    lower = (henka_authoring_vertex_id*)henka_malloc(
        STRIP_COUNT * VERTEX_COUNT * sizeof(*lower));
    upper = (henka_authoring_vertex_id*)henka_malloc(
        STRIP_COUNT * VERTEX_COUNT * sizeof(*upper));
    chain_edges = (henka_authoring_edge_id*)henka_malloc(
        STRIP_COUNT * EDGE_COUNT * sizeof(*chain_edges));
    if (lower == NULL || upper == NULL || chain_edges == NULL ||
        henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (strip = 0U; strip < STRIP_COUNT; ++strip)
    {
        const float y = (float)strip * 3.0f;
        for (index = 0U; index < VERTEX_COUNT; ++index)
        {
            const float x = (float)index;
            const size_t vertex_index = strip * VERTEX_COUNT + index;
            if (henka_authoring_mesh_add_vertex(
                    mesh, (henka_vec3){x, y, 0.0f}, (henka_vec2){x, 0.0f}, 6U,
                    &lower[vertex_index]) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_vertex(
                    mesh, (henka_vec3){x, y, 1.0f}, (henka_vec2){x, 1.0f}, 6U,
                    &upper[vertex_index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        for (index = 0U; index < EDGE_COUNT; ++index)
        {
            const size_t first_vertex_index = strip * VERTEX_COUNT + index;
            const henka_authoring_vertex_id face_vertices[4] = {
                lower[first_vertex_index], lower[first_vertex_index + 1U],
                upper[first_vertex_index + 1U], upper[first_vertex_index]};
            henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
            const henka_authoring_face* face;
            if (henka_authoring_mesh_add_face(
                    mesh, face_vertices, 4U, 6U, true, &face_id) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            face = henka_authoring_mesh_get_face(mesh, face_id);
            if (face == NULL || face->corner_count != 4U)
            {
                goto cleanup;
            }
            chain_edges[strip * EDGE_COUNT + index] = face->edges[0];
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != STRIP_COUNT * VERTEX_COUNT * 2U ||
        before.faces != STRIP_COUNT * EDGE_COUNT || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    start = clock();
    if (start == (clock_t)-1)
    {
        goto cleanup;
    }
    bridge_result = henka_authoring_mesh_bridge_boundary_edge_chains(
        mesh, chain_edges, EDGE_COUNT,
        chain_edges + EDGE_COUNT, EDGE_COUNT,
        &first_bridge_face, &report);
    finish = clock();
    if (bridge_result != HENKA_SUCCESS || finish == (clock_t)-1 || finish < start)
    {
        (void)fprintf(stderr, "large boundary-chain bridge returned %d\n",
            (int)bridge_result);
        goto cleanup;
    }
    {
        const double elapsed_seconds =
            (double)(finish - start) / (double)CLOCKS_PER_SEC;
        (void)fprintf(stderr,
            "4096-edge boundary-chain bridge CPU seconds: %.3f\n", elapsed_seconds);
        if (elapsed_seconds > 4.0)
        {
            (void)fprintf(stderr,
                "4096-edge boundary-chain bridge exceeded 4 CPU seconds\n");
            goto cleanup;
        }
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_faces != EDGE_COUNT ||
        first_bridge_face == HENKA_AUTHORING_INVALID_ID ||
        after.vertices != before.vertices || after.faces != before.faces + EDGE_COUNT ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    henka_free(chain_edges);
    henka_free(upper);
    henka_free(lower);
    return result ? 1 : fail("large boundary edge-chain bridge scaling");
}

static int test_boundary_edge_chain_bridge_supports_configured_large_faces(void)
{
    enum { CORNER_COUNT = 40U };
    const henka_authoring_mesh_desc desc = {80U, 256U, 64U, CORNER_COUNT};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id face_vertices[2][CORNER_COUNT];
    henka_authoring_edge_id boundary_edges[2][CORNER_COUNT];
    henka_authoring_face_id first_bridge_face = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result bridge_result = HENKA_ERROR_UNKNOWN;
    size_t ring;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (ring = 0U; ring < 2U; ++ring)
    {
        const float phase = ring == 0U ? 0.0f : 0.25f;
        const float z = ring == 0U ? 0.0f : 2.0f;
        for (index = 0U; index < CORNER_COUNT; ++index)
        {
            const float angle = 6.2831853071795864769f *
                ((float)index + phase) / (float)CORNER_COUNT;
            if (henka_authoring_mesh_add_vertex(
                    mesh,
                    (henka_vec3){cosf(angle), sinf(angle), z},
                    (henka_vec2){0.0f, 0.0f},
                    6U,
                    &face_vertices[ring][index]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        {
            henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
            const henka_authoring_face* face;
            if (henka_authoring_mesh_add_face(
                    mesh, face_vertices[ring], CORNER_COUNT, 6U, true, &face_id) !=
                HENKA_SUCCESS)
            {
                goto cleanup;
            }
            face = henka_authoring_mesh_get_face(mesh, face_id);
            if (face == NULL || face->corner_count != CORNER_COUNT)
            {
                goto cleanup;
            }
            memcpy(boundary_edges[ring], face->edges, sizeof(boundary_edges[ring]));
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 80U || before.faces != 2U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    bridge_result = henka_authoring_mesh_bridge_boundary_edge_chains(
        mesh,
        boundary_edges[0], CORNER_COUNT,
        boundary_edges[1], CORNER_COUNT,
        &first_bridge_face,
        &report);
    if (bridge_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "40-corner configured face boundary bridge was rejected: result=%d\n",
            (int)bridge_result);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed || report.created_faces != CORNER_COUNT ||
        first_bridge_face == HENKA_AUTHORING_INVALID_ID ||
        after.vertices != before.vertices || after.faces != before.faces + CORNER_COUNT ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("boundary edge-chain bridge with configured 40-corner faces");
}

static int test_closed_boundary_loop_bridge_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    const henka_vec3 positions[16] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 1.0f},
        {1.0f, 1.0f, 1.0f}, {0.0f, 1.0f, 1.0f},
        {0.0f, 3.0f, 0.0f}, {1.0f, 3.0f, 0.0f}, {1.0f, 4.0f, 0.0f},
        {0.0f, 4.0f, 0.0f}, {0.0f, 3.0f, 1.0f}, {1.0f, 3.0f, 1.0f},
        {1.0f, 4.0f, 1.0f}, {0.0f, 4.0f, 1.0f}};
    const henka_authoring_vertex_id face_vertices[10][4] = {
        {1U, 4U, 3U, 2U}, {5U, 6U, 7U, 8U},
        {1U, 5U, 8U, 4U}, {2U, 3U, 7U, 6U},
        {1U, 2U, 6U, 5U},
        {9U, 12U, 11U, 10U}, {13U, 14U, 15U, 16U},
        {9U, 13U, 16U, 12U}, {10U, 11U, 15U, 14U},
        {9U, 10U, 14U, 13U}};
    const henka_authoring_vertex_id loop_vertices[2][4] = {
        {4U, 8U, 7U, 3U}, {12U, 16U, 15U, 11U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id loop_edges[2][4] = {
        {HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
         HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID},
        {HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
         HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID}};
    henka_authoring_face_id bridge_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_result bridge_result;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    size_t loop_index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 16U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.25f * (float)index, 0.5f},
                6U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 10U; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices[index], 4U, 6U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < desc.max_edges; ++index)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, index, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge == NULL || edge->face_count != 1U)
        {
            continue;
        }
        for (loop_index = 0U; loop_index < 2U; ++loop_index)
        {
            size_t edge_index;
            for (edge_index = 0U; edge_index < 4U; ++edge_index)
            {
                const henka_authoring_vertex_id first = loop_vertices[loop_index][edge_index];
                const henka_authoring_vertex_id second =
                    loop_vertices[loop_index][(edge_index + 1U) % 4U];
                if ((edge->vertices[0] == first && edge->vertices[1] == second) ||
                    (edge->vertices[0] == second && edge->vertices[1] == first))
                {
                    loop_edges[loop_index][edge_index] = edge_id;
                }
            }
        }
    }
    for (loop_index = 0U; loop_index < 2U; ++loop_index)
    {
        for (index = 0U; index < 4U; ++index)
        {
            if (loop_edges[loop_index][index] == HENKA_AUTHORING_INVALID_ID)
            {
                goto cleanup;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    bridge_result = !henka_authoring_mesh_validate(mesh)
        ? HENKA_ERROR_INVALID_ARGUMENT
        : henka_authoring_mesh_bridge_boundary_edge_chains(
            mesh, loop_edges[0], 4U, loop_edges[1], 4U,
            &bridge_face_id, &report);
    if (bridge_result != HENKA_SUCCESS ||
        !report.changed || report.created_faces != 4U ||
        report.created_edges != 4U || bridge_face_id == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices || after.edges != before.edges + 4U ||
        after.faces != before.faces + 4U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (loop_index = 0U; loop_index < 2U; ++loop_index)
    {
        for (index = 0U; index < 4U; ++index)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                mesh, loop_edges[loop_index][index]);
            if (edge == NULL || edge->face_count != 2U)
            {
                goto cleanup;
            }
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional closed boundary loop bridge");
}

static int test_boundary_edge_chain_pair_batch_bridge_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id selected_edges[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id odd_edges[3];
    henka_authoring_face_id bridge_faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    size_t bridge_face_count = 0U;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        const float x = (float)index * 3.0f;
        const henka_authoring_vertex_id vertices[4] = {
            (henka_authoring_vertex_id)(index * 4U + 1U),
            (henka_authoring_vertex_id)(index * 4U + 2U),
            (henka_authoring_vertex_id)(index * 4U + 3U),
            (henka_authoring_vertex_id)(index * 4U + 4U)};
        const henka_vec3 positions[4] = {
            {x, 0.0f, 0.0f}, {x + 1.0f, 0.0f, 0.0f},
            {x + 1.0f, 1.0f, 0.0f}, {x, 1.0f, 0.0f}};
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        size_t corner;

        for (corner = 0U; corner < 4U; ++corner)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, positions[corner],
                    (henka_vec2){positions[corner].x, positions[corner].y},
                    3U, &(henka_authoring_vertex_id){0U}) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (henka_authoring_mesh_add_face(
                mesh, vertices, 4U, 3U, true, &face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != 4U)
        {
            goto cleanup;
        }
        selected_edges[index] = face->edges[1];
    }
    before = henka_authoring_mesh_get_counts(mesh);
    odd_edges[0] = selected_edges[0];
    odd_edges[1] = selected_edges[1];
    odd_edges[2] = selected_edges[2];
    if (henka_authoring_mesh_bridge_boundary_edge_chain_pairs(
            mesh, odd_edges, 3U, bridge_faces, 2U, &bridge_face_count, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    rejected = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &rejected, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    bridge_face_count = 0U;
    if (henka_authoring_mesh_bridge_boundary_edge_chain_pairs(
            mesh, selected_edges, 4U, bridge_faces, 1U, &bridge_face_count, &report) != HENKA_ERROR_LIMIT ||
        report.changed || bridge_face_count != 0U)
    {
        goto cleanup;
    }
    rejected = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &rejected, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    report = (henka_authoring_modeling_report){0};
    bridge_face_count = 0U;
    if (henka_authoring_mesh_bridge_boundary_edge_chain_pairs(
            mesh, selected_edges, 4U, bridge_faces, 2U, &bridge_face_count, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_faces != 2U || report.created_edges != 4U ||
        bridge_face_count != 2U ||
        bridge_faces[0] == HENKA_AUTHORING_INVALID_ID ||
        bridge_faces[1] == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices || after.edges != before.edges + 4U ||
        after.faces != before.faces + 2U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, selected_edges[index]);
        if (edge == NULL || edge->face_count != 2U)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional boundary edge-chain pair batch bridge");
}

static int test_boundary_loop_fill_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id hole_edges[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id removed_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id filled_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_face* removed_face;
    const henka_authoring_face* filled_face;
    size_t corner;
    int result = 0;

    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    removed_face = henka_authoring_mesh_get_face(mesh, 1U);
    if (removed_face == NULL || removed_face->corner_count != 4U)
    {
        goto cleanup;
    }
    removed_face_id = removed_face->id;
    for (corner = 0U; corner < 4U; ++corner)
    {
        hole_edges[corner] = removed_face->edges[corner];
    }
    if (henka_authoring_mesh_remove_face(mesh, removed_face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_validate(mesh) == false)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 8U || before.edges != 12U || before.faces != 5U ||
        henka_authoring_mesh_fill_boundary_loop(
            mesh, hole_edges, 4U, &filled_face_id, &report) != HENKA_SUCCESS ||
        !report.changed || report.created_vertices != 0U || report.created_edges != 0U ||
        report.created_faces != 1U || report.removed_vertices != 0U ||
        report.removed_edges != 0U || report.removed_faces != 0U ||
        report.primary_face_id != filled_face_id)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    filled_face = henka_authoring_mesh_get_face(mesh, filled_face_id);
    if (after.vertices != 8U || after.edges != 12U || after.faces != 6U ||
        filled_face == NULL || filled_face->corner_count != 4U ||
        filled_face->material_region != 0U || filled_face->smooth ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (corner = 0U; corner < 4U; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, hole_edges[corner]);
        if (edge == NULL || edge->face_count != 2U ||
            !isfinite(filled_face->uvs[corner].x) ||
            !isfinite(filled_face->uvs[corner].y))
        {
            goto cleanup;
        }
    }
    before = after;
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_fill_boundary_loop(
            mesh, hole_edges, 4U, &filled_face_id, &report) == HENKA_SUCCESS ||
        report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &after, sizeof(before)) != 0 ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional boundary loop fill");
}

static int test_large_boundary_loop_fill_operation(void)
{
    enum { SEGMENTS = 40 };
    const henka_authoring_mesh_desc desc = {81U, 160U, 64U, 48U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id outer_vertices[SEGMENTS];
    henka_authoring_vertex_id inner_vertices[SEGMENTS];
    henka_authoring_edge_id hole_edges[SEGMENTS];
    henka_authoring_vertex_id reference_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id filled_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result fill_result;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < SEGMENTS; ++index)
    {
        const float angle = 6.2831853071795864769f * (float)index /
            (float)SEGMENTS;
        const henka_vec3 outer = {2.0f * cosf(angle), 2.0f * sinf(angle), 0.0f};
        const henka_vec3 inner = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, outer, (henka_vec2){outer.x, outer.y}, 7U,
                &outer_vertices[index]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh, inner, (henka_vec2){inner.x, inner.y}, 7U,
                &inner_vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < SEGMENTS; ++index)
    {
        const size_t next = (index + 1U) % SEGMENTS;
        const henka_authoring_vertex_id quad[4] = {
            outer_vertices[index], outer_vertices[next],
            inner_vertices[next], inner_vertices[index]};
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_add_face(
                mesh, quad, 4U, 7U, true, &face_id) != HENKA_SUCCESS ||
            (face = henka_authoring_mesh_get_face(mesh, face_id)) == NULL)
        {
            goto cleanup;
        }
        hole_edges[index] = face->edges[2];
    }
    if (henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 1.0f},
            (henka_vec2){0.0f, 0.0f}, 7U, &reference_vertex) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices != 81U || before.edges != 120U || before.faces != SEGMENTS)
    {
        goto cleanup;
    }
    fill_result = henka_authoring_mesh_fill_boundary_loop(
        mesh, hole_edges, SEGMENTS, &filled_face_id, &report);
    if (fill_result != HENKA_SUCCESS)
    {
        (void)fprintf(stderr,
            "boundary fill rejected a valid %u-edge manifold hole: result=%d\n",
            (unsigned)SEGMENTS, (int)fill_result);
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_face* filled_face =
            henka_authoring_mesh_get_face(mesh, filled_face_id);
        if (!report.changed || report.created_faces != 1U ||
            report.created_edges != 0U || report.created_vertices != 0U ||
            after.vertices != before.vertices || after.edges != before.edges ||
            after.faces != before.faces + 1U || filled_face == NULL ||
            filled_face->corner_count != SEGMENTS ||
            filled_face->material_region != 7U || !filled_face->smooth ||
            henka_authoring_mesh_get_vertex(mesh, reference_vertex) == NULL ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        for (index = 0U; index < SEGMENTS; ++index)
        {
            const henka_authoring_edge* edge =
                henka_authoring_mesh_get_edge(mesh, hole_edges[index]);
            if (edge == NULL || edge->face_count != 2U ||
                !isfinite(filled_face->uvs[index].x) ||
                !isfinite(filled_face->uvs[index].y))
            {
                goto cleanup;
            }
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("large manifold boundary loop fill");
}

static int test_boundary_loop_batch_fill_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id hole_edges[8] = {0};
    henka_authoring_edge_id duplicate_edges[8] = {0};
    henka_authoring_face_id filled_faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id rejected_faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id capacity_face[1] = {HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    const henka_authoring_face* first_hole;
    const henka_authoring_face* second_hole;
    size_t corner;
    size_t filled_count = 0U;
    int result = 0;

    if (henka_authoring_mesh_create_box(&desc, 2.0f, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    first_hole = henka_authoring_mesh_get_face(mesh, 1U);
    second_hole = henka_authoring_mesh_get_face(mesh, 2U);
    if (first_hole == NULL || second_hole == NULL ||
        first_hole->corner_count != 4U || second_hole->corner_count != 4U)
    {
        goto cleanup;
    }
    for (corner = 0U; corner < 4U; ++corner)
    {
        hole_edges[corner] = first_hole->edges[corner];
        hole_edges[corner + 4U] = second_hole->edges[corner];
    }
    if (henka_authoring_mesh_remove_face(mesh, first_hole->id) != HENKA_SUCCESS ||
        henka_authoring_mesh_remove_face(mesh, second_hole->id) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    memcpy(duplicate_edges, hole_edges, sizeof(hole_edges));
    duplicate_edges[7] = duplicate_edges[0];
    {
        const henka_result duplicate_result = henka_authoring_mesh_fill_boundary_loops(
            mesh, duplicate_edges, 8U, rejected_faces, 2U, &filled_count, &report);
        if (duplicate_result != HENKA_ERROR_INVALID_ARGUMENT || filled_count != 0U ||
            report.changed || rejected_faces[0] != HENKA_AUTHORING_INVALID_ID ||
            rejected_faces[1] != HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
    }
    rejected = henka_authoring_mesh_get_counts(mesh);
    if (memcmp(&before, &rejected, sizeof(before)) != 0)
    {
        goto cleanup;
    }
    filled_count = 0U;
    report = (henka_authoring_modeling_report){0};
    {
        const henka_result capacity_result = henka_authoring_mesh_fill_boundary_loops(
            mesh, hole_edges, 8U, capacity_face, 1U, &filled_count, &report);
        if (capacity_result != HENKA_ERROR_LIMIT || filled_count != 0U || report.changed ||
            capacity_face[0] != HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
    }
    filled_count = 0U;
    report = (henka_authoring_modeling_report){0};
    {
        const henka_result success_result = henka_authoring_mesh_fill_boundary_loops(
            mesh, hole_edges, 8U, filled_faces, 2U, &filled_count, &report);
        if (success_result != HENKA_SUCCESS || filled_count != 2U || !report.changed ||
            report.created_faces != 2U || report.created_edges != 0U ||
            filled_faces[0] == HENKA_AUTHORING_INVALID_ID ||
            filled_faces[1] == HENKA_AUTHORING_INVALID_ID ||
            filled_faces[0] == filled_faces[1])
        {
            goto cleanup;
        }
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices || after.edges != before.edges ||
        after.faces != before.faces + 2U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (corner = 0U; corner < 8U; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, hole_edges[corner]);
        if (edge == NULL || edge->face_count != 2U)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("transactional boundary loop batch fill");
}

static int test_logical_identity_reuse_and_history(void)
{
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh_history* history = NULL;
    henka_authoring_vertex_id first_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id vertices[3];
    henka_authoring_face_id first_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id second_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id branch_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id retired_edge_id = HENKA_AUTHORING_INVALID_ID;
    int result = 0;

    {
        const henka_authoring_mesh_desc desc = {1U, 1U, 1U, 3U};
        if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){0.0f, 0.0f, 0.0f},
                (henka_vec2){0.0f, 0.0f},
                0U,
                &first_vertex_id) != HENKA_SUCCESS ||
            first_vertex_id == 0U ||
            henka_authoring_mesh_remove_vertex(mesh, first_vertex_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){1.0f, 0.0f, 0.0f},
                (henka_vec2){1.0f, 0.0f},
                0U,
                &second_vertex_id) != HENKA_SUCCESS ||
            second_vertex_id == first_vertex_id ||
            henka_authoring_mesh_get_vertex(mesh, first_vertex_id) != NULL ||
            henka_authoring_mesh_get_vertex(mesh, second_vertex_id) == NULL ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        henka_authoring_mesh_destroy(mesh);
        mesh = NULL;
    }

    {
        const henka_authoring_mesh_desc desc = {3U, 3U, 1U, 3U};
        const henka_authoring_face* first_face;
        const henka_authoring_face* second_face;
        if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){0.0f, 0.0f, 0.0f},
                (henka_vec2){0.0f, 0.0f},
                0U,
                &vertices[0]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){1.0f, 0.0f, 0.0f},
                (henka_vec2){1.0f, 0.0f},
                0U,
                &vertices[1]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){0.0f, 1.0f, 0.0f},
                (henka_vec2){0.0f, 1.0f},
                0U,
                &vertices[2]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_face(
                mesh,
                vertices,
                3U,
                0U,
                false,
                &first_face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        first_face = henka_authoring_mesh_get_face(mesh, first_face_id);
        if (first_face == NULL)
        {
            goto cleanup;
        }
        retired_edge_id = first_face->edges[0];
        if (henka_authoring_mesh_remove_face(mesh, first_face_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face(mesh, first_face_id) != NULL ||
            henka_authoring_mesh_get_edge(mesh, retired_edge_id) != NULL ||
            henka_authoring_mesh_add_face(
                mesh,
                vertices,
                3U,
                0U,
                false,
                &second_face_id) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        second_face = henka_authoring_mesh_get_face(mesh, second_face_id);
        if (second_face == NULL || second_face_id == first_face_id ||
            second_face->edges[0] == retired_edge_id ||
            henka_authoring_mesh_get_edge(mesh, retired_edge_id) != NULL ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        henka_authoring_mesh_destroy(mesh);
        mesh = NULL;
    }

    {
        const henka_authoring_mesh_desc desc = {3U, 3U, 1U, 3U};
        if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){0.0f, 0.0f, 0.0f},
                (henka_vec2){0.0f, 0.0f},
                0U,
                &vertices[0]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){1.0f, 0.0f, 0.0f},
                (henka_vec2){1.0f, 0.0f},
                0U,
                &vertices[1]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){0.0f, 1.0f, 0.0f},
                (henka_vec2){0.0f, 1.0f},
                0U,
                &vertices[2]) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_face(
                mesh,
                vertices,
                3U,
                0U,
                false,
                &first_face_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_history_create(mesh, 8U, &history) != HENKA_SUCCESS ||
            henka_authoring_mesh_remove_face(mesh, first_face_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_history_checkpoint(history, mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_face(
                mesh,
                vertices,
                3U,
                0U,
                false,
                &second_face_id) != HENKA_SUCCESS ||
            second_face_id == first_face_id ||
            henka_authoring_mesh_history_checkpoint(history, mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_history_undo(history, mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face(mesh, second_face_id) != NULL ||
            !henka_authoring_mesh_history_can_redo(history) ||
            henka_authoring_mesh_history_redo(history, mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face(mesh, second_face_id) == NULL ||
            henka_authoring_mesh_history_undo(history, mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_face(
                mesh,
                vertices,
                3U,
                0U,
                false,
                &branch_face_id) != HENKA_SUCCESS ||
            branch_face_id == first_face_id || branch_face_id == second_face_id ||
            henka_authoring_mesh_history_checkpoint(history, mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_history_can_redo(history) ||
            henka_authoring_mesh_get_face(mesh, second_face_id) != NULL ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
        henka_authoring_mesh_history_destroy(history);
        history = NULL;
        henka_authoring_mesh_destroy(mesh);
        mesh = NULL;
    }

    {
        const henka_authoring_mesh_desc desc = {8U, 12U, 4U, 4U};
        size_t iteration;
        if (henka_authoring_mesh_create_plane(&desc, 1.0f, 1.0f, &mesh) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face(mesh, 1U) == NULL)
        {
            goto cleanup;
        }
        for (iteration = 0U; iteration < 32U; ++iteration)
        {
            henka_authoring_face_id duplicate_face_id;
            henka_authoring_vertex_id duplicate_vertices[4];
            const henka_authoring_face* duplicate_face;
            henka_authoring_modeling_report report;
            size_t duplicate_corner_count;
            size_t corner;
            if (henka_authoring_mesh_duplicate_face(
                    mesh,
                    1U,
                    (henka_vec3){(float)iteration * 0.01f, 0.0f, 0.0f},
                    &duplicate_face_id) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            duplicate_face = henka_authoring_mesh_get_face(mesh, duplicate_face_id);
            if (duplicate_face == NULL || duplicate_face->corner_count > 4U)
            {
                goto cleanup;
            }
            duplicate_corner_count = duplicate_face->corner_count;
            for (corner = 0U; corner < duplicate_corner_count; ++corner)
            {
                duplicate_vertices[corner] = duplicate_face->vertices[corner];
            }
            if (henka_authoring_mesh_remove_face(mesh, duplicate_face_id) != HENKA_SUCCESS ||
                henka_authoring_mesh_delete_vertices(
                    mesh,
                    duplicate_vertices,
                    duplicate_corner_count,
                    &report) != HENKA_SUCCESS ||
                henka_authoring_mesh_get_counts(mesh).vertices != 4U ||
                henka_authoring_mesh_get_counts(mesh).faces != 1U ||
                !henka_authoring_mesh_validate(mesh))
            {
                goto cleanup;
            }
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_history_destroy(history);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("logical identity reuse/history/churn");
}

static int test_persistence_versions_and_malformed(void)
{
    const char* path = "build/test_tmp/authoring_nested/authoring_mesh_versions.bin";
    const henka_authoring_mesh_desc desc = {3U, 3U, 1U, 3U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* source = NULL;
    henka_authoring_vertex_id current_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id source_id;
    const henka_authoring_vertex* vertex;
    FILE* file;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh,
            (henka_vec3){9.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f},
            0U,
            &current_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_create(&desc, &source) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            source,
            (henka_vec3){1.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f},
            0U,
            &source_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            source,
            (henka_vec3){2.0f, 0.0f, 0.0f},
            (henka_vec2){1.0f, 0.0f},
            0U,
            &source_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_save_file(source, path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(source);
    source = NULL;

    file = test_open_file(path, "rb+");
    if (file == NULL)
    {
        goto cleanup;
    }
    if (fseek(file, 76L, SEEK_SET) != 0 || !test_write_u32(file, 1U))
    {
        fclose(file);
        goto cleanup;
    }
    if (fclose(file) != 0)
    {
        goto cleanup;
    }
    {
        const henka_result duplicate_result = henka_authoring_mesh_load_file(mesh, path);
        vertex = henka_authoring_mesh_get_vertex(mesh, current_id);
        if (duplicate_result == HENKA_SUCCESS || henka_authoring_mesh_get_counts(mesh).vertices != 1U ||
            vertex == NULL || fabsf(vertex->position.x - 9.0f) > 0.0001f)
        {
            goto cleanup;
        }
    }

    if (!test_write_legacy_fixture(path, 2U))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_load_file(mesh, path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (!henka_authoring_mesh_validate(mesh) ||
        henka_authoring_mesh_get_counts(mesh).vertices != 3U ||
        henka_authoring_mesh_get_counts(mesh).edges != 3U ||
        henka_authoring_mesh_get_counts(mesh).faces != 1U ||
        henka_authoring_mesh_get_vertex(mesh, 3U) == NULL)
    {
        goto cleanup;
    }
    if (!test_write_legacy_fixture(path, 3U))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_load_file(mesh, path) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }

    if (henka_authoring_mesh_save_file(mesh, path) != HENKA_SUCCESS ||
        !test_append_byte(path, 0xa5U) ||
        henka_authoring_mesh_set_vertex_position(mesh, 1U, (henka_vec3){8.0f, 0.0f, 0.0f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_load_file(mesh, path) == HENKA_SUCCESS ||
        (vertex = henka_authoring_mesh_get_vertex(mesh, 1U)) == NULL ||
        fabsf(vertex->position.x - 8.0f) > 0.0001f)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    remove(path);
    henka_authoring_mesh_destroy(source);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("persistence versions/malformed transaction");
}

static int test_loose_component_representation_and_persistence(void)
{
    const char* path = "build/test_tmp/authoring_loose_components.hams";
    henka_authoring_mesh_desc desc = henka_authoring_mesh_desc_default();
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* loaded = NULL;
    henka_authoring_vertex_id first_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id extra_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id loaded_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id loaded_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts counts;
    int result = 0;

    desc.max_vertices = 4U;
    desc.max_edges = 4U;
    desc.max_faces = 2U;
    desc.max_face_corners = 4U;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh,
            (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f},
            0U,
            &first_vertex) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh,
            (henka_vec3){1.0f, 0.0f, 0.0f},
            (henka_vec2){1.0f, 0.0f},
            0U,
            &second_vertex) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_add_edge(
            mesh, first_vertex, second_vertex, true, &edge_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    counts = henka_authoring_mesh_get_counts(mesh);
    if (!henka_authoring_mesh_validate(mesh) || counts.vertices != 2U ||
        counts.edges != 1U || counts.faces != 0U ||
        henka_authoring_mesh_get_edge(mesh, edge_id) == NULL ||
        !henka_authoring_mesh_get_edge(mesh, edge_id)->hard ||
        henka_authoring_mesh_get_edge_face_count(mesh, edge_id) != 0U ||
        henka_authoring_mesh_edge_is_boundary(mesh, edge_id) ||
        henka_authoring_mesh_remove_vertex(mesh, first_vertex) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_add_edge(
            mesh, first_vertex, second_vertex, false, &loaded_edge_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_add_edge(
            mesh, first_vertex, first_vertex, false, &loaded_edge_id) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_add_edge(
            mesh, first_vertex, 999U, false, &loaded_edge_id) !=
            HENKA_ERROR_INVALID_ARGUMENT)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_save_file(mesh, path) != HENKA_SUCCESS ||
        henka_authoring_mesh_load_file_new(path, &loaded) != HENKA_SUCCESS ||
        loaded == NULL || !henka_authoring_mesh_validate(loaded) ||
        henka_authoring_mesh_get_counts(loaded).vertices != 2U ||
        henka_authoring_mesh_get_counts(loaded).edges != 1U ||
        henka_authoring_mesh_get_counts(loaded).faces != 0U ||
        test_find_edge_between_vertices(
            loaded, first_vertex, second_vertex, &loaded_edge_id) !=
            HENKA_SUCCESS ||
        henka_authoring_mesh_get_edge_face_count(loaded, loaded_edge_id) != 0U ||
        henka_authoring_mesh_add_vertex(
            loaded,
            (henka_vec3){2.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f},
            0U,
            &extra_vertex) != HENKA_SUCCESS ||
        extra_vertex <= second_vertex ||
        henka_authoring_mesh_add_face(
            loaded,
            (const henka_authoring_vertex_id[]){
                first_vertex, second_vertex, extra_vertex},
            3U,
            0U,
            false,
            &loaded_face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_edge_face_count(loaded, loaded_edge_id) != 1U ||
        !henka_authoring_mesh_validate(loaded) ||
        henka_authoring_mesh_remove_face(loaded, loaded_face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_edge(loaded, loaded_edge_id) != NULL ||
        !henka_authoring_mesh_validate(loaded))
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_remove_edge(mesh, edge_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_edge(mesh, edge_id) != NULL ||
        !henka_authoring_mesh_validate(mesh) ||
        henka_authoring_mesh_remove_vertex(mesh, first_vertex) != HENKA_SUCCESS ||
        henka_authoring_mesh_remove_vertex(mesh, second_vertex) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(mesh).vertices != 0U ||
        henka_authoring_mesh_get_counts(mesh).edges != 0U ||
        henka_authoring_mesh_get_counts(mesh).faces != 0U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    remove(path);
    henka_authoring_mesh_destroy(loaded);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("loose component representation/persistence");
}

static int test_hams_loose_topology_versioning(void)
{
    const char* path = "build/test_tmp/authoring_hams_loose_versioning.hams";
    const henka_authoring_mesh_desc desc = {4U, 4U, 1U, 4U};
    henka_authoring_mesh* destination = NULL;
    henka_authoring_mesh* surface = NULL;
    henka_authoring_mesh* loose = NULL;
    henka_authoring_mesh* loaded = NULL;
    henka_authoring_vertex_id destination_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id surface_vertices[4] = {0U, 0U, 0U, 0U};
    henka_authoring_vertex_id loose_first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id loose_second = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id loose_isolated = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id loose_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id surface_face = HENKA_AUTHORING_INVALID_ID;
    uint32_t region_slot = HENKA_AUTHORING_INVALID_ID;
    FILE* file = NULL;
    unsigned char header[8] = {0U};
    const henka_authoring_vertex* vertex;
    const char* stage = "create";
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &destination) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            destination,
            (henka_vec3){42.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f},
            0U,
            &destination_vertex) != HENKA_SUCCESS ||
        henka_authoring_mesh_create(&desc, &surface) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    stage = "surface construction and v4 load";
    for (size_t index = 0U; index < 4U; ++index)
    {
        const henka_vec3 positions[4] = {
            {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
            {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};
        const henka_vec2 uvs[4] = {
            {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
        if (henka_authoring_mesh_add_vertex(
                surface, positions[index], uvs[index], 0U,
                &surface_vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            surface, surface_vertices, 4U, 0U, true, &surface_face) != HENKA_SUCCESS)
    {
        stage = "surface face";
        goto cleanup;
    }
    if (!test_write_hams_v4_surface_fixture(path))
    {
        stage = "surface save";
        goto cleanup;
    }
    if (henka_authoring_mesh_load_file(destination, path) != HENKA_SUCCESS)
    {
        stage = "surface v4 load result";
        goto cleanup;
    }
    if (henka_authoring_mesh_get_counts(destination).faces != 1U ||
        !henka_authoring_mesh_validate(destination))
    {
        stage = "surface v4 load state";
        goto cleanup;
    }

    stage = "v6 surface compatibility save";
    if (henka_authoring_mesh_save_file(surface, path) != HENKA_SUCCESS ||
        !test_remove_hams_default_material_footer(path) ||
        !test_patch_hams_version(path, 6U) ||
        henka_authoring_mesh_load_file(destination, path) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(destination).faces != 1U ||
        !henka_authoring_mesh_validate(destination))
    {
        goto cleanup;
    }

    stage = "v5 loose fixture";
    if (!test_write_hams_v5_loose_fixture(path) ||
        henka_authoring_mesh_load_file_new(path, &loaded) != HENKA_SUCCESS ||
        loaded == NULL ||
        henka_authoring_mesh_get_edge_face_count(loaded, 1U) != 0U ||
        henka_authoring_mesh_edge_is_seam(loaded, 1U) ||
        henka_authoring_mesh_get_vertex(loaded, 3U) == NULL ||
        fabsf(henka_authoring_mesh_get_vertex(loaded, 3U)->position.x - 8.0f) > 0.0001f ||
        !henka_authoring_mesh_validate(loaded))
    {
        goto cleanup;
    }
    henka_authoring_mesh_destroy(loaded);
    loaded = NULL;

    stage = "loose construction";
    if (henka_authoring_mesh_create(&desc, &loose) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            loose,
            (henka_vec3){2.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f},
            7U,
            &loose_first) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            loose,
            (henka_vec3){3.0f, 0.0f, 0.0f},
            (henka_vec2){1.0f, 0.0f},
            7U,
            &loose_second) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            loose,
            (henka_vec3){8.0f, 0.0f, 0.0f},
            (henka_vec2){0.5f, 0.5f},
            9U,
            &loose_isolated) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(
            loose, loose_first, loose_second, true, &loose_edge) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(loose, loose_edge, true) != HENKA_SUCCESS ||
        henka_authoring_mesh_save_file(loose, path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    stage = "v8 header";
    file = test_open_file(path, "rb");
    if (file == NULL || fread(header, sizeof(header), 1U, file) != 1U ||
        memcmp(header, "HAMS\x08\0\0\0", sizeof(header)) != 0)
    {
        if (file != NULL) fclose(file);
        file = NULL;
        goto cleanup;
    }
    if (fclose(file) != 0)
    {
        file = NULL;
        goto cleanup;
    }
    file = NULL;
    stage = "v8 loose load";
    if (henka_authoring_mesh_load_file_new(path, &loaded) != HENKA_SUCCESS ||
        loaded == NULL ||
        henka_authoring_mesh_get_edge_face_count(loaded, loose_edge) != 0U ||
        !henka_authoring_mesh_edge_is_seam(loaded, loose_edge) ||
        henka_authoring_mesh_get_vertex(loaded, loose_first) == NULL ||
        henka_authoring_mesh_get_vertex(loaded, loose_isolated) == NULL ||
        fabsf(henka_authoring_mesh_get_vertex(loaded, loose_isolated)->position.x - 8.0f) > 0.0001f ||
        !henka_authoring_mesh_validate(loaded) ||
        henka_authoring_mesh_add_vertex(
            loaded,
            (henka_vec3){4.0f, 0.0f, 0.0f},
            (henka_vec2){2.0f, 0.0f},
            7U,
            &destination_vertex) != HENKA_SUCCESS ||
        destination_vertex <= loose_second)
    {
        goto cleanup;
    }

    stage = "v7 material-binding compatibility";
    henka_authoring_mesh_destroy(loaded);
    loaded = NULL;
    if (!test_remove_hams_default_material_footer(path) ||
        !test_patch_hams_version(path, 7U) ||
        henka_authoring_mesh_load_file_new(path, &loaded) != HENKA_SUCCESS ||
        loaded == NULL ||
        henka_authoring_mesh_get_material_slot_count(loaded) != 1U ||
        henka_authoring_mesh_get_region_material_slot(loaded, 7U, &region_slot) != HENKA_SUCCESS ||
        region_slot != HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID ||
        henka_authoring_mesh_get_edge_face_count(loaded, loose_edge) != 0U ||
        !henka_authoring_mesh_edge_is_seam(loaded, loose_edge) ||
        !henka_authoring_mesh_validate(loaded))
    {
        goto cleanup;
    }

    stage = "v6 loose compatibility";
    henka_authoring_mesh_destroy(loaded);
    loaded = NULL;
    if (!test_patch_hams_version(path, 6U) ||
        henka_authoring_mesh_load_file_new(path, &loaded) != HENKA_SUCCESS ||
        loaded == NULL ||
        henka_authoring_mesh_get_edge_face_count(loaded, loose_edge) != 0U ||
        !henka_authoring_mesh_edge_is_seam(loaded, loose_edge) ||
        henka_authoring_mesh_get_vertex(loaded, loose_isolated) == NULL ||
        fabsf(henka_authoring_mesh_get_vertex(loaded, loose_isolated)->position.x - 8.0f) > 0.0001f ||
        !henka_authoring_mesh_validate(loaded))
    {
        goto cleanup;
    }

    stage = "v4 loose rejection";
    henka_authoring_mesh_destroy(loaded);
    loaded = NULL;
    if (!test_patch_hams_version(path, 4U) ||
        henka_authoring_mesh_load_file(destination, path) == HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(destination).faces != 1U ||
        (vertex = henka_authoring_mesh_get_vertex(destination, 1U)) == NULL ||
        fabsf(vertex->position.x - 0.0f) > 0.0001f ||
        !henka_authoring_mesh_validate(destination))
    {
        goto cleanup;
    }

    henka_authoring_mesh_destroy(loaded);
    loaded = NULL;

    stage = "malformed v5 construction";
    if (!test_write_hams_v5_loose_fixture(path) ||
        !test_patch_hams_u32_at(path, 48L + (3L * 28L) + 20L, 1U))
    {
        goto cleanup;
    }
    stage = "malformed v5 rejection";
    if (henka_authoring_mesh_load_file(destination, path) == HENKA_SUCCESS ||
        henka_authoring_mesh_get_counts(destination).faces != 1U ||
        (vertex = henka_authoring_mesh_get_vertex(destination, 1U)) == NULL ||
        fabsf(vertex->position.x - 0.0f) > 0.0001f ||
        !henka_authoring_mesh_validate(destination))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    if (file != NULL) fclose(file);
    remove(path);
    henka_authoring_mesh_destroy(loaded);
    henka_authoring_mesh_destroy(loose);
    henka_authoring_mesh_destroy(surface);
    henka_authoring_mesh_destroy(destination);
    return result ? 1 : fail(stage);
}

static int test_extreme_bounds_remain_finite(void)
{
    const henka_authoring_mesh_desc desc = {2U, 1U, 1U, 3U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id first_id;
    henka_authoring_vertex_id second_id;
    henka_vec3 center;
    henka_vec3 extents;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){-FLT_MAX, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f}, 0U, &first_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){FLT_MAX, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f}, 0U, &second_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_bounds(mesh, &center, &extents) != HENKA_SUCCESS ||
        !isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z) ||
        !isfinite(extents.x) || !isfinite(extents.y) || !isfinite(extents.z) ||
        center.x != 0.0f || extents.x != FLT_MAX)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("extreme authoring bounds");
}

static int test_save_propagates_parent_directory_errors(void)
{
    const char* path = "build/test_tmp/authoring_parent_path_error.hams";
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_desc_default();
    henka_authoring_mesh* mesh = NULL;
    henka_result save_result;

    if (henka_authoring_mesh_create_plane(&desc, 2.0f, 2.0f, &mesh) != HENKA_SUCCESS)
    {
        return fail("authoring parent-path failure setup");
    }
    henka_memory_test_fail_after(0U);
    save_result = henka_authoring_mesh_save_file(mesh, path);
    henka_memory_test_disable_failures();
    henka_authoring_mesh_destroy(mesh);
    remove(path);
    return save_result == HENKA_ERROR_OUT_OF_MEMORY
        ? 1
        : fail("authoring parent-path error propagation");
}

static int test_face_edge_split_operation(void)
{
    const henka_authoring_mesh_desc desc = {8U, 8U, 8U, 5U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[4];
    henka_authoring_vertex_id split_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id first_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id second_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts after_failure;
    const henka_authoring_face* face;
    const henka_authoring_edge* edge;
    const henka_authoring_vertex* vertex;
    size_t corner;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("face edge split setup");
    }
    if (henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f}, 3U, &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){2.0f, 0.0f, 0.0f},
            (henka_vec2){1.0f, 0.0f}, 3U, &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){2.0f, 2.0f, 0.0f},
            (henka_vec2){1.0f, 1.0f}, 3U, &vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 2.0f, 0.0f},
            (henka_vec2){0.0f, 1.0f}, 3U, &vertices[3]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh, vertices, 4U, 7U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, face_id);
    if (face == NULL)
    {
        goto cleanup;
    }
    source_edge = face->edges[0];
    if (henka_authoring_mesh_set_edge_hard(mesh, source_edge, true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, source_edge, true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_split_edge(
            mesh, source_edge, 0.25f, &split_vertex, &first_edge, &second_edge, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    face = henka_authoring_mesh_get_face(mesh, face_id);
    vertex = henka_authoring_mesh_get_vertex(mesh, split_vertex);
    edge = henka_authoring_mesh_get_edge(mesh, first_edge);
    if (after.vertices != before.vertices + 1U || after.edges != before.edges + 1U ||
        after.faces != before.faces || face == NULL || face->corner_count != 5U ||
        vertex == NULL || fabsf(vertex->position.x - 0.5f) > 0.0001f ||
        fabsf(vertex->position.y) > 0.0001f || fabsf(vertex->uv.x - 0.25f) > 0.0001f ||
        fabsf(vertex->uv.y) > 0.0001f || edge == NULL || !edge->hard ||
        !henka_authoring_mesh_edge_is_seam(mesh, first_edge) ||
        !henka_authoring_mesh_edge_is_seam(mesh, second_edge) ||
        !henka_authoring_mesh_validate(mesh) || !report.changed)
    {
        goto cleanup;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        if (face->vertices[corner] == split_vertex &&
            (fabsf(face->uvs[corner].x - 0.25f) > 0.0001f ||
             fabsf(face->uvs[corner].y) > 0.0001f))
        {
            goto cleanup;
        }
    }

    before = after;
    if (henka_authoring_mesh_split_edge(
            mesh, first_edge, 0.0f, &split_vertex, &first_edge, &second_edge, NULL) != HENKA_ERROR_INVALID_ARGUMENT ||
        (after_failure = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &after_failure, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("face edge split");
}

static int test_interior_edge_split_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 24U, 8U, 5U};
    const henka_vec3 positions[6] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {2.0f, 1.0f, 0.0f}};
    const henka_vec2 uvs[6] = {
        {0.0f, 0.0f}, {0.5f, 0.0f}, {0.5f, 1.0f}, {0.0f, 1.0f},
        {1.0f, 0.0f}, {1.0f, 1.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[6];
    henka_authoring_vertex_id split_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id first_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id second_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id first_face = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id second_face = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id source_edge = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_face* face;
    const henka_authoring_vertex* vertex;
    int result = 0;
    size_t index;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("interior edge split setup");
    }
    for (index = 0U; index < 6U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 4U, &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2], vertices[3]},
            4U, 8U, true, &first_face) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[1], vertices[4], vertices[5], vertices[2]},
            4U, 8U, true, &second_face) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, first_face);
    if (face == NULL)
    {
        goto cleanup;
    }
    source_edge = face->edges[1];
    if (henka_authoring_mesh_set_edge_hard(mesh, source_edge, true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, source_edge, true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_split_edge(
            mesh, source_edge, 0.5f, &split_vertex, &first_edge, &second_edge, NULL) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    vertex = henka_authoring_mesh_get_vertex(mesh, split_vertex);
    face = henka_authoring_mesh_get_face(mesh, first_face);
    if (after.vertices != before.vertices + 1U || after.edges != before.edges + 1U ||
        after.faces != before.faces || vertex == NULL || fabsf(vertex->position.x - 1.0f) > 0.0001f ||
        fabsf(vertex->position.y - 0.5f) > 0.0001f || face == NULL || face->corner_count != 5U ||
        (face = henka_authoring_mesh_get_face(mesh, second_face)) == NULL || face->corner_count != 5U ||
        !henka_authoring_mesh_edge_is_seam(mesh, first_edge) ||
        !henka_authoring_mesh_edge_is_seam(mesh, second_edge) ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("interior edge split");
}

static int test_disjoint_face_edge_batch_split_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 24U, 8U, 5U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f},
        {6.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    const henka_vec2 uvs[8] = {
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f},
        {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id split_vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id first_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id second_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    const henka_authoring_face* face;
    const henka_authoring_vertex* vertex;
    const henka_authoring_edge* first_edge;
    const henka_authoring_edge* second_edge;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("batch face edge split setup");
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], uvs[index], 2U, &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2], vertices[3]},
            4U, 7U, true, &faces[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[4], vertices[5], vertices[6], vertices[7]},
            4U, 9U, false, &faces[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, faces[0]);
    if (face == NULL)
    {
        goto cleanup;
    }
    edge_ids[0] = face->edges[0];
    face = henka_authoring_mesh_get_face(mesh, faces[1]);
    if (face == NULL)
    {
        goto cleanup;
    }
    edge_ids[1] = face->edges[0];
    if (henka_authoring_mesh_set_edge_hard(mesh, edge_ids[0], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, edge_ids[0], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_hard(mesh, edge_ids[1], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, edge_ids[1], true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, faces[0]);
    if (face == NULL || henka_authoring_mesh_split_edges(
            mesh, (henka_authoring_edge_id[]){edge_ids[0], face->edges[1]}, 2U, 0.5f,
            split_vertices, first_edges, second_edges, &report) != HENKA_ERROR_INVALID_ARGUMENT ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         rejected.vertices != 8U || rejected.edges != 8U || rejected.faces != 2U))
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_split_edges(
            mesh, edge_ids, 2U, 0.5f, split_vertices, first_edges, second_edges,
            &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    for (index = 0U; index < 2U; ++index)
    {
        vertex = henka_authoring_mesh_get_vertex(mesh, split_vertices[index]);
        first_edge = henka_authoring_mesh_get_edge(mesh, first_edges[index]);
        second_edge = henka_authoring_mesh_get_edge(mesh, second_edges[index]);
        if (vertex == NULL || fabsf(vertex->position.x - (index == 0U ? 1.0f : 5.0f)) > 0.0001f ||
            first_edge == NULL || second_edge == NULL || !first_edge->hard || !second_edge->hard ||
            !henka_authoring_mesh_edge_is_seam(mesh, first_edges[index]) ||
            !henka_authoring_mesh_edge_is_seam(mesh, second_edges[index]))
        {
            goto cleanup;
        }
    }
    if (after.vertices != before.vertices + 2U || after.edges != before.edges + 2U ||
        after.faces != before.faces || !report.changed || report.created_vertices != 2U ||
        report.created_edges != 2U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = after;
    if (henka_authoring_mesh_split_edges(
            mesh, (henka_authoring_edge_id[]){first_edges[0], first_edges[0]}, 2U, 0.5f,
            split_vertices, first_edges, second_edges, NULL) != HENKA_ERROR_INVALID_ARGUMENT ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &rejected, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("disjoint face edge batch split");
}

static int test_disjoint_quad_strip_loop_cut_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 64U, 32U, 16U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f},
        {6.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id start_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id last_faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id primary_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    bool closed[2] = {true, true};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("quad strip batch setup");
    }
    for (index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 3U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2], vertices[3]},
            4U, 5U, true, &faces[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[4], vertices[5], vertices[6], vertices[7]},
            4U, 6U, true, &faces[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    start_edges[0] = henka_authoring_mesh_get_face(mesh, faces[0])->edges[0];
    start_edges[1] = henka_authoring_mesh_get_face(mesh, faces[1])->edges[0];
    before = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_result batch_result = henka_authoring_mesh_loop_cut_quad_strips_multi(
            mesh, start_edges, 2U, 2U, last_faces, primary_edges, closed,
            &report);
        if (batch_result != HENKA_SUCCESS || !report.changed ||
        report.created_vertices != 8U || report.created_faces != 4U ||
        closed[0] || closed[1] || last_faces[0] == HENKA_AUTHORING_INVALID_ID ||
        last_faces[1] == HENKA_AUTHORING_INVALID_ID ||
        primary_edges[0] == HENKA_AUTHORING_INVALID_ID ||
        primary_edges[1] == HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 8U ||
        after.faces != before.faces + 4U ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = after;
    report = (henka_authoring_modeling_report){0};
    if (henka_authoring_mesh_loop_cut_quad_strips_multi(
            mesh, (henka_authoring_edge_id[]){start_edges[0], start_edges[0]},
            2U, 2U, last_faces, primary_edges, closed, &report) !=
            HENKA_ERROR_INVALID_ARGUMENT || report.changed ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &rejected, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("disjoint quad strip batch");
}

static int test_authoring_mesh_contents_equal(
    const henka_authoring_mesh* first,
    const henka_authoring_mesh* second)
{
    henka_authoring_mesh_desc first_desc;
    henka_authoring_mesh_desc second_desc;
    henka_authoring_mesh_counts first_counts;
    henka_authoring_mesh_counts second_counts;
    size_t slot;

    if (first == NULL || second == NULL ||
        !henka_authoring_mesh_validate(first) || !henka_authoring_mesh_validate(second))
    {
        return 0;
    }
    first_desc = henka_authoring_mesh_get_desc(first);
    second_desc = henka_authoring_mesh_get_desc(second);
    first_counts = henka_authoring_mesh_get_counts(first);
    second_counts = henka_authoring_mesh_get_counts(second);
    if (
        first_desc.max_vertices != second_desc.max_vertices ||
        first_desc.max_edges != second_desc.max_edges ||
        first_desc.max_faces != second_desc.max_faces ||
        first_desc.max_face_corners != second_desc.max_face_corners ||
        first_counts.vertices != second_counts.vertices ||
        first_counts.edges != second_counts.edges ||
        first_counts.faces != second_counts.faces)
    {
        return 0;
    }

    for (slot = 0U; slot < first_desc.max_vertices; ++slot)
    {
        henka_authoring_vertex_id first_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_vertex_id second_id = HENKA_AUTHORING_INVALID_ID;
        const henka_result first_result =
            henka_authoring_mesh_get_vertex_id_at(first, slot, &first_id);
        const henka_result second_result =
            henka_authoring_mesh_get_vertex_id_at(second, slot, &second_id);
        const henka_authoring_vertex* first_vertex;
        const henka_authoring_vertex* second_vertex;

        if (first_result != second_result)
        {
            return 0;
        }
        if (first_result != HENKA_SUCCESS)
        {
            continue;
        }
        first_vertex = henka_authoring_mesh_get_vertex(first, first_id);
        second_vertex = henka_authoring_mesh_get_vertex(second, second_id);
        if (first_id != second_id || first_vertex == NULL || second_vertex == NULL ||
            first_vertex->id != second_vertex->id ||
            first_vertex->position.x != second_vertex->position.x ||
            first_vertex->position.y != second_vertex->position.y ||
            first_vertex->position.z != second_vertex->position.z ||
            first_vertex->uv.x != second_vertex->uv.x ||
            first_vertex->uv.y != second_vertex->uv.y ||
            first_vertex->material_region != second_vertex->material_region ||
            first_vertex->active != second_vertex->active)
        {
            return 0;
        }
    }

    for (slot = 0U; slot < first_desc.max_edges; ++slot)
    {
        henka_authoring_edge_id first_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_edge_id second_id = HENKA_AUTHORING_INVALID_ID;
        const henka_result first_result =
            henka_authoring_mesh_get_edge_id_at(first, slot, &first_id);
        const henka_result second_result =
            henka_authoring_mesh_get_edge_id_at(second, slot, &second_id);
        const henka_authoring_edge* first_edge;
        const henka_authoring_edge* second_edge;

        if (first_result != second_result)
        {
            return 0;
        }
        if (first_result != HENKA_SUCCESS)
        {
            continue;
        }
        first_edge = henka_authoring_mesh_get_edge(first, first_id);
        second_edge = henka_authoring_mesh_get_edge(second, second_id);
        if (first_id != second_id || first_edge == NULL || second_edge == NULL ||
            first_edge->id != second_edge->id ||
            first_edge->vertices[0] != second_edge->vertices[0] ||
            first_edge->vertices[1] != second_edge->vertices[1] ||
            first_edge->faces[0] != second_edge->faces[0] ||
            first_edge->faces[1] != second_edge->faces[1] ||
            first_edge->face_count != second_edge->face_count ||
            first_edge->hard != second_edge->hard ||
            first_edge->seam != second_edge->seam ||
            first_edge->active != second_edge->active)
        {
            return 0;
        }
    }

    for (slot = 0U; slot < first_desc.max_faces; ++slot)
    {
        henka_authoring_face_id first_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_face_id second_id = HENKA_AUTHORING_INVALID_ID;
        const henka_result first_result =
            henka_authoring_mesh_get_face_id_at(first, slot, &first_id);
        const henka_result second_result =
            henka_authoring_mesh_get_face_id_at(second, slot, &second_id);
        const henka_authoring_face* first_face;
        const henka_authoring_face* second_face;
        size_t corner;

        if (first_result != second_result)
        {
            return 0;
        }
        if (first_result != HENKA_SUCCESS)
        {
            continue;
        }
        first_face = henka_authoring_mesh_get_face(first, first_id);
        second_face = henka_authoring_mesh_get_face(second, second_id);
        if (first_id != second_id || first_face == NULL || second_face == NULL ||
            first_face->id != second_face->id ||
            first_face->corner_count != second_face->corner_count ||
            first_face->material_region != second_face->material_region ||
            first_face->smooth != second_face->smooth ||
            first_face->active != second_face->active)
        {
            return 0;
        }
        for (corner = 0U; corner < first_face->corner_count; ++corner)
        {
            if (first_face->vertices[corner] != second_face->vertices[corner] ||
                first_face->edges[corner] != second_face->edges[corner] ||
                first_face->uvs[corner].x != second_face->uvs[corner].x ||
                first_face->uvs[corner].y != second_face->uvs[corner].y)
            {
                return 0;
            }
        }
    }

    return 1;
}

static int test_connected_quad_strip_loop_cut_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {64U, 128U, 32U, 16U};
    const henka_vec3 positions[9] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {2.0f, 1.0f, 0.0f},
        {0.0f, 2.0f, 0.0f}, {1.0f, 2.0f, 0.0f}, {2.0f, 2.0f, 0.0f}};
    const size_t face_indices[4][4] = {
        {0U, 1U, 4U, 3U}, {1U, 2U, 5U, 4U},
        {3U, 4U, 7U, 6U}, {4U, 5U, 8U, 7U}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* overlap_forward = NULL;
    henka_authoring_mesh* overlap_reverse = NULL;
    henka_authoring_mesh* consumed_network = NULL;
    henka_authoring_mesh* consumed_snapshot = NULL;
    henka_authoring_mesh* consumed_probe = NULL;
    henka_authoring_mesh* snapshot_probe = NULL;
    henka_authoring_vertex_id vertices[9];
    henka_authoring_edge_id start_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id overlapping_start_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id reverse_start_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id consumed_start_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id last_faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id primary_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id overlap_forward_last[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id overlap_reverse_last[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id overlap_forward_primary[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id overlap_reverse_primary[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_modeling_report overlap_forward_report = {0};
    henka_authoring_modeling_report overlap_reverse_report = {0};
    henka_authoring_modeling_report consumed_report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts overlap_forward_counts;
    henka_authoring_mesh_counts overlap_reverse_counts;
    bool closed[2] = {false, false};
    bool overlap_forward_closed[2] = {false, false};
    bool overlap_reverse_closed[2] = {false, false};
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("connected quad strip batch setup");
    }
    for (index = 0U; index < 9U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){positions[index].x / 2.0f,
                                                     positions[index].y / 2.0f},
                11U, &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < 4U; ++index)
    {
        const henka_authoring_vertex_id face_vertices[4] = {
            vertices[face_indices[index][0U]], vertices[face_indices[index][1U]],
            vertices[face_indices[index][2U]], vertices[face_indices[index][3U]]};
        if (henka_authoring_mesh_add_face(
                mesh, face_vertices, 4U, 17U, true,
                &(henka_authoring_face_id){0U}) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (test_find_edge_between_vertices(mesh, vertices[0], vertices[3], &start_edges[0]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, vertices[3], vertices[6], &start_edges[1]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, vertices[0], vertices[1], &overlapping_start_edges[1]) != HENKA_SUCCESS ||
        test_find_edge_between_vertices(mesh, vertices[6], vertices[7], &consumed_start_edges[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    overlapping_start_edges[0] = start_edges[0];
    consumed_start_edges[0] = overlapping_start_edges[1];
    reverse_start_edges[0] = overlapping_start_edges[1];
    reverse_start_edges[1] = overlapping_start_edges[0];
    before = henka_authoring_mesh_get_counts(mesh);

    if (henka_authoring_mesh_clone(mesh, &overlap_forward) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(mesh, &overlap_reverse) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_loop_cut_quad_strips_multi(
            overlap_forward, overlapping_start_edges, 2U, 1U,
            overlap_forward_last, overlap_forward_primary, overlap_forward_closed,
            &overlap_forward_report) != HENKA_SUCCESS ||
        !overlap_forward_report.changed ||
        henka_authoring_mesh_loop_cut_quad_strips_multi(
            overlap_reverse, reverse_start_edges, 2U, 1U,
            overlap_reverse_last, overlap_reverse_primary, overlap_reverse_closed,
            &overlap_reverse_report) != HENKA_SUCCESS ||
        !overlap_reverse_report.changed)
    {
        goto cleanup;
    }
    overlap_forward_counts = henka_authoring_mesh_get_counts(overlap_forward);
    overlap_reverse_counts = henka_authoring_mesh_get_counts(overlap_reverse);
    if (overlap_forward_counts.vertices <= before.vertices ||
        overlap_forward_counts.faces <= before.faces ||
        memcmp(&overlap_forward_counts, &overlap_reverse_counts,
               sizeof(overlap_forward_counts)) != 0 ||
        overlap_forward_report.created_vertices != overlap_reverse_report.created_vertices ||
        overlap_forward_report.created_edges != overlap_reverse_report.created_edges ||
        overlap_forward_report.created_faces != overlap_reverse_report.created_faces ||
        overlap_forward_last[0] != overlap_reverse_last[1] ||
        overlap_forward_last[1] != overlap_reverse_last[0] ||
        overlap_forward_primary[0] != overlap_reverse_primary[1] ||
        overlap_forward_primary[1] != overlap_reverse_primary[0] ||
        overlap_forward_closed[0] != overlap_reverse_closed[1] ||
        overlap_forward_closed[1] != overlap_reverse_closed[0] ||
        !henka_authoring_mesh_validate(overlap_forward) ||
        !henka_authoring_mesh_validate(overlap_reverse))
    {
        goto cleanup;
    }

    if (henka_authoring_mesh_clone(mesh, &consumed_network) != HENKA_SUCCESS ||
        henka_authoring_mesh_clone(consumed_network, &consumed_snapshot) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        henka_authoring_face_id consumed_last[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        henka_authoring_edge_id consumed_primary[2] = {
            HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
        bool consumed_closed[2] = {false, false};
        const henka_authoring_mesh_counts consumed_before =
            henka_authoring_mesh_get_counts(consumed_network);
        henka_authoring_mesh_counts consumed_after;
        if (henka_authoring_mesh_loop_cut_quad_strips_multi(
                consumed_network, consumed_start_edges, 2U, 1U,
                consumed_last, consumed_primary, consumed_closed,
                &consumed_report) != HENKA_ERROR_INVALID_ARGUMENT ||
            consumed_report.changed)
        {
            goto cleanup;
        }
        consumed_after = henka_authoring_mesh_get_counts(consumed_network);
        if (memcmp(&consumed_before, &consumed_after, sizeof(consumed_before)) != 0 ||
            !test_authoring_mesh_contents_equal(consumed_network, consumed_snapshot) ||
            consumed_last[0] != HENKA_AUTHORING_INVALID_ID ||
            consumed_last[1] != HENKA_AUTHORING_INVALID_ID ||
            consumed_primary[0] != HENKA_AUTHORING_INVALID_ID ||
            consumed_primary[1] != HENKA_AUTHORING_INVALID_ID ||
            !henka_authoring_mesh_validate(consumed_network))
        {
            goto cleanup;
        }
        if (henka_authoring_mesh_clone(consumed_network, &consumed_probe) != HENKA_SUCCESS ||
            henka_authoring_mesh_clone(consumed_snapshot, &snapshot_probe) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        {
            henka_authoring_vertex_id consumed_next_vertex = HENKA_AUTHORING_INVALID_ID;
            henka_authoring_vertex_id snapshot_next_vertex = HENKA_AUTHORING_INVALID_ID;
            henka_authoring_face_id consumed_next_face = HENKA_AUTHORING_INVALID_ID;
            henka_authoring_face_id snapshot_next_face = HENKA_AUTHORING_INVALID_ID;
            henka_authoring_vertex_id consumed_triangle_vertices[3] = {
                vertices[1], vertices[0], HENKA_AUTHORING_INVALID_ID};
            henka_authoring_vertex_id snapshot_triangle_vertices[3] = {
                vertices[1], vertices[0], HENKA_AUTHORING_INVALID_ID};

            if (henka_authoring_mesh_add_vertex(
                    consumed_probe, (henka_vec3){0.0f, -1.0f, 0.0f},
                    (henka_vec2){0.0f, -1.0f}, 17U, &consumed_next_vertex) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_vertex(
                    snapshot_probe, (henka_vec3){0.0f, -1.0f, 0.0f},
                    (henka_vec2){0.0f, -1.0f}, 17U, &snapshot_next_vertex) != HENKA_SUCCESS ||
                consumed_next_vertex != snapshot_next_vertex)
            {
                goto cleanup;
            }
            consumed_triangle_vertices[2] = consumed_next_vertex;
            snapshot_triangle_vertices[2] = snapshot_next_vertex;
            if (henka_authoring_mesh_add_face(
                    consumed_probe, consumed_triangle_vertices, 3U, 17U, true,
                    &consumed_next_face) != HENKA_SUCCESS ||
                henka_authoring_mesh_add_face(
                    snapshot_probe, snapshot_triangle_vertices, 3U, 17U, true,
                    &snapshot_next_face) != HENKA_SUCCESS ||
                consumed_next_face != snapshot_next_face ||
                !test_authoring_mesh_contents_equal(consumed_probe, snapshot_probe))
            {
                goto cleanup;
            }
        }
    }

    if (henka_authoring_mesh_loop_cut_quad_strips_multi(
            mesh, start_edges, 2U, 1U, last_faces, primary_edges, closed,
            &report) != HENKA_SUCCESS || !report.changed || closed[0] || closed[1] ||
        last_faces[0] == HENKA_AUTHORING_INVALID_ID ||
        last_faces[1] == HENKA_AUTHORING_INVALID_ID ||
        primary_edges[0] == HENKA_AUTHORING_INVALID_ID ||
        primary_edges[1] == HENKA_AUTHORING_INVALID_ID)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices <= before.vertices || after.faces <= before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (index = 0U; index < henka_authoring_mesh_get_desc(mesh).max_faces; ++index)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, index, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->material_region != 17U || !face->smooth)
        {
            goto cleanup;
        }
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(snapshot_probe);
    henka_authoring_mesh_destroy(consumed_probe);
    henka_authoring_mesh_destroy(consumed_snapshot);
    henka_authoring_mesh_destroy(consumed_network);
    henka_authoring_mesh_destroy(overlap_reverse);
    henka_authoring_mesh_destroy(overlap_forward);
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("connected quad strip batch");
}

static int test_boundary_edge_chain_split_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    const henka_vec3 positions[4] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[4];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id edge_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id split_vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id first_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id second_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    const henka_authoring_face* face;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("boundary edge chain split setup");
    }
    for (size_t index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 4U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, 4U, 8U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, face_id);
    if (face == NULL)
    {
        goto cleanup;
    }
    edge_ids[0] = face->edges[0];
    edge_ids[1] = face->edges[1];
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_split_boundary_edge_chain(
            mesh, edge_ids, 2U, 0.5f, split_vertices, first_edges,
            second_edges, &report) != HENKA_SUCCESS || !report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 2U || after.edges != before.edges + 2U ||
        after.faces != before.faces || !henka_authoring_mesh_validate(mesh) ||
        henka_authoring_mesh_get_vertex(mesh, split_vertices[0]) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, split_vertices[1]) == NULL ||
        henka_authoring_mesh_get_edge(mesh, first_edges[0]) == NULL ||
        henka_authoring_mesh_get_edge(mesh, second_edges[0]) == NULL ||
        henka_authoring_mesh_get_edge(mesh, first_edges[1]) == NULL ||
        henka_authoring_mesh_get_edge(mesh, second_edges[1]) == NULL)
    {
        goto cleanup;
    }
    before = after;
    if (henka_authoring_mesh_split_boundary_edge_chain(
            mesh, (henka_authoring_edge_id[]){edge_ids[0], edge_ids[0]}, 2U,
            0.5f, split_vertices, first_edges, second_edges, NULL) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &rejected, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("boundary edge chain split");
}

static int test_boundary_edge_chain_batch_split_operation(void)
{
    const henka_authoring_mesh_desc desc = {32U, 64U, 16U, 8U};
    const henka_vec3 positions[8] = {
        {0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f},
        {2.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f},
        {4.0f, 0.0f, 0.0f}, {6.0f, 0.0f, 0.0f},
        {6.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[8];
    henka_authoring_face_id faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id edge_ids[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id split_vertices[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id first_edges[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id second_edges[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    const henka_authoring_face* face;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        return fail("boundary edge chain batch setup");
    }
    for (size_t index = 0U; index < 8U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 4U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2], vertices[3]},
            4U, 8U, true, &faces[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(
            mesh, (henka_authoring_vertex_id[]){vertices[4], vertices[5], vertices[6], vertices[7]},
            4U, 9U, false, &faces[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, faces[0]);
    if (face == NULL)
    {
        goto cleanup;
    }
    edge_ids[0] = face->edges[0];
    edge_ids[1] = face->edges[1];
    face = henka_authoring_mesh_get_face(mesh, faces[1]);
    if (face == NULL)
    {
        goto cleanup;
    }
    edge_ids[2] = face->edges[0];
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_split_boundary_edge_chains(
            mesh, edge_ids, 3U, 0.5f, split_vertices, first_edges,
            second_edges, &report) != HENKA_SUCCESS || !report.changed)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    for (size_t index = 0U; index < 3U; ++index)
    {
        if (henka_authoring_mesh_get_vertex(mesh, split_vertices[index]) == NULL ||
            henka_authoring_mesh_get_edge(mesh, first_edges[index]) == NULL ||
            henka_authoring_mesh_get_edge(mesh, second_edges[index]) == NULL)
        {
            goto cleanup;
        }
    }
    if (after.vertices != before.vertices + 3U || after.edges != before.edges + 3U ||
        after.faces != before.faces || report.created_vertices != 3U ||
        report.created_edges != 3U || !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    before = after;
    if (henka_authoring_mesh_split_boundary_edge_chains(
            mesh, (henka_authoring_edge_id[]){edge_ids[0], edge_ids[0]}, 2U,
            0.5f, split_vertices, first_edges, second_edges, NULL) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &rejected, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("boundary edge chain batch split");
}


static int test_boundary_edge_chain_split_large_face_scales(void)
{
    enum { CORNER_COUNT = 256U };
    const henka_authoring_mesh_desc desc = {
        CORNER_COUNT * 3U, CORNER_COUNT * 4U, 8U, CORNER_COUNT * 2U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_edge_id selected_edges[CORNER_COUNT];
    henka_authoring_vertex_id split_vertices[CORNER_COUNT];
    henka_authoring_edge_id first_edges[CORNER_COUNT];
    henka_authoring_edge_id second_edges[CORNER_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    clock_t start;
    clock_t finish;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 21U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, CORNER_COUNT, 21U, true, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->corner_count != CORNER_COUNT)
        {
            goto cleanup;
        }
        memcpy(selected_edges, face->edges, sizeof(selected_edges));
    }
    if (henka_authoring_mesh_set_edge_hard(
            mesh, selected_edges[0], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(
            mesh, selected_edges[0], true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    before = henka_authoring_mesh_get_counts(mesh);
    start = clock();
    if (henka_authoring_mesh_split_boundary_edge_chain(
            mesh, selected_edges, CORNER_COUNT, 0.25f,
            split_vertices, first_edges, second_edges, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    finish = clock();
    if ((double)(finish - start) / (double)CLOCKS_PER_SEC > 4.0)
    {
        (void)fprintf(stderr,
            "256-edge boundary-chain split exceeded 4 CPU seconds\n");
        goto cleanup;
    }

    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face(mesh, face_id);
        const henka_authoring_edge* first =
            henka_authoring_mesh_get_edge(mesh, first_edges[0]);
        const henka_authoring_edge* second =
            henka_authoring_mesh_get_edge(mesh, second_edges[0]);
        if (!report.changed ||
            report.created_vertices != CORNER_COUNT ||
            report.created_edges != CORNER_COUNT ||
            after.vertices != before.vertices + CORNER_COUNT ||
            after.edges != before.edges + CORNER_COUNT ||
            after.faces != before.faces ||
            face == NULL || face->corner_count != CORNER_COUNT * 2U ||
            face->material_region != 21U || !face->smooth ||
            first == NULL || second == NULL ||
            !first->hard || !second->hard || !first->seam || !second->seam ||
            henka_authoring_mesh_get_vertex(mesh, split_vertices[0]) == NULL ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }

    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("large boundary-edge chain split scaling");
}

static int test_boundary_edge_chain_batch_split_same_face_components(void)
{
    enum { CORNER_COUNT = 8U, SELECTED_COUNT = 4U };
    const henka_authoring_mesh_desc desc = {32U, 64U, 8U, 16U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[CORNER_COUNT];
    henka_authoring_edge_id selected_edges[SELECTED_COUNT];
    henka_authoring_vertex_id split_vertices[SELECTED_COUNT];
    henka_authoring_edge_id first_edges[SELECTED_COUNT];
    henka_authoring_edge_id second_edges[SELECTED_COUNT];
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < CORNER_COUNT; ++index)
    {
        const float angle = 6.2831853071795864769f *
            (float)index / (float)CORNER_COUNT;
        const henka_vec3 position = {cosf(angle), sinf(angle), 0.0f};
        if (henka_authoring_mesh_add_vertex(
                mesh, position, (henka_vec2){position.x, position.y}, 22U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_authoring_mesh_add_face(
            mesh, vertices, CORNER_COUNT, 22U, false, &face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL)
        {
            goto cleanup;
        }
        selected_edges[0] = face->edges[0];
        selected_edges[1] = face->edges[1];
        selected_edges[2] = face->edges[4];
        selected_edges[3] = face->edges[5];
    }

    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_split_boundary_edge_chains(
            mesh, selected_edges, SELECTED_COUNT, 0.5f,
            split_vertices, first_edges, second_edges, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face(mesh, face_id);
        if (!report.changed ||
            after.vertices != before.vertices + SELECTED_COUNT ||
            after.edges != before.edges + SELECTED_COUNT ||
            after.faces != before.faces ||
            face == NULL || face->corner_count != CORNER_COUNT + SELECTED_COUNT ||
            face->material_region != 22U || face->smooth ||
            !henka_authoring_mesh_validate(mesh))
        {
            goto cleanup;
        }
    }
    for (index = 0U; index < SELECTED_COUNT; ++index)
    {
        if (henka_authoring_mesh_get_vertex(mesh, split_vertices[index]) == NULL ||
            henka_authoring_mesh_get_edge(mesh, first_edges[index]) == NULL ||
            henka_authoring_mesh_get_edge(mesh, second_edges[index]) == NULL)
        {
            goto cleanup;
        }
    }

    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("same-face boundary split components");
}

static int test_boundary_edge_chain_batch_split_many_components_scales(void)
{
    enum { COMPONENT_COUNT = 128U };
    const henka_authoring_mesh_desc desc = {
        COMPONENT_COUNT * 8U, COMPONENT_COUNT * 8U,
        COMPONENT_COUNT * 2U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_edge_id selected_edges[COMPONENT_COUNT];
    henka_authoring_vertex_id split_vertices[COMPONENT_COUNT];
    henka_authoring_edge_id first_edges[COMPONENT_COUNT];
    henka_authoring_edge_id second_edges[COMPONENT_COUNT];
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    clock_t start;
    clock_t finish;
    size_t component;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (component = 0U; component < COMPONENT_COUNT; ++component)
    {
        const float x = (float)component * 3.0f;
        const henka_vec3 positions[4] = {
            {x, 0.0f, 0.0f}, {x + 1.0f, 0.0f, 0.0f},
            {x + 1.0f, 1.0f, 0.0f}, {x, 1.0f, 0.0f}};
        henka_authoring_vertex_id local_vertices[4];
        henka_authoring_face_id local_face = HENKA_AUTHORING_INVALID_ID;
        size_t corner;
        for (corner = 0U; corner < 4U; ++corner)
        {
            if (henka_authoring_mesh_add_vertex(
                    mesh, positions[corner],
                    (henka_vec2){positions[corner].x, positions[corner].y},
                    (uint32_t)(component % 9U), &local_vertices[corner]) != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        if (henka_authoring_mesh_add_face(
                mesh, local_vertices, 4U, (uint32_t)(component % 9U), true,
                &local_face) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        {
            const henka_authoring_face* face =
                henka_authoring_mesh_get_face(mesh, local_face);
            if (face == NULL)
            {
                goto cleanup;
            }
            selected_edges[component] = face->edges[0];
        }
    }

    before = henka_authoring_mesh_get_counts(mesh);
    start = clock();
    if (henka_authoring_mesh_split_boundary_edge_chains(
            mesh, selected_edges, COMPONENT_COUNT, 0.5f,
            split_vertices, first_edges, second_edges, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    finish = clock();
    if ((double)(finish - start) / (double)CLOCKS_PER_SEC > 4.0)
    {
        (void)fprintf(stderr,
            "128-component boundary-chain split exceeded 4 CPU seconds\n");
        goto cleanup;
    }

    after = henka_authoring_mesh_get_counts(mesh);
    if (!report.changed ||
        report.created_vertices != COMPONENT_COUNT ||
        report.created_edges != COMPONENT_COUNT ||
        after.vertices != before.vertices + COMPONENT_COUNT ||
        after.edges != before.edges + COMPONENT_COUNT ||
        after.faces != before.faces ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (component = 0U; component < COMPONENT_COUNT; ++component)
    {
        if (henka_authoring_mesh_get_vertex(mesh, split_vertices[component]) == NULL ||
            henka_authoring_mesh_get_edge(mesh, first_edges[component]) == NULL ||
            henka_authoring_mesh_get_edge(mesh, second_edges[component]) == NULL)
        {
            goto cleanup;
        }
    }

    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("many-component boundary-chain split scaling");
}

static int test_obj_export_round_trip(void)
{
    const henka_authoring_mesh_desc desc = {32U, 32U, 32U, 8U};
    const char* path = "henka_authoring_export.obj";
    const size_t baseline = henka_memory_get_allocation_count();
    henka_authoring_vertex_id face_vertices[3] = {0U, 0U, 0U};
    henka_authoring_vertex_id tombstone_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id vertex_ids[5] = {0U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id loose_edge_id = HENKA_AUTHORING_INVALID_ID;
    FILE* file = NULL;
    char contents[4096] = {0};
    char fallback_contents[4096] = {0};
    size_t read_count;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){-1.0f, -1.0f, 0.0f}, (henka_vec2){0.0f, 0.0f},
            0U, &tombstone_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_remove_vertex(mesh, tombstone_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f},
            0U, &vertex_ids[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){1.0f, 0.0f, 0.0f}, (henka_vec2){1.0f, 0.0f},
            0U, &vertex_ids[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){0.0f, 1.0f, 0.0f}, (henka_vec2){0.0f, 1.0f},
            0U, &vertex_ids[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){-2.0f, -2.0f, 0.0f}, (henka_vec2){0.0f, 0.0f},
            0U, &tombstone_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){2.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f},
            0U, &vertex_ids[3]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){3.0f, 0.0f, 0.0f}, (henka_vec2){0.0f, 0.0f},
            0U, &vertex_ids[4]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_authoring_mesh_remove_vertex(mesh, tombstone_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face_vertices[0] = vertex_ids[0];
    face_vertices[1] = vertex_ids[1];
    face_vertices[2] = vertex_ids[2];
    if (henka_authoring_mesh_add_face(
            mesh, face_vertices, 3U, 0U, true, &face_id) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_edge(
            mesh, vertex_ids[3], vertex_ids[4], true, &loose_edge_id) != HENKA_SUCCESS ||
        face_id == HENKA_AUTHORING_INVALID_ID ||
        loose_edge_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_set_face_corner_uv(
            mesh, face_id, 0U, (henka_vec2){0.125f, 0.25f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(
            mesh, face_id, 1U, (henka_vec2){0.875f, 0.25f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_face_corner_uv(
            mesh, face_id, 2U, (henka_vec2){0.125f, 0.75f}) != HENKA_SUCCESS ||
        henka_authoring_mesh_save_obj(mesh, path) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    file = test_open_file(path, "rb");
    if (file == NULL) goto cleanup;
    read_count = fread(contents, 1U, sizeof(contents) - 1U, file);
    const bool first_read_ok = read_count > 0U && feof(file) && !ferror(file);
    const int first_close = fclose(file);
    file = NULL;
    if (!first_read_ok || first_close != 0) goto cleanup;
    contents[read_count] = '\0';
    if (strstr(contents, "v 0 0 0\n") == NULL ||
        strstr(contents, "vt 0.125 0.25\n") == NULL ||
        strstr(contents, "f 1/1 2/2 3/3\n") == NULL ||
        strstr(contents, "l 4 5\n") == NULL)
    {
        goto cleanup;
    }
    /* Only the mandatory temporary-path allocation may succeed. Optional
     * OBJ acceleration must not turn an otherwise valid export into failure. */
    henka_memory_test_fail_after(1U);
    const henka_result fallback = henka_authoring_mesh_save_obj(mesh, path);
    henka_memory_test_disable_failures();
    if (fallback != HENKA_SUCCESS) goto cleanup;
    file = test_open_file(path, "rb");
    if (file == NULL) goto cleanup;
    const size_t fallback_count = fread(fallback_contents, 1U, sizeof(fallback_contents) - 1U, file);
    const bool fallback_read_ok = feof(file) && !ferror(file);
    const int fallback_close = fclose(file);
    file = NULL;
    if (!fallback_read_ok || fallback_close != 0 || fallback_count != read_count ||
        memcmp(contents, fallback_contents, read_count) != 0) goto cleanup;
    result = 1;

cleanup:
    if (file != NULL)
    {
        fclose(file);
    }
    remove(path);
    henka_authoring_mesh_destroy(mesh);
    return result && henka_memory_get_allocation_count() == baseline
        ? 1 : fail("OBJ export round trip and allocation-denied exact fallback");
}

static int test_vertex_face_rip_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[4] = {0U};
    henka_authoring_vertex_id new_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id faces[2] = {HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    const henka_authoring_face* face;
    const henka_authoring_face* other_face;
    const henka_authoring_vertex* source;
    const henka_authoring_vertex* separated;
    henka_authoring_edge_id source_edges[2];
    henka_vec3 source_position;
    henka_vec2 source_uv;
    uint32_t source_material;
    bool other_has_new = false;
    bool other_has_source = false;
    size_t corner;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_vec2){0.25f, 0.5f}, 7U, &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 0.0f, 0.0f},
            (henka_vec2){1.0f, 0.0f}, 7U, &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 1.0f, 0.0f},
            (henka_vec2){0.0f, 1.0f}, 7U, &vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){-1.0f, 0.0f, 0.0f},
            (henka_vec2){-1.0f, 0.0f}, 7U, &vertices[3]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh,
            (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2]},
            3U, 11U, true, &faces[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh,
            (henka_authoring_vertex_id[]){vertices[0], vertices[2], vertices[3]},
            3U, 13U, false, &faces[1]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, faces[0]);
    if (face == NULL || henka_authoring_mesh_set_face_corner_uv(
            mesh, faces[0], 0U, (henka_vec2){0.125f, 0.875f}) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, faces[0]);
    if (face == NULL)
    {
        goto cleanup;
    }
    source_edges[0] = face->edges[0];
    source_edges[1] = face->edges[2];
    if (henka_authoring_mesh_set_edge_hard(mesh, source_edges[0], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, source_edges[0], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_hard(mesh, source_edges[1], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_seam(mesh, source_edges[1], true) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    source = henka_authoring_mesh_get_vertex(mesh, vertices[0]);
    source_position = source->position;
    source_uv = source->uv;
    source_material = source->material_region;
    before = henka_authoring_mesh_get_counts(mesh);
    if (source == NULL || henka_authoring_mesh_rip_vertex_face(
            mesh, vertices[0], faces[0], &new_vertex, &report) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    face = henka_authoring_mesh_get_face(mesh, faces[0]);
    other_face = henka_authoring_mesh_get_face(mesh, faces[1]);
    separated = henka_authoring_mesh_get_vertex(mesh, new_vertex);
    if (after.vertices != before.vertices + 1U || after.edges != before.edges + 1U ||
        after.faces != before.faces || separated == NULL || face == NULL || other_face == NULL ||
        !report.changed || report.created_vertices != 1U || report.created_edges != 1U ||
        separated->position.x != source_position.x || separated->position.y != source_position.y ||
        separated->position.z != source_position.z || separated->uv.x != source_uv.x ||
        separated->uv.y != source_uv.y || separated->material_region != source_material ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        if (face->vertices[corner] == vertices[0] || face->vertices[corner] == new_vertex)
        {
            if (face->vertices[corner] != new_vertex ||
                face->uvs[corner].x != 0.125f || face->uvs[corner].y != 0.875f)
            {
                goto cleanup;
            }
        }
    }
    for (corner = 0U; corner < other_face->corner_count; ++corner)
    {
        other_has_new = other_has_new || other_face->vertices[corner] == new_vertex;
        other_has_source = other_has_source || other_face->vertices[corner] == vertices[0];
    }
    if (other_has_new || !other_has_source)
    {
        goto cleanup;
    }
    face = henka_authoring_mesh_get_face(mesh, faces[0]);
    for (corner = 0U; corner < 2U; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, face->edges[corner == 0U ? 0U : 2U]);
        if (edge == NULL || !edge->hard || !edge->seam)
        {
            goto cleanup;
        }
    }
    before = after;
    if (henka_authoring_mesh_rip_vertex_face(
            mesh, vertices[0], HENKA_AUTHORING_INVALID_ID, &new_vertex, &report) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &rejected, sizeof(before)) != 0) ||
        new_vertex != HENKA_AUTHORING_INVALID_ID || report.changed)
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("vertex face rip");
}

static int test_vertex_face_rip_batch_operation(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 8U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[8] = {HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id faces[4] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id new_vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_vertex_id duplicate_vertices[2];
    henka_authoring_vertex_id rejected_vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_modeling_report report = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_counts rejected;
    size_t new_count = 0U;
    size_t rejected_count = 0U;
    int result = 0;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 0.0f},
            (henka_vec2){0.0f, 0.0f}, 1U, &vertices[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 0.0f, 0.0f},
            (henka_vec2){1.0f, 0.0f}, 1U, &vertices[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 1.0f, 0.0f},
            (henka_vec2){0.0f, 1.0f}, 1U, &vertices[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){-1.0f, 0.0f, 0.0f},
            (henka_vec2){-1.0f, 0.0f}, 1U, &vertices[3]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 0.0f, 3.0f},
            (henka_vec2){0.0f, 0.0f}, 2U, &vertices[4]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 0.0f, 3.0f},
            (henka_vec2){1.0f, 0.0f}, 2U, &vertices[5]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, 1.0f, 3.0f},
            (henka_vec2){0.0f, 1.0f}, 2U, &vertices[6]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){-1.0f, 0.0f, 3.0f},
            (henka_vec2){-1.0f, 0.0f}, 2U, &vertices[7]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh,
            (henka_authoring_vertex_id[]){vertices[0], vertices[1], vertices[2]},
            3U, 3U, true, &faces[0]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh,
            (henka_authoring_vertex_id[]){vertices[0], vertices[2], vertices[3]},
            3U, 3U, false, &faces[1]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh,
            (henka_authoring_vertex_id[]){vertices[4], vertices[5], vertices[6]},
            3U, 4U, true, &faces[2]) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_face(mesh,
            (henka_authoring_vertex_id[]){vertices[4], vertices[6], vertices[7]},
            3U, 4U, false, &faces[3]) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_rip_vertex_faces(
            mesh, (henka_authoring_vertex_id[]){vertices[0], vertices[4]},
            (henka_authoring_face_id[]){faces[0], faces[2]}, 2U,
            new_vertices, 2U, &new_count, &report) != HENKA_SUCCESS ||
        new_count != 2U || !report.changed || report.created_vertices != 2U ||
        report.created_edges != 2U || new_vertices[0] == new_vertices[1] ||
        new_vertices[0] == HENKA_AUTHORING_INVALID_ID ||
        new_vertices[1] == HENKA_AUTHORING_INVALID_ID ||
        !henka_authoring_mesh_validate(mesh))
    {
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(mesh);
    if (after.vertices != before.vertices + 2U ||
        after.edges != before.edges + 2U || after.faces != before.faces)
    {
        goto cleanup;
    }
    duplicate_vertices[0] = vertices[0];
    duplicate_vertices[1] = vertices[0];
    before = after;
    if (henka_authoring_mesh_rip_vertex_faces(
            mesh, duplicate_vertices, faces + 1U, 2U,
            rejected_vertices, 2U, &rejected_count, &report) !=
            HENKA_ERROR_INVALID_ARGUMENT || rejected_count != 0U ||
        rejected_vertices[0] != HENKA_AUTHORING_INVALID_ID ||
        rejected_vertices[1] != HENKA_AUTHORING_INVALID_ID || report.changed ||
        (rejected = henka_authoring_mesh_get_counts(mesh),
         memcmp(&before, &rejected, sizeof(before)) != 0))
    {
        goto cleanup;
    }
    result = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return result ? 1 : fail("vertex face rip batch");
}

static int test_material_region_bindings_roundtrip_and_history(void)
{
    const char* path = "build/test_tmp/material_region_bindings_roundtrip.hams";
    const henka_authoring_mesh_desc desc = {6U, 6U, 2U, 3U};
    const henka_vec3 positions[6] = {
        {-1.0f, 0.0f, 0.0f}, {-0.5f, 0.0f, 0.0f}, {-0.75f, 0.5f, 0.0f},
        {0.5f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.75f, 0.5f, 0.0f}};
    const henka_authoring_vertex_id first_face_vertices[3] = {1U, 2U, 3U};
    const henka_authoring_vertex_id second_face_vertices[3] = {4U, 5U, 6U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* loaded = NULL;
    henka_authoring_mesh_history* history = NULL;
    uint32_t first_slot = HENKA_AUTHORING_INVALID_ID;
    uint32_t second_slot = HENKA_AUTHORING_INVALID_ID;
    uint32_t actual_slot = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id first_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id second_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot default_slot;
    size_t index;
    const char* stage = "mesh create";
    bool ok = false;

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 6U; ++index)
    {
        henka_authoring_vertex_id vertex_id = HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_add_vertex(
                mesh, positions[index], (henka_vec2){0.0f, 0.0f}, 0U,
                &vertex_id) != HENKA_SUCCESS ||
            vertex_id != (henka_authoring_vertex_id)(index + 1U))
        {
            goto cleanup;
        }
    }
    stage = "add first region face";
    if (henka_authoring_mesh_add_face(
            mesh, first_face_vertices, 3U, 17U, false, &first_face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    stage = "add second region face";
    if (henka_authoring_mesh_add_face(
            mesh, second_face_vertices, 3U, 29U, false, &second_face_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    stage = "add distinct material asset slots";
    if (henka_authoring_mesh_add_material_slot(
            mesh, "materials/paint/finish.material", &first_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_material_slot(
            mesh, "materials/metal/finish.material", &second_slot) != HENKA_SUCCESS ||
        first_slot == second_slot || first_slot == 0U || second_slot == 0U ||
        henka_authoring_mesh_get_material_slot_count(mesh) != 3U)
    {
        goto cleanup;
    }

    stage = "default material slot";
    if (
        henka_authoring_mesh_get_material_slot_at(mesh, 0U, &default_slot) != HENKA_SUCCESS ||
        default_slot.id != HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID ||
        default_slot.material_asset_path == NULL || default_slot.material_asset_path[0] != '\0' ||
        henka_authoring_mesh_get_region_material_slot(mesh, 91U, &actual_slot) != HENKA_SUCCESS ||
        actual_slot != HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID)
    {
        goto cleanup;
    }

    stage = "region material binding";
    if (henka_authoring_mesh_set_region_material_slot(mesh, 17U, first_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_region_material_slot(mesh, 29U, second_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_region_material_slot(mesh, 17U, &actual_slot) != HENKA_SUCCESS ||
        actual_slot != first_slot ||
        henka_authoring_mesh_get_region_material_slot(mesh, 29U, &actual_slot) != HENKA_SUCCESS ||
        actual_slot != second_slot)
    {
        goto cleanup;
    }

    stage = "referenced material paths";
    {
        const char* paths[3]={"unchanged0","unchanged1","unchanged2"};
        if (henka_authoring_mesh_get_referenced_material_paths(mesh,paths,2U)!=HENKA_ERROR_INVALID_ARGUMENT ||
            strcmp(paths[0],"unchanged0") || strcmp(paths[1],"unchanged1") || strcmp(paths[2],"unchanged2") ||
            henka_authoring_mesh_get_referenced_material_paths(mesh,paths,3U)!=HENKA_SUCCESS ||
            paths[0] || !paths[first_slot] || strcmp(paths[first_slot],"materials/paint/finish.material") ||
            !paths[second_slot] || strcmp(paths[second_slot],"materials/metal/finish.material")) goto cleanup;
    }

    stage = "invalid slot rejection";
    if (
        henka_authoring_mesh_set_region_material_slot(
            mesh, 17U, HENKA_AUTHORING_INVALID_ID) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_authoring_mesh_get_region_material_slot(mesh, 17U, &actual_slot) != HENKA_SUCCESS ||
        actual_slot != first_slot)
    {
        goto cleanup;
    }

    stage = "history clone/undo/redo";
    if (henka_authoring_mesh_history_create(mesh, 4U, &history) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_region_material_slot(mesh, 17U, second_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_checkpoint(history, mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_history_undo(history, mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_region_material_slot(mesh, 17U, &actual_slot) != HENKA_SUCCESS ||
        actual_slot != first_slot ||
        henka_authoring_mesh_history_redo(history, mesh) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_region_material_slot(mesh, 17U, &actual_slot) != HENKA_SUCCESS ||
        actual_slot != second_slot)
    {
        goto cleanup;
    }

    stage = "unused former slot";
    {
        const char* paths[3]={NULL};
        if (henka_authoring_mesh_get_referenced_material_paths(mesh,paths,3U)!=HENKA_SUCCESS ||
            paths[first_slot] || paths[0] || !paths[second_slot] ||
            strcmp(paths[second_slot],"materials/metal/finish.material")) goto cleanup;
    }
    stage = "save/load roundtrip";
    if (henka_authoring_mesh_set_region_material_slot(mesh, 17U, first_slot) != HENKA_SUCCESS ||
        henka_authoring_mesh_save_file(mesh, path) != HENKA_SUCCESS ||
        henka_authoring_mesh_load_file_new(path, &loaded) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_material_slot_count(loaded) != 3U ||
        henka_authoring_mesh_get_region_material_slot(loaded, 17U, &actual_slot) != HENKA_SUCCESS ||
        actual_slot != first_slot ||
        henka_authoring_mesh_get_region_material_slot(loaded, 29U, &actual_slot) != HENKA_SUCCESS ||
        actual_slot != second_slot)
    {
        goto cleanup;
    }
    stage = "asset paths";
    {
        const char* first_path = NULL;
        const char* second_path = NULL;
        if (henka_authoring_mesh_get_material_slot_path(
                loaded, first_slot, &first_path) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_material_slot_path(
                loaded, second_slot, &second_path) != HENKA_SUCCESS ||
            first_path == NULL || second_path == NULL ||
            strcmp(first_path, "materials/paint/finish.material") != 0 ||
            strcmp(second_path, "materials/metal/finish.material") != 0)
        {
            goto cleanup;
        }
    }
    ok = henka_authoring_mesh_validate(loaded);

cleanup:
    henka_authoring_mesh_history_destroy(history);
    henka_authoring_mesh_destroy(loaded);
    henka_authoring_mesh_destroy(mesh);
    return ok ? 1 : fail(stage);
}

static FILE* test_owned_mesh_stream(void)
{
#ifdef _WIN32
    FILE* file=NULL;
    if (tmpfile_s(&file)!=0) return NULL;
    return file;
#else
    return tmpfile();
#endif
}

static bool test_large_native_vertex_slot_reuse(void)
{
    const size_t baseline = henka_memory_get_allocation_count();
    const uint32_t count = 65538U;
    const henka_authoring_mesh_desc desc = {count + 2U, 8U, 4U, 4U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh* clone = NULL;
    henka_authoring_mesh* loaded = NULL;
    FILE* file = NULL;
    henka_authoring_vertex_id id = HENKA_AUTHORING_INVALID_ID;
    size_t slot = SIZE_MAX;
    bool ok = henka_authoring_mesh_create(&desc, &mesh) == HENKA_SUCCESS;

    for (uint32_t index = 0U; ok && index < count; ++index)
    {
        ok = henka_authoring_mesh_add_vertex(mesh, (henka_vec3){(float)index, 0, 0},
            (henka_vec2){0, 0}, 0U, &id) == HENKA_SUCCESS &&
            id == index + 1U &&
            henka_authoring_mesh_get_vertex_slot(mesh, id, &slot) == HENKA_SUCCESS &&
            slot == index;
    }
    if (ok)
    {
        ok = henka_authoring_mesh_remove_vertex(mesh, 3U) == HENKA_SUCCESS &&
            henka_authoring_mesh_remove_vertex(mesh, count - 1U) == HENKA_SUCCESS &&
            henka_authoring_mesh_validate(mesh) &&
            henka_authoring_mesh_clone(mesh, &clone) == HENKA_SUCCESS;
    }
    if (ok)
    {
        ok = henka_authoring_mesh_add_vertex(clone, (henka_vec3){0, 0, 0},
            (henka_vec2){0, 0}, 0U, &id) == HENKA_SUCCESS &&
            id == count + 1U &&
            henka_authoring_mesh_get_vertex_slot(clone, id, &slot) == HENKA_SUCCESS &&
            slot == 2U &&
            henka_authoring_mesh_add_vertex(clone, (henka_vec3){0, 0, 0},
            (henka_vec2){0, 0}, 0U, &id) == HENKA_SUCCESS &&
            id == count + 2U &&
            henka_authoring_mesh_get_vertex_slot(clone, id, &slot) == HENKA_SUCCESS &&
            slot == count - 2U &&
            henka_authoring_mesh_validate(clone) &&
            henka_authoring_mesh_get_counts(mesh).vertices == count - 2U;
    }
    if (ok)
    {
        file = test_owned_mesh_stream();
        ok = file != NULL && henka_authoring_mesh_write_stream(clone, file) == HENKA_SUCCESS &&
            fflush(file) == 0 && fseek(file, 0L, SEEK_SET) == 0 &&
            henka_authoring_mesh_read_stream_new(file, true, &loaded) == HENKA_SUCCESS;
    }
    if (ok)
    {
        henka_memory_test_fail_after(0U);
        const henka_result first = henka_authoring_mesh_add_vertex(loaded,
            (henka_vec3){0, 0, 0}, (henka_vec2){0, 0}, 0U, &id);
        henka_memory_test_disable_failures();
        ok = first == HENKA_SUCCESS && id == count + 3U &&
            henka_authoring_mesh_get_vertex_slot(loaded, id, &slot) == HENKA_SUCCESS &&
            slot == count &&
            henka_authoring_mesh_add_vertex(loaded, (henka_vec3){0, 0, 0},
            (henka_vec2){0, 0}, 0U, &id) == HENKA_SUCCESS &&
            id == count + 4U &&
            henka_authoring_mesh_add_vertex(loaded, (henka_vec3){0, 0, 0},
            (henka_vec2){0, 0}, 0U, &id) == HENKA_ERROR_LIMIT &&
            id == HENKA_AUTHORING_INVALID_ID &&
            henka_authoring_mesh_validate(loaded);
    }
    if (file && fclose(file) != 0) ok = false;
    henka_authoring_mesh_destroy(loaded);
    henka_authoring_mesh_destroy(clone);
    henka_authoring_mesh_destroy(mesh);
    return (ok && henka_memory_get_allocation_count() == baseline) ||
        fail("large native vertex insertion, slot reuse and reconstructed cursor");
}

static bool test_geometry_representation_capacity(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const uint32_t count=65538U;
    const henka_authoring_mesh_desc desc={count,131073U,65537U,65537U};
    size_t bytes=0U;
    bool ok=henka_authoring_mesh_desc_storage_bytes(&desc,&bytes)==HENKA_SUCCESS &&
        bytes>count*sizeof(henka_authoring_vertex);
    henka_authoring_mesh_desc impossible=desc;
    impossible.max_vertices=SIZE_MAX;
    if (ok) ok=henka_authoring_mesh_desc_storage_bytes(&impossible,&bytes)==HENKA_ERROR_LIMIT;
    FILE* file=ok?test_owned_mesh_stream():NULL;
    henka_authoring_mesh* mesh=NULL,*loaded=NULL;
    if (ok) ok=file && fwrite("HAMS",4U,1U,file)==1U && test_write_u32(file,8U) &&
        test_write_u32(file,count) && test_write_u32(file,(uint32_t)desc.max_edges) &&
        test_write_u32(file,(uint32_t)desc.max_faces) &&
        test_write_u32(file,(uint32_t)desc.max_face_corners) &&
        test_write_u32(file,count) && test_write_u32(file,1U) && test_write_u32(file,0U) &&
        test_write_u32(file,count+1U) && test_write_u32(file,2U) && test_write_u32(file,1U);
    for (uint32_t id=1U;ok && id<=count;++id)
        ok=test_write_u32(file,id) && test_write_vec3(file,(henka_vec3){(float)id,0,0}) &&
            test_write_vec2(file,(henka_vec2){0,0}) && test_write_u32(file,0U);
    if (ok) ok=test_write_u32(file,1U) && test_write_u32(file,1U) &&
        test_write_u32(file,count) && test_write_u32(file,HENKA_AUTHORING_INVALID_ID) &&
        test_write_u32(file,HENKA_AUTHORING_INVALID_ID) && test_write_u32(file,0U) &&
        fputc(0,file)!=EOF && fputc(0,file)!=EOF;
    if (ok) ok=test_write_u32(file,1U) && test_write_u32(file,0U) &&
        test_write_u32(file,1U) && test_write_u32(file,0U) && test_write_u32(file,0U) &&
        fflush(file)==0 && fseek(file,0L,SEEK_SET)==0 &&
        henka_authoring_mesh_read_stream_new(file,true,&mesh)==HENKA_SUCCESS;
    if (file && fclose(file)!=0) ok=false;
    file=NULL;
    if (ok)
    {
        const henka_authoring_vertex* vertex=henka_authoring_mesh_get_vertex(mesh,count);
        const henka_authoring_mesh_desc actual=henka_authoring_mesh_get_desc(mesh);
        ok=vertex && vertex->position.x==(float)count &&
            henka_authoring_mesh_get_counts(mesh).vertices==count &&
            actual.max_edges==desc.max_edges && actual.max_faces==desc.max_faces &&
            actual.max_face_corners==desc.max_face_corners;
    }
    if (ok)
    {
        const henka_authoring_topology_options options=henka_authoring_topology_options_default();
        henka_authoring_topology_report report={0};
        ok=henka_authoring_topology_analyze(mesh,&options,&report)==HENKA_SUCCESS &&
            report.vertex_count==count && report.edge_count==1U &&
            report.isolated_vertex_count==count-2U && report.max_vertex_valence==1U &&
            report.connected_component_count==count-1U;
    }
    if (ok) {file=test_owned_mesh_stream();ok=file!=NULL;}
    if (ok) ok=henka_authoring_mesh_write_stream(mesh,file)==HENKA_SUCCESS &&
        fflush(file)==0 && fseek(file,0L,SEEK_SET)==0;
    henka_authoring_mesh_destroy(mesh);mesh=NULL;
    if (ok) ok=henka_authoring_mesh_read_stream_new(file,true,&loaded)==HENKA_SUCCESS &&
        henka_authoring_mesh_get_counts(loaded).vertices==count &&
        henka_authoring_mesh_get_vertex(loaded,count)!=NULL &&
        henka_authoring_mesh_get_vertex_edge_count(loaded,count)==1U;
    if (file && fclose(file)!=0) ok=false;
    henka_authoring_mesh_destroy(loaded);
    return (ok && henka_memory_get_allocation_count()==baseline) ||
        fail("geometry representation capacity and expanded vertex persistence");
}

static bool test_hams_single_reserve_and_preflight(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc desc={64U,128U,64U,8U};
    henka_authoring_mesh* mesh=NULL,*loaded=NULL;
    FILE* file=test_owned_mesh_stream();
    bool ok=file && henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS;
    if (ok) ok=henka_authoring_mesh_write_stream(mesh,file)==HENKA_SUCCESS &&
        fflush(file)==0 && fseek(file,0L,SEEK_SET)==0;
    if (ok)
    {
        const size_t reserve_allocations=henka_memory_get_allocation_count()-baseline;
        henka_memory_test_fail_after(reserve_allocations);
        const henka_result result=henka_authoring_mesh_read_stream_new(file,true,&loaded);
        henka_memory_test_disable_failures();
        ok=result==HENKA_SUCCESS && henka_authoring_mesh_validate(loaded);
    }
    if (file && fclose(file)!=0) ok=false;
    henka_authoring_mesh_destroy(loaded);loaded=NULL;
    file=ok?test_owned_mesh_stream():NULL;
    if (ok) ok=file && fwrite("HAMS",4U,1U,file)==1U && test_write_u32(file,8U) &&
        test_write_u32(file,64U) && test_write_u32(file,128U) &&
        test_write_u32(file,64U) && test_write_u32(file,8U) &&
        test_write_u32(file,64U) && test_write_u32(file,0U) && test_write_u32(file,0U) &&
        test_write_u32(file,65U) && test_write_u32(file,1U) && test_write_u32(file,1U) &&
        fflush(file)==0 && fseek(file,0L,SEEK_SET)==0;
    if (ok)
    {
        henka_memory_test_fail_after(0U);
        const henka_result result=henka_authoring_mesh_read_stream_new(file,true,&loaded);
        henka_memory_test_disable_failures();
        ok=result==HENKA_ERROR_INVALID_ARGUMENT && !loaded;
    }
    if (file && fclose(file)!=0) ok=false;
    henka_authoring_mesh_destroy(loaded);
    henka_authoring_mesh_destroy(mesh);
    return (ok && henka_memory_get_allocation_count()==baseline) ||
        fail("HAMS single reserve and truncated-record preflight");
}

static bool test_expandable_material_tables(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc desc={3U,3U,1U,3U};
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_mesh* loaded=NULL;
    FILE* file=NULL;
    bool ok=henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS;
    /* Workload exceeds both former product quotas. Regions need not
     * correspond to currently authored faces. */
    const uint32_t workload=65538U;
    for (uint32_t i=1U;ok && i<=workload;++i)
    {
        henka_authoring_material_slot_id slot=HENKA_AUTHORING_INVALID_ID;
        ok=henka_authoring_mesh_add_material_slot(mesh,"materials/example.material",&slot)==HENKA_SUCCESS &&
            slot==i && henka_authoring_mesh_set_region_material_slot(mesh,i,slot)==HENKA_SUCCESS;
    }
    if (ok) ok=henka_authoring_mesh_validate(mesh) &&
        henka_authoring_mesh_get_material_slot_count(mesh)==(size_t)workload+1U;
    if (ok)
    {
        henka_authoring_material_slot_id denied=HENKA_AUTHORING_INVALID_ID;
        henka_memory_test_fail_after(0U);
        const henka_result result=henka_authoring_mesh_add_material_slot(mesh,"materials/denied.material",&denied);
        henka_memory_test_disable_failures();
        ok=result==HENKA_ERROR_OUT_OF_MEMORY && denied==HENKA_AUTHORING_INVALID_ID &&
            henka_authoring_mesh_get_material_slot_count(mesh)==(size_t)workload+1U;
    }
    if (ok)
    {
#ifdef _WIN32
        if (tmpfile_s(&file)!=0) file=NULL;
#else
        file=tmpfile();
#endif
        ok=file!=NULL;
    }
    if (ok) ok=henka_authoring_mesh_write_stream(mesh,file)==HENKA_SUCCESS &&
        fflush(file)==0 && fseek(file,0L,SEEK_SET)==0 &&
        henka_authoring_mesh_read_stream_new(file,true,&loaded)==HENKA_SUCCESS;
    henka_authoring_material_slot_id actual=HENKA_AUTHORING_INVALID_ID;
    if (ok) ok=henka_authoring_mesh_validate(loaded) &&
        henka_authoring_mesh_get_material_slot_count(loaded)==(size_t)workload+1U &&
        henka_authoring_mesh_get_region_material_slot(loaded,workload,&actual)==HENKA_SUCCESS &&
        actual==workload;
    if (file && fclose(file)!=0) ok=false;
    file=NULL;
    henka_authoring_mesh_destroy(loaded);loaded=NULL;
    /* A hostile declaration must not cause a huge table allocation. */
    if (ok)
    {
#ifdef _WIN32
        if (tmpfile_s(&file)!=0) file=NULL;
#else
        file=tmpfile();
#endif
        ok=file!=NULL;
    }
    if (ok) ok=fwrite("HAMS",4U,1U,file)==1U && test_write_u32(file,8U) &&
        test_write_u32(file,3U) && test_write_u32(file,3U) &&
        test_write_u32(file,1U) && test_write_u32(file,3U) &&
        test_write_u32(file,0U) && test_write_u32(file,0U) && test_write_u32(file,0U) &&
        test_write_u32(file,1U) && test_write_u32(file,1U) && test_write_u32(file,1U) &&
        test_write_u32(file,UINT32_MAX) && test_write_u32(file,UINT32_MAX) &&
        test_write_u32(file,UINT32_MAX) && fflush(file)==0 && fseek(file,0L,SEEK_SET)==0;
    if (ok)
    {
        henka_memory_test_fail_larger_than(4096U);
        const henka_result result=henka_authoring_mesh_read_stream_new(file,true,&loaded);
        henka_memory_test_disable_failures();
        ok=result==HENKA_ERROR_INVALID_ARGUMENT && loaded==NULL;
    }
    if (file && fclose(file)!=0) ok=false;
    henka_authoring_mesh_destroy(loaded);
    henka_authoring_mesh_destroy(mesh);
    return (ok && henka_memory_get_allocation_count()==baseline) ||
        fail("expandable material tables and hostile declarations");
}

static bool test_hams_v7_loads_with_implicit_default_material_slot(void)
{
    const char* path = "build/test_tmp/material_region_bindings_legacy_v7.hams";
    const henka_authoring_mesh_desc desc = {6U, 6U, 2U, 3U};
    FILE* file = test_open_file(path, "wb");
    henka_authoring_mesh* loaded = NULL;
    uint32_t slot_id = HENKA_AUTHORING_INVALID_ID;
    const bool fixture_written = file != NULL &&
        fwrite("HAMS", 4U, 1U, file) == 1U &&
        test_write_u32(file, 7U) &&
        test_write_u32(file, (uint32_t)desc.max_vertices) &&
        test_write_u32(file, (uint32_t)desc.max_edges) &&
        test_write_u32(file, (uint32_t)desc.max_faces) &&
        test_write_u32(file, (uint32_t)desc.max_face_corners) &&
        test_write_u32(file, 0U) && test_write_u32(file, 0U) &&
        test_write_u32(file, 0U) &&
        test_write_u32(file, 1U) && test_write_u32(file, 1U) &&
        test_write_u32(file, 1U);
    bool ok = fixture_written;

    if (file != NULL && fclose(file) != 0)
    {
        ok = false;
    }
    if (!ok ||
        henka_authoring_mesh_load_file_new(path, &loaded) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_material_slot_count(loaded) != 1U ||
        henka_authoring_mesh_get_region_material_slot(loaded, 17U, &slot_id) != HENKA_SUCCESS ||
        slot_id != HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID ||
        !henka_authoring_mesh_validate(loaded))
    {
        ok = false;
    }
    henka_authoring_mesh_destroy(loaded);
    return ok ? 1 : fail("HAMS v7 implicit default material slot");
}

static int test_render_sections_follow_material_slot_bindings(void)
{
    const henka_authoring_mesh_desc desc = {4U, 5U, 2U, 3U};
    const henka_vec3 positions[4] = {
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};
    const size_t first_corners[3] = {0U, 1U, 2U};
    const size_t second_corners[3] = {0U, 2U, 3U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[4];
    henka_authoring_face_id face_id;
    henka_authoring_render_vertex render_vertices[6];
    uint32_t indices[6];
    henka_authoring_render_section sections[2];
    henka_authoring_render_data render;
    henka_authoring_material_slot_id first_slot = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_material_slot_id second_slot = HENKA_AUTHORING_INVALID_ID;
    size_t index;
    int ok = 0;

    memset(&render, 0, sizeof(render));
    render.vertices = render_vertices;
    render.vertex_capacity = sizeof(render_vertices) / sizeof(render_vertices[0]);
    render.indices = indices;
    render.index_capacity = sizeof(indices) / sizeof(indices[0]);
    render.sections = sections;
    render.section_capacity = sizeof(sections) / sizeof(sections[0]);

    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < 4U; ++index)
    {
        if (henka_authoring_mesh_add_vertex(
                mesh,
                positions[index],
                (henka_vec2){0.0f, 0.0f},
                0U,
                &vertices[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    {
        henka_authoring_vertex_id first_face[3];
        henka_authoring_vertex_id second_face[3];
        for (index = 0U; index < 3U; ++index)
        {
            first_face[index] = vertices[first_corners[index]];
            second_face[index] = vertices[second_corners[index]];
        }
        if (henka_authoring_mesh_add_face(
                mesh, first_face, 3U, 29U, false, &face_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_face(
                mesh, second_face, 3U, 17U, false, &face_id) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_material_slot(
                mesh, "materials/paint/red.material", &first_slot) != HENKA_SUCCESS ||
            henka_authoring_mesh_add_material_slot(
                mesh, "materials/metal/blue.material", &second_slot) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_region_material_slot(mesh, 17U, first_slot) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_region_material_slot(mesh, 29U, second_slot) != HENKA_SUCCESS ||
            henka_authoring_mesh_evaluate(mesh, &render) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }

    if (render.vertex_count != 6U || render.index_count != 6U ||
        render.section_count != 2U ||
        sections[0].material_slot_id != first_slot ||
        sections[0].first_index != 0U || sections[0].index_count != 3U ||
        sections[1].material_slot_id != second_slot ||
        sections[1].first_index != 3U || sections[1].index_count != 3U)
    {
        goto cleanup;
    }
    for (index = 0U; index < render.index_count; ++index)
    {
        const uint32_t expected_region = index < 3U ? 17U : 29U;
        if (indices[index] >= render.vertex_count ||
            render_vertices[indices[index]].material_region != expected_region)
        {
            goto cleanup;
        }
    }

    {
        henka_authoring_render_vertex vertices_before[6];
        uint32_t indices_before[6];
        henka_authoring_render_section sections_before[2];
        memcpy(vertices_before, render_vertices, sizeof(vertices_before));
        memcpy(indices_before, indices, sizeof(indices_before));
        memcpy(sections_before, sections, sizeof(sections_before));
        render.vertex_count = 101U;
        render.index_count = 103U;
        render.section_count = 107U;
        render.section_capacity = 1U;
        if (henka_authoring_mesh_evaluate(mesh, &render) != HENKA_ERROR_LIMIT ||
            render.vertex_count != 0U || render.index_count != 0U ||
            render.section_count != 0U ||
            memcmp(vertices_before, render_vertices, sizeof(vertices_before)) != 0 ||
            memcmp(indices_before, indices, sizeof(indices_before)) != 0 ||
            memcmp(sections_before, sections, sizeof(sections_before)) != 0)
        {
            goto cleanup;
        }
    }
    ok = 1;

cleanup:
    henka_authoring_mesh_destroy(mesh);
    return ok ? 1 : fail("render sections follow canonical material slot bindings");
}

static bool test_rgba_export(void)
{
    const unsigned char rgba[]={1,2,3,4,5,6,7,8};
    const unsigned char expected[]={0,0,2,0,0,0,0,0,0,0,0,0,1,0,2,0,32,40,3,2,1,4,7,6,5,8};
    const char* path="build/test_tmp/authoring_rgba.tga";
    if (henka_authoring_save_tga(path,rgba,sizeof(rgba),1,2)!=HENKA_SUCCESS ||
        henka_authoring_save_tga(path,rgba,sizeof(rgba)-1,1,2)!=HENKA_ERROR_INVALID_ARGUMENT)
        return false;
    FILE* file=test_open_file(path,"rb");
    if (!file) return false;
    unsigned char actual[sizeof(expected)+1];
    const bool ok=fread(actual,1,sizeof(actual),file)==sizeof(expected) && feof(file) &&
        !ferror(file) && memcmp(actual,expected,sizeof(expected))==0;
    const bool closed=fclose(file)==0;
    return remove(path)==0 && closed && ok;
}

/* Exercise long-lived maps with many generations of logical IDs, including
 * wrapped collision clusters, while the physical mesh remains small. The
 * surviving triangle and its shared edge must never change identity. */
static int test_logical_id_lookup_churn(void)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 4U};
    const size_t before = henka_memory_get_allocation_count();
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[4];
    henka_authoring_face_id permanent_face;
    henka_authoring_edge_id permanent_edges[3];
    henka_authoring_vertex_id old_vertex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id old_face = HENKA_AUTHORING_INVALID_ID;
    int passed = 0;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
        return fail("logical lookup churn create");
    for (size_t i = 0U; i < 3U; ++i)
        if (henka_authoring_mesh_add_vertex(mesh, (henka_vec3){(float)i, (float)(i == 1U), 0.0f},
                (henka_vec2){0}, 0U, &vertices[i]) != HENKA_SUCCESS)
            goto cleanup;
    if (henka_authoring_mesh_add_face(mesh, vertices, 3U, 0U, true, &permanent_face) != HENKA_SUCCESS)
        goto cleanup;
    memcpy(permanent_edges, henka_authoring_mesh_get_face(mesh, permanent_face)->edges,
        sizeof(permanent_edges));
    for (size_t i = 0U; i < 4096U; ++i)
    {
        henka_authoring_face_id temporary_face;
        henka_authoring_edge_id temporary_edges[3];
        size_t physical;
        if (henka_authoring_mesh_add_vertex(mesh, (henka_vec3){0.0f, -1.0f, (float)i},
                (henka_vec2){0}, 0U, &vertices[3]) != HENKA_SUCCESS ||
            (old_vertex != HENKA_AUTHORING_INVALID_ID && vertices[3] <= old_vertex) ||
            henka_authoring_mesh_get_vertex_slot(mesh, vertices[3], &physical) != HENKA_SUCCESS ||
            physical != 3U)
            goto cleanup;
        const henka_authoring_vertex_id triangle[] = {vertices[1], vertices[0], vertices[3]};
        if (henka_authoring_mesh_add_face(mesh, triangle, 3U, 0U, true, &temporary_face) != HENKA_SUCCESS ||
            (old_face != HENKA_AUTHORING_INVALID_ID && temporary_face <= old_face))
            goto cleanup;
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, temporary_face);
        if (!face || face->edges[0] != permanent_edges[0])
            goto cleanup;
        memcpy(temporary_edges, face->edges, sizeof(temporary_edges));
        if (henka_authoring_mesh_remove_face(mesh, temporary_face) != HENKA_SUCCESS ||
            henka_authoring_mesh_remove_vertex(mesh, vertices[3]) != HENKA_SUCCESS ||
            henka_authoring_mesh_get_face(mesh, temporary_face) != NULL ||
            henka_authoring_mesh_get_vertex(mesh, vertices[3]) != NULL ||
            henka_authoring_mesh_get_edge(mesh, temporary_edges[1]) != NULL ||
            henka_authoring_mesh_get_edge(mesh, temporary_edges[2]) != NULL ||
            !henka_authoring_mesh_validate(mesh))
            goto cleanup;
        const henka_authoring_face* original = henka_authoring_mesh_get_face(mesh, permanent_face);
        if (!original || memcmp(original->edges, permanent_edges, sizeof(permanent_edges)) != 0)
            goto cleanup;
        for (size_t edge = 0U; edge < 3U; ++edge)
        {
            const henka_authoring_edge* permanent = henka_authoring_mesh_get_edge(mesh, permanent_edges[edge]);
            if (!permanent || permanent->face_count != 1U || permanent->faces[0] != permanent_face)
                goto cleanup;
        }
        old_vertex = vertices[3];
        old_face = temporary_face;
    }
    passed = 1;
cleanup:
    henka_authoring_mesh_destroy(mesh);
    return passed && henka_memory_get_allocation_count() == before ? 1 : fail("logical lookup churn");
}

static int test_large_polygon_hard_endpoint_smoothing(void)
{
    enum { CORNERS = 64 };
    const henka_authoring_mesh_desc desc = {CORNERS + 1U, CORNERS + 2U, 2U, CORNERS};
    const size_t before = henka_memory_get_allocation_count();
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id ids[CORNERS], tip;
    henka_authoring_face_id polygon, adjacent;
    henka_authoring_render_vertex vertices[CORNERS + 3U];
    uint32_t indices[(CORNERS - 1U) * 3U];
    henka_authoring_render_data render = {0};
    henka_vec3 polygon_normal, adjacent_normal, shared_normal;
    int passed = 0;
    if (henka_authoring_mesh_create(&desc, &mesh) != HENKA_SUCCESS)
        return fail("large polygon smoothing create");
    for (size_t i = 0U; i < CORNERS; ++i)
    {
        const double a = 6.283185307179586 * (double)i / CORNERS;
        if (henka_authoring_mesh_add_vertex(mesh,
                (henka_vec3){(float)cos(a), (float)sin(a), 0.0f},
                (henka_vec2){0}, 0U, &ids[i]) != HENKA_SUCCESS)
            goto cleanup;
    }
    if (henka_authoring_mesh_add_face(mesh, ids, CORNERS, 0U, true, &polygon) != HENKA_SUCCESS ||
        henka_authoring_mesh_add_vertex(mesh, (henka_vec3){1.0f, 0.0f, 1.0f},
            (henka_vec2){0}, 0U, &tip) != HENKA_SUCCESS)
        goto cleanup;
    {
        const henka_authoring_vertex_id tri[] = {ids[1], ids[0], tip};
        if (henka_authoring_mesh_add_face(mesh, tri, 3U, 0U, true, &adjacent) != HENKA_SUCCESS)
            goto cleanup;
    }
    const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, polygon);
    if (!face ||
        henka_authoring_mesh_set_edge_hard(mesh, face->edges[CORNERS - 1U], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_set_edge_hard(mesh, face->edges[17], true) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_normal(mesh, polygon, &polygon_normal) != HENKA_SUCCESS ||
        henka_authoring_mesh_get_face_normal(mesh, adjacent, &adjacent_normal) != HENKA_SUCCESS)
        goto cleanup;
    shared_normal = henka_vec3_normalize(henka_vec3_add(polygon_normal, adjacent_normal));
    render.vertices = vertices;
    render.vertex_capacity = CORNERS + 3U;
    render.indices = indices;
    render.index_capacity = (CORNERS - 1U) * 3U;
    if (henka_authoring_mesh_evaluate(mesh, &render) != HENKA_SUCCESS ||
        render.vertex_count != CORNERS + 3U ||
        render.index_count != (CORNERS - 1U) * 3U)
        goto cleanup;
    /* Hard endpoint zero excludes the large polygon's contribution, but
     * the separate adjacent face still contributes. Endpoint one is smooth.
     * A hard boundary vertex without another face uses its polygon normal. */
    if (henka_vec3_dot(vertices[0].normal, adjacent_normal) < 0.99999f ||
        henka_vec3_dot(vertices[CORNERS + 1U].normal, adjacent_normal) < 0.99999f ||
        henka_vec3_dot(vertices[1].normal, shared_normal) < 0.99999f ||
        henka_vec3_dot(vertices[CORNERS].normal, shared_normal) < 0.99999f ||
        henka_vec3_dot(vertices[CORNERS - 1U].normal, polygon_normal) < 0.99999f)
        goto cleanup;
    passed = 1;
cleanup:
    henka_authoring_mesh_destroy(mesh);
    return passed && henka_memory_get_allocation_count() == before ? 1 :
        fail("large polygon smoothing hard endpoint isolation");
}

static int test_explicit_mesh_reserve_transaction(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc tight={4U,4U,1U,4U},expanded={4U,5U,2U,4U};
    const henka_authoring_mesh_desc impossible={SIZE_MAX,5U,2U,4U};
    henka_authoring_mesh *mesh=NULL,*before=NULL,*grown=NULL;
    henka_authoring_mesh_history* history=NULL;
    henka_authoring_face_id face=0;henka_authoring_edge_id edge=0;
    henka_authoring_material_slot_id material=0,slot=0;
    henka_authoring_modeling_report report={0};
    henka_authoring_triangle_geometry a={0},b={0};
    bool ok=false;size_t rejected=0;
    if(henka_authoring_mesh_create_plane(&tight,2.0f,2.0f,&mesh)!=HENKA_SUCCESS||
       henka_authoring_mesh_get_face_id_at(mesh,0,&face)!=HENKA_SUCCESS||
       henka_authoring_mesh_get_edge_id_at(mesh,0,&edge)!=HENKA_SUCCESS||
       henka_authoring_mesh_set_edge_hard(mesh,edge,true)!=HENKA_SUCCESS||
       henka_authoring_mesh_set_edge_seam(mesh,edge,true)!=HENKA_SUCCESS||
       henka_authoring_mesh_set_face_corner_uv(mesh,face,0,(henka_vec2){0.125f,0.375f})!=HENKA_SUCCESS||
       henka_authoring_mesh_add_material_slot(mesh,"assets/materials/reserve.hmat",&material)!=HENKA_SUCCESS||
       henka_authoring_mesh_set_region_material_slot(mesh,0,material)!=HENKA_SUCCESS||
       henka_authoring_mesh_clone(mesh,&before)!=HENKA_SUCCESS||
       henka_authoring_mesh_history_create(mesh,4U,&history)!=HENKA_SUCCESS||
       henka_authoring_mesh_export_triangle_geometry(mesh,&a)!=HENKA_SUCCESS)goto done;
    if(henka_authoring_mesh_triangulate_face(mesh,face,&report)!=HENKA_ERROR_LIMIT||
       !test_authoring_mesh_content_equal(mesh,before)||
       henka_authoring_mesh_reserve(mesh,&impossible)!=HENKA_ERROR_LIMIT||
       !test_authoring_mesh_content_equal(mesh,before))goto done;
    /* No-op including a smaller reserve must be allocation-free. */
    henka_memory_test_fail_after(0U);
    const henka_result same=henka_authoring_mesh_reserve(mesh,&tight);
    henka_memory_test_disable_failures();
    if(same!=HENKA_SUCCESS||!test_authoring_mesh_content_equal(mesh,before))goto done;
    for(size_t fail_at=0;fail_at<1024U;++fail_at)
    {
        const size_t live=henka_memory_get_allocation_count();
        henka_memory_test_fail_after(fail_at);
        const henka_result result=henka_authoring_mesh_reserve(mesh,&expanded);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS)break;
        if(result!=HENKA_ERROR_OUT_OF_MEMORY||henka_memory_get_allocation_count()!=live||
           !test_authoring_mesh_content_equal(mesh,before))goto done;
        ++rejected;
    }
    const henka_authoring_mesh_desc actual=henka_authoring_mesh_get_desc(mesh);
    const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,edge);
    const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,face);
    if(!rejected||memcmp(&actual,&expanded,sizeof(actual))||
       !e||!e->hard||!e->seam||!f||f->corner_count!=4||
       f->uvs[0].x!=0.125f||f->uvs[0].y!=0.375f||
       henka_authoring_mesh_get_region_material_slot(mesh,0,&slot)!=HENKA_SUCCESS||slot!=material||
       henka_authoring_mesh_export_triangle_geometry(mesh,&b)!=HENKA_SUCCESS||
       a.vertex_count!=b.vertex_count||a.index_count!=b.index_count||
       memcmp(a.positions,b.positions,a.vertex_count*sizeof(*a.positions))||
       memcmp(a.indices,b.indices,a.index_count*sizeof(*a.indices))||
       henka_authoring_mesh_history_checkpoint(history,mesh)!=HENKA_SUCCESS||
       henka_authoring_mesh_history_undo(history,mesh)!=HENKA_SUCCESS||
       !test_authoring_mesh_content_equal(mesh,before)||
       henka_authoring_mesh_history_redo(history,mesh)!=HENKA_SUCCESS||
       henka_authoring_mesh_clone(mesh,&grown)!=HENKA_SUCCESS||
       henka_authoring_mesh_triangulate_face(mesh,face,&report)!=HENKA_SUCCESS||
       !henka_authoring_mesh_validate(mesh)||henka_authoring_mesh_get_counts(mesh).faces!=2U||
       henka_authoring_mesh_get_counts(mesh).vertices!=4U||!henka_authoring_mesh_get_face(mesh,face))goto done;
    fprintf(stderr,"Reserve rejected %zu injected allocation failures atomically; tight quad triangulates after exact growth.\n",rejected);
    ok=true;
done:
    henka_memory_test_disable_failures();
    henka_authoring_triangle_geometry_destroy(&a);henka_authoring_triangle_geometry_destroy(&b);
    henka_authoring_mesh_history_destroy(history);henka_authoring_mesh_destroy(grown);
    henka_authoring_mesh_destroy(before);henka_authoring_mesh_destroy(mesh);
    return ok&&henka_memory_get_allocation_count()==baseline?1:fail("explicit transactional mesh reserve");
}
#define STITCH_REQUIRE(x) do { if (!(x)) { fprintf(stderr,"stitch line %d: %s\n",__LINE__,#x); abort(); } } while(0)
static henka_authoring_edge_id stitch_test_edge(const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id a,henka_authoring_vertex_id b)
{
    for (size_t i=0U;i<henka_authoring_mesh_get_vertex_edge_count(mesh,a);++i)
    {
        henka_authoring_edge_id id;
        STITCH_REQUIRE(henka_authoring_mesh_get_vertex_edge_at(mesh,a,i,&id)==HENKA_SUCCESS);
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,id);
        if (e->vertices[0]==b || e->vertices[1]==b) return id;
    }
    return HENKA_AUTHORING_INVALID_ID;
}
static bool test_stitch_exact_open_interfaces(void)
{
    const size_t before_allocations=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc desc={32,64,32,4};
    henka_authoring_mesh* m=NULL;
    STITCH_REQUIRE(henka_authoring_mesh_create(&desc,&m)==HENKA_SUCCESS);
    henka_authoring_vertex_id v[2][2][4];
    henka_authoring_face_id faces[2][5];
    const henka_vec2 xy[]={{-1,-1},{1,-1},{1,1},{-1,1}};
    for (size_t side=0;side<2;++side)
    {
        for (size_t ring=0;ring<2;++ring)
            for (size_t i=0;i<4;++i)
                STITCH_REQUIRE(henka_authoring_mesh_add_vertex(m,(henka_vec3){xy[i].x,xy[i].y,
                    (float)side+(float)ring-1.0f},xy[i],(uint32_t)side,&v[side][ring][i])==HENKA_SUCCESS);
        for (size_t i=0;i<4;++i)
        {
            const size_t j=(i+1)%4U;
            const henka_authoring_vertex_id f[]={v[side][0][i],v[side][0][j],v[side][1][j],v[side][1][i]};
            STITCH_REQUIRE(henka_authoring_mesh_add_face(m,f,4,(uint32_t)side,true,&faces[side][i])==HENKA_SUCCESS);
            for (size_t c=0;c<4;++c)
                STITCH_REQUIRE(henka_authoring_mesh_set_face_corner_uv(m,faces[side][i],c,
                    (henka_vec2){(float)c,(float)side+.25f})==HENKA_SUCCESS);
        }
        const henka_authoring_vertex_id cap_a[]={v[0][0][3],v[0][0][2],v[0][0][1],v[0][0][0]};
        const henka_authoring_vertex_id cap_b[]={v[1][1][0],v[1][1][1],v[1][1][2],v[1][1][3]};
        STITCH_REQUIRE(henka_authoring_mesh_add_face(m,side?cap_b:cap_a,4,(uint32_t)side,false,&faces[side][4])==HENKA_SUCCESS);
    }
    henka_authoring_material_slot_id materials[2];
    STITCH_REQUIRE(henka_authoring_mesh_add_material_slot(m,"materials/first.material",&materials[0])==HENKA_SUCCESS);
    STITCH_REQUIRE(henka_authoring_mesh_add_material_slot(m,"materials/second.material",&materials[1])==HENKA_SUCCESS);
    for (uint32_t i=0;i<2U;++i) STITCH_REQUIRE(henka_authoring_mesh_set_region_material_slot(m,i,materials[i])==HENKA_SUCCESS);
    henka_authoring_edge_id seam=stitch_test_edge(m,v[1][0][0],v[1][1][0]);
    STITCH_REQUIRE(henka_authoring_mesh_set_edge_seam(m,seam,true)==HENKA_SUCCESS);
    STITCH_REQUIRE(henka_authoring_mesh_set_edge_hard(m,seam,true)==HENKA_SUCCESS);
    const henka_authoring_edge_id retained=stitch_test_edge(m,v[0][1][0],v[0][1][1]);
    const henka_authoring_mesh_counts original=henka_authoring_mesh_get_counts(m);
    STITCH_REQUIRE(original.vertices==16 && original.faces==10 && original.edges==24);
    henka_authoring_topology_report topo;
    const henka_authoring_topology_options options=henka_authoring_topology_options_default();
    STITCH_REQUIRE(henka_authoring_topology_analyze(m,&options,&topo)==HENKA_SUCCESS);
    STITCH_REQUIRE(topo.connected_component_count==2U && topo.boundary_edge_count==8U && topo.coincident_vertex_pair_count==4U);
    henka_authoring_modeling_report report;
    henka_authoring_mesh* snapshot=NULL;
    STITCH_REQUIRE(henka_authoring_mesh_clone(m,&snapshot)==HENKA_SUCCESS);

    henka_authoring_mesh* capped=NULL;
    STITCH_REQUIRE(henka_authoring_mesh_clone(m,&capped)==HENKA_SUCCESS);
    henka_authoring_face_id cap;
    STITCH_REQUIRE(henka_authoring_mesh_add_face(capped,v[0][1],4,0,false,&cap)==HENKA_SUCCESS);
    STITCH_REQUIRE(henka_authoring_mesh_stitch_coincident_boundary_loops(capped,v[0][1],v[1][0],4,2,&report)!=HENKA_SUCCESS);
    STITCH_REQUIRE(henka_authoring_mesh_get_face(capped,cap)!=NULL);
    henka_authoring_mesh_destroy(capped);
    henka_authoring_mesh* overlapping=NULL;
    STITCH_REQUIRE(henka_authoring_mesh_clone(m,&overlapping)==HENKA_SUCCESS);
    for (size_t i=0;i<4;++i)
        STITCH_REQUIRE(henka_authoring_mesh_set_vertex_position(overlapping,v[1][1][i],
            (henka_vec3){xy[i].x,xy[i].y,-1})==HENKA_SUCCESS);
    STITCH_REQUIRE(henka_authoring_mesh_stitch_coincident_boundary_loops(overlapping,v[0][1],v[1][0],4,2,&report)!=HENKA_SUCCESS);
    STITCH_REQUIRE(henka_authoring_mesh_get_counts(overlapping).vertices==16);
    henka_authoring_mesh_destroy(overlapping);

    const henka_authoring_vertex_id bad[]={v[1][0][0],v[1][0][2],v[1][0][1],v[1][0][3]};
    STITCH_REQUIRE(henka_authoring_mesh_stitch_coincident_boundary_loops(m,v[0][1],bad,4,2,&report)!=HENKA_SUCCESS);
    STITCH_REQUIRE(henka_authoring_mesh_get_counts(m).vertices==16 && !report.changed);
    const size_t stable_allocations=henka_memory_get_allocation_count();
    size_t failures=0;
    for (;;++failures)
    {
        henka_memory_test_fail_after(failures);
        const henka_result r=henka_authoring_mesh_stitch_coincident_boundary_loops(m,v[0][1],v[1][0],4,2,&report);
        henka_memory_test_disable_failures();
        if (r==HENKA_SUCCESS) break;
        STITCH_REQUIRE(r==HENKA_ERROR_OUT_OF_MEMORY && !report.changed);
        STITCH_REQUIRE(henka_memory_get_allocation_count()==stable_allocations);
        STITCH_REQUIRE(test_authoring_mesh_content_equal(m,snapshot));
        STITCH_REQUIRE(failures<1000); /* bounded injected test effort, not a product limit */
    }
    printf("allocation rollback boundaries: %zu\n",failures);
    STITCH_REQUIRE(report.changed && report.removed_vertices==4 && report.removed_edges==4 && report.removed_faces==0);
    STITCH_REQUIRE(henka_authoring_topology_analyze(m,&options,&topo)==HENKA_SUCCESS);
    STITCH_REQUIRE(topo.connected_component_count==1U && topo.boundary_edge_count==0U &&
        topo.coincident_vertex_pair_count==0U && topo.inconsistent_winding_edge_count==0U &&
        topo.duplicate_face_count==0U && topo.degenerate_face_count==0U && topo.quad_count==10U);
    STITCH_REQUIRE(stitch_test_edge(m,v[0][1][0],v[0][1][1])==retained);
    seam=stitch_test_edge(m,v[0][1][0],v[1][1][0]);
    STITCH_REQUIRE(henka_authoring_mesh_get_edge(m,seam)->hard && henka_authoring_mesh_get_edge(m,seam)->seam);
    for (size_t side=0;side<2;++side)
        for (size_t i=0;i<5;++i)
        {
            const henka_authoring_face* f=henka_authoring_mesh_get_face(m,faces[side][i]);
            STITCH_REQUIRE(f && f->corner_count==4 && f->material_region==side && f->smooth==(i<4));
            if (i<4)
                for (size_t c=0;c<4;++c)
                    STITCH_REQUIRE(f->uvs[c].x==(float)c && f->uvs[c].y==(float)side+.25f);
        }
    STITCH_REQUIRE(henka_authoring_mesh_validate(m));
    for (uint32_t i=0;i<2U;++i)
    {
        henka_authoring_material_slot_id actual=HENKA_AUTHORING_INVALID_ID;
        STITCH_REQUIRE(henka_authoring_mesh_get_region_material_slot(m,i,&actual)==HENKA_SUCCESS && actual==materials[i]);
    }
    FILE* stream=test_owned_mesh_stream();henka_authoring_mesh* loaded=NULL;
    STITCH_REQUIRE(stream && henka_authoring_mesh_write_stream(m,stream)==HENKA_SUCCESS &&
        fflush(stream)==0 && fseek(stream,0,SEEK_SET)==0 &&
        henka_authoring_mesh_read_stream_new(stream,true,&loaded)==HENKA_SUCCESS);
    STITCH_REQUIRE(fclose(stream)==0);
    STITCH_REQUIRE(test_authoring_mesh_content_equal(m,loaded));
    henka_authoring_mesh_destroy(loaded);
    printf("exact interface stitch: components 2->%zu, boundaries 8->%zu, coincident pairs 4->%zu, %zu quads retained, UV/material/IDs/seams pass\n",
        topo.connected_component_count,topo.boundary_edge_count,topo.coincident_vertex_pair_count,topo.quad_count);
    henka_authoring_mesh_destroy(snapshot);
    henka_authoring_mesh_destroy(m);
    STITCH_REQUIRE(henka_memory_get_allocation_count()==before_allocations);
    return true;
}

#undef STITCH_REQUIRE

int main(void)
{
    return test_stitch_exact_open_interfaces() && test_explicit_mesh_reserve_transaction() && test_authoring_plane_front_winding() && test_extrusion_wall_uv_density() &&
        test_inset_bevel_uv_density() && test_rgba_export() &&
        test_dissolve_vertex_on_large_face_operation() &&
        test_dissolve_vertex_uv_seam_case(false) &&
        test_dissolve_vertex_uv_seam_case(true) &&
        test_dissolve_high_valence_vertex_operation() &&
        test_split_edge_on_large_face_operation() &&
        test_split_shared_edge_between_large_faces_operation() &&
        test_split_edge_respects_descriptor_capacity() &&
        test_split_many_loose_edges_operation() &&
        test_split_loose_edges_large_batch_scales() &&
        test_topology_and_evaluation() &&
        test_face_move_rejects_adjacent_face_collapse() &&
        test_extreme_bounds_remain_finite() &&
        test_evaluation_failure_clears_output_counts() &&
        test_face_operation_outputs_fail_closed() &&
        test_duplicate_face_propagates_allocation_failure() &&
        test_primitive_constructor_outputs_fail_closed() &&
        test_mesh_create_output_fails_closed() &&
        test_topology_add_outputs_fail_closed() &&
        test_query_outputs_fail_closed() &&
        test_history_create_output_fail_closed() &&
        test_rejection_and_tombstones() &&
        test_expandable_mesh_history() &&
        test_history_and_persistence() && test_modeling_operations() && test_face_flip_operation() &&
        test_face_flip_batch_operation() &&
        test_sparse_region_extrude_cap_identity() &&
        test_face_region_extrude_operation() &&
        test_face_region_extrude_allocation_tracks_selected_corners() &&
        test_poke_face_operation() &&
        test_poke_faces_operation() &&
        test_triangulate_face_operation() &&
        test_triangulate_face_on_closed_mesh_operation() &&
        test_rip_vertex_from_large_face_operation() &&
        test_connect_vertices_across_large_face_operation() &&
        test_authoring_operations_above_32_corners() &&
        test_triangulate_faces_operation() &&
        test_triangulate_adjacent_faces_operation() &&
        test_triangulate_vertex_touching_faces_operation() &&
        test_vertex_merge_operations() &&
        test_vertex_merge_input_limits() &&
        test_vertex_smooth_operation() &&
        test_vertex_topology_operations() &&
        test_interior_triangle_edge_flip_operation() &&
        test_vertex_bevel_operations() &&
        test_history_rejects_foreign_mesh() &&
        test_history_accepts_same_lineage_clone() &&
        test_boundary_edge_bevel_operation() && test_boundary_edge_batch_bevel_operation() &&
        test_same_face_boundary_edge_batch_bevel_operation() &&
        test_same_face_boundary_bevel_supports_large_configured_face() &&
        test_single_quad_face_cut_operation() &&
        test_multi_cut_single_quad_operation() &&
        test_interior_edge_bevel_operation() && test_multi_interior_edge_bevel_operation() &&
        test_connected_interior_edge_bevel_operation() &&
        test_branching_interior_edge_bevel_operation() &&
        test_boundary_edge_batch_extrude_operation() &&
        test_quad_strip_loop_cut_operation() &&
        test_multi_face_loop_cut_operation() &&
        test_quad_strip_multi_cut_operation() &&
        test_closed_quad_ring_multi_cut_operation() &&
        test_closed_quad_ring_loop_cut_operation() &&
        test_edge_loop_slide_operation() &&
        test_edge_loop_batch_slide_operation() &&
        test_uv_authoring() &&
        test_uv_global_packing() &&
        test_uv_planar_unwrap() &&
        test_uv_cylindrical_unwrap() &&
        test_uv_spherical_unwrap() && test_vertex_face_rip_operation() &&
        test_vertex_face_rip_batch_operation() && test_obj_export_round_trip() &&
        test_modeling_material_region_and_uv_continuity() &&
        test_bounded_primitive_constructors() &&
        test_large_segment_primitive_constructors() &&
        test_edge_dissolve_operation() &&
        test_disjoint_edge_dissolve_batch_operation() &&
        test_edge_delete_operation() &&
        test_face_delete_batch_operation() &&
        test_loose_edge_delete_batch_operation() &&
        test_delete_many_loose_edges_operation() &&
        test_delete_loose_edges_large_batch_scales() &&
        test_face_edge_delete_batch_operation() &&
        test_face_edge_delete_batch_supports_more_than_32_edges() &&
        test_face_edge_delete_rejects_disjoint_edges_from_same_face() &&
        test_face_edge_delete_batch_scales_with_batch_size() &&
        test_vertex_extrude_operation() &&
        test_interior_vertex_batch_extrude_operation() &&
        test_connected_interior_vertex_region_extrude_operation() &&
        test_loose_vertex_extrude_operation() &&
        test_loose_vertex_batch_extrude_operation() &&
        test_boundary_vertex_batch_extrude_operation() &&
        test_vertex_extrude_boundary_fan_operation() &&
        test_vertex_extrude_supports_configured_large_face() &&
        test_skewed_loose_edge_extrude_uv() && test_loose_edge_extrude_operation() &&
        test_loose_edge_extrude_batch_operation() &&
        test_loose_edge_extrude_large_mixed_material_batch_scales() &&
        test_loose_edge_extrude_batch_rejection_coverage() &&
        test_loose_edge_split_operation() &&
        test_loose_edge_split_batch_operation() &&
        test_face_edge_split_operation() &&
        test_interior_edge_split_operation() &&
        test_disjoint_face_edge_batch_split_operation() &&
        test_disjoint_quad_strip_loop_cut_batch_operation() &&
        test_connected_quad_strip_loop_cut_batch_operation() &&
        test_boundary_edge_chain_split_operation() &&
        test_boundary_edge_chain_batch_split_operation() &&
        test_boundary_edge_chain_split_large_face_scales() &&
        test_boundary_edge_chain_batch_split_same_face_components() &&
        test_boundary_edge_chain_batch_split_many_components_scales() &&
        test_boundary_edge_extrude_operation(false) &&
        test_boundary_edge_extrude_operation(true) &&
        test_boundary_edge_extrude_supports_configured_large_face() &&
        test_interior_edge_extrude_operation() &&
        test_connected_interior_edge_extrude_operation() &&
        test_disjoint_interior_edge_extrude_operation() &&
        test_multi_path_interior_edge_extrude_operation() &&
        test_closed_interior_edge_loop_extrude_operation() &&
        test_multi_face_closed_interior_edge_loop_extrude_operation() &&
        test_generalized_closed_interior_edge_fan_extrude_operation() &&
        test_boundary_edge_chain_extrude_operation() &&
        test_boundary_edge_chain_extrude_supports_configured_large_face() &&
        test_boundary_edge_chain_batch_extrude_large_selection_scales() &&
        test_boundary_edge_chain_batch_extrude_many_components_scales() &&
        test_boundary_edge_chain_batch_extrude_operation() &&
        test_boundary_bridge_preserves_geometric_tolerance() &&
        test_boundary_edge_bridge_operation() &&
        test_boundary_edge_bridge_supports_configured_large_faces() &&
        test_boundary_edge_chain_bridge_operation() &&
        test_boundary_edge_chain_bridge_supports_configured_large_faces() &&
        test_boundary_edge_chain_bridge_supports_more_than_32_edges() &&
        test_boundary_edge_chain_bridge_large_batch_scales() &&
        test_closed_boundary_loop_bridge_operation() &&
        test_boundary_edge_chain_pair_batch_bridge_operation() &&
        test_boundary_loop_fill_operation() &&
        test_large_boundary_loop_fill_operation() &&
        test_boundary_loop_batch_fill_operation() &&
        test_logical_identity_reuse_and_history() &&
        test_logical_id_lookup_churn() &&
        test_large_polygon_hard_endpoint_smoothing() &&
        test_authoring_mesh_save_near_windows_path_limit() &&
        test_save_propagates_parent_directory_errors() &&
        test_persistence_versions_and_malformed() &&
        test_loose_component_representation_and_persistence() &&
        test_hams_loose_topology_versioning() &&
        test_material_region_bindings_roundtrip_and_history() &&
        test_large_native_vertex_slot_reuse() &&
        test_geometry_representation_capacity() &&
        test_hams_single_reserve_and_preflight() &&
        test_expandable_material_tables() &&
        test_hams_v7_loads_with_implicit_default_material_slot() &&
        test_render_sections_follow_material_slot_bindings() ? 0 : 1;
}

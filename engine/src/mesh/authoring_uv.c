#include <henka/authoring_uv.h>

#include <math.h>
#include <float.h>
#include <stdlib.h>
#include <stdint.h>

#include <henka/memory.h>

#include "../core/checked.h"

static bool uv_finite_vec2(henka_vec2 value)
{
    return isfinite(value.x) && isfinite(value.y);
}

static henka_result uv_commit(henka_authoring_mesh* mesh, henka_authoring_mesh* candidate)
{
    henka_result result = henka_authoring_mesh_copy(mesh, candidate);
    henka_authoring_mesh_destroy(candidate);
    return result;
}

static bool uv_face_valid(const henka_authoring_mesh* mesh, henka_authoring_face_id face_id)
{
    const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_id);
    size_t corner;
    if (face == NULL || face->uvs == NULL)
    {
        return false;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        if (!uv_finite_vec2(face->uvs[corner]))
        {
            return false;
        }
    }
    return true;
}

static size_t uv_face_id_hash(
    henka_authoring_face_id face_id,
    size_t capacity)
{
    uint64_t key = (uint64_t)face_id * UINT64_C(0x9e3779b97f4a7c15);
    key ^= key >> 30U;
    key *= UINT64_C(0xbf58476d1ce4e5b9);
    key ^= key >> 27U;
    return (size_t)(key & (uint64_t)(capacity - 1U));
}

static bool uv_face_id_set_contains(
    const henka_authoring_face_id* seen_ids,
    size_t capacity,
    henka_authoring_face_id face_id)
{
    size_t probe;
    size_t attempt;

    if (seen_ids == NULL || capacity == 0U || face_id == HENKA_AUTHORING_INVALID_ID)
    {
        return false;
    }
    probe = uv_face_id_hash(face_id, capacity);
    for (attempt = 0U; attempt < capacity; ++attempt)
    {
        if (seen_ids[probe] == 0U)
        {
            return false;
        }
        if (seen_ids[probe] == face_id)
        {
            return true;
        }
        probe = (probe + 1U) & (capacity - 1U);
    }
    return false;
}

static bool uv_face_id_set_insert(
    henka_authoring_face_id* seen_ids,
    size_t capacity,
    henka_authoring_face_id face_id)
{
    size_t probe;
    size_t attempt;

    if (seen_ids == NULL || capacity == 0U || face_id == HENKA_AUTHORING_INVALID_ID)
    {
        return false;
    }
    probe = uv_face_id_hash(face_id, capacity);
    for (attempt = 0U; attempt < capacity; ++attempt)
    {
        if (seen_ids[probe] == 0U || seen_ids[probe] == face_id)
        {
            seen_ids[probe] = face_id;
            return true;
        }
        probe = (probe + 1U) & (capacity - 1U);
    }
    return false;
}

static henka_result uv_collect_island(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id seed_face_id,
    henka_authoring_face_id** out_face_ids,
    size_t* out_face_count)
{
    const henka_authoring_mesh_counts counts = mesh == NULL
        ? (henka_authoring_mesh_counts){0U, 0U, 0U}
        : henka_authoring_mesh_get_counts(mesh);
    henka_authoring_face_id* face_ids = NULL;
    henka_authoring_face_id* seen_ids = NULL;
    size_t face_count = 0U;
    size_t set_capacity = 1U;
    size_t queue_index;

    if (mesh == NULL || out_face_ids == NULL || out_face_count == NULL ||
        seed_face_id == HENKA_AUTHORING_INVALID_ID || counts.faces == 0U ||
        counts.faces > SIZE_MAX / sizeof(*face_ids) ||
        counts.faces > SIZE_MAX / (2U * sizeof(*seen_ids)) ||
        !henka_authoring_mesh_validate(mesh) || !uv_face_valid(mesh, seed_face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    while (set_capacity < counts.faces * 2U)
    {
        if (set_capacity > SIZE_MAX / 2U)
        {
            return HENKA_ERROR_LIMIT;
        }
        set_capacity *= 2U;
    }
    face_ids = henka_calloc(counts.faces, sizeof(*face_ids));
    seen_ids = henka_calloc(set_capacity, sizeof(*seen_ids));
    if (face_ids == NULL || seen_ids == NULL)
    {
        henka_free(face_ids);
        henka_free(seen_ids);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    face_ids[face_count++] = seed_face_id;
    if (!uv_face_id_set_insert(seen_ids, set_capacity, seed_face_id))
    {
        henka_free(face_ids);
        henka_free(seen_ids);
        return HENKA_ERROR_LIMIT;
    }
    for (queue_index = 0U; queue_index < face_count; ++queue_index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, face_ids[queue_index]);
        size_t corner;
        if (face == NULL || face->edges == NULL || !uv_face_valid(mesh, face->id))
        {
            henka_free(face_ids);
            henka_free(seen_ids);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                mesh, face->edges[corner]);
            size_t incident;
            if (edge == NULL || edge->face_count == 0U || edge->face_count > 2U)
            {
                henka_free(face_ids);
                henka_free(seen_ids);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (incident = 0U; incident < edge->face_count; ++incident)
            {
                henka_authoring_face_id neighbor_id = HENKA_AUTHORING_INVALID_ID;
                const henka_authoring_face* neighbor;
                if (henka_authoring_mesh_get_edge_face_at(
                        mesh, edge->id, incident, &neighbor_id) != HENKA_SUCCESS ||
                    neighbor_id == face->id)
                {
                    continue;
                }
                neighbor = henka_authoring_mesh_get_face(mesh, neighbor_id);
                if (neighbor == NULL || !uv_face_valid(mesh, neighbor_id))
                {
                    henka_free(face_ids);
                    henka_free(seen_ids);
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                if (!henka_authoring_mesh_faces_share_uv_seam(
                        mesh, face->id, neighbor_id) &&
                    !uv_face_id_set_contains(seen_ids, set_capacity, neighbor_id))
                {
                    if (face_count >= counts.faces)
                    {
                        henka_free(face_ids);
                        henka_free(seen_ids);
                        return HENKA_ERROR_LIMIT;
                    }
                    if (!uv_face_id_set_insert(seen_ids, set_capacity, neighbor_id))
                    {
                        henka_free(face_ids);
                        henka_free(seen_ids);
                        return HENKA_ERROR_LIMIT;
                    }
                    face_ids[face_count++] = neighbor_id;
                }
            }
        }
    }
    *out_face_ids = face_ids;
    *out_face_count = face_count;
    henka_free(seen_ids);
    return HENKA_SUCCESS;
}

static henka_result uv_apply_island_transform(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_vec2 scale,
    henka_vec2 offset)
{
    size_t face_index;

    for (face_index = 0U; face_index < face_count; ++face_index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, face_ids[face_index]);
        size_t corner;
        if (face == NULL || face->uvs == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_vec2 source = face->uvs[corner];
            const henka_vec2 value = {
                source.x * scale.x + offset.x,
                source.y * scale.y + offset.y};
            if (!uv_finite_vec2(value))
            {
                return HENKA_ERROR_NUMERIC_RANGE;
            }
            {
                const henka_result result = henka_authoring_mesh_set_face_corner_uv(
                    mesh, face_ids[face_index], corner, value);
                if (result != HENKA_SUCCESS)
                {
                    return result;
                }
            }
        }
    }
    return HENKA_SUCCESS;
}

bool henka_authoring_mesh_face_uvs_are_finite(const henka_authoring_mesh* mesh, henka_authoring_face_id face_id)
{
    return uv_face_valid(mesh, face_id);
}

static henka_vec2 uv_projection(henka_vec3 position, henka_authoring_uv_projection_axis axis)
{
    switch (axis)
    {
    case HENKA_AUTHORING_UV_PROJECT_X:
        return (henka_vec2){position.z, position.y};
    case HENKA_AUTHORING_UV_PROJECT_Y:
        return (henka_vec2){position.x, position.z};
    case HENKA_AUTHORING_UV_PROJECT_Z:
        return (henka_vec2){position.x, position.y};
    default:
        return (henka_vec2){0.0f, 0.0f};
    }
}

henka_result henka_authoring_mesh_project_face_uv(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_authoring_uv_projection_axis axis)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_face* source;
    henka_vec2* projected = NULL;
    henka_vec2 minimum = {0.0f, 0.0f};
    henka_vec2 maximum = {0.0f, 0.0f};
    size_t projected_bytes;
    size_t corner;
    henka_result result;
    if (mesh == NULL || axis > HENKA_AUTHORING_UV_PROJECT_Z || !uv_face_valid(mesh, face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source = henka_authoring_mesh_get_face(mesh, face_id);
    if (!henka_checked_size_multiply(
            source->corner_count, sizeof(*projected), &projected_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    projected = henka_malloc(projected_bytes);
    if (projected == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (corner = 0U; corner < source->corner_count; ++corner)
    {
        projected[corner] = uv_projection(
            henka_authoring_mesh_get_vertex(mesh, source->vertices[corner])->position, axis);
        if (corner == 0U || projected[corner].x < minimum.x) minimum.x = projected[corner].x;
        if (corner == 0U || projected[corner].y < minimum.y) minimum.y = projected[corner].y;
        if (corner == 0U || projected[corner].x > maximum.x) maximum.x = projected[corner].x;
        if (corner == 0U || projected[corner].y > maximum.y) maximum.y = projected[corner].y;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        for (corner = 0U; corner < source->corner_count; ++corner)
        {
            henka_vec2 value = {
                maximum.x - minimum.x > 0.000001f ?
                    (projected[corner].x - minimum.x) / (maximum.x - minimum.x) : 0.5f,
                maximum.y - minimum.y > 0.000001f ?
                    (projected[corner].y - minimum.y) / (maximum.y - minimum.y) : 0.5f};
            result = henka_authoring_mesh_set_face_corner_uv(candidate, face_id, corner, value);
            if (result != HENKA_SUCCESS) break;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(projected);
    return result;
}

henka_result henka_authoring_mesh_transform_face_uv(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_vec2 scale,
    henka_vec2 offset)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_face* source;
    size_t corner;
    henka_result result;
    if (mesh == NULL || !uv_finite_vec2(scale) || !uv_finite_vec2(offset) ||
        !uv_face_valid(mesh, face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source = henka_authoring_mesh_get_face(mesh, face_id);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        for (corner = 0U; corner < source->corner_count; ++corner)
        {
            const henka_vec2 uv = source->uvs[corner];
            result = henka_authoring_mesh_set_face_corner_uv(candidate, face_id, corner,
                (henka_vec2){uv.x * scale.x + offset.x, uv.y * scale.y + offset.y});
            if (result != HENKA_SUCCESS)
            {
                break;
            }
            if (!uv_finite_vec2(henka_authoring_mesh_get_face(candidate, face_id)->uvs[corner]))
            {
                result = HENKA_ERROR_NUMERIC_RANGE;
                break;
            }
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_transform_uv_island(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id seed_face_id,
    henka_vec2 scale,
    henka_vec2 offset)
{
    henka_authoring_face_id* face_ids = NULL;
    henka_authoring_mesh* candidate = NULL;
    size_t face_count = 0U;
    henka_result result;

    if (mesh == NULL || !uv_finite_vec2(scale) || !uv_finite_vec2(offset))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = uv_collect_island(mesh, seed_face_id, &face_ids, &face_count);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_clone(mesh, &candidate);
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_apply_island_transform(
            candidate, face_ids, face_count, scale, offset);
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(face_ids);
    return result;
}

static double uv_corner_turn(henka_vec2 a, henka_vec2 b, henka_vec2 c)
{
    return ((double)b.x - a.x) * ((double)c.y - a.y) -
        ((double)b.y - a.y) * ((double)c.x - a.x);
}

/* Check the rounded storage, allowing preexisting coincident corners and
 * collinear runs. A reflection must reverse every nonzero local turn. */
static bool uv_affine_preserves_corners(const henka_authoring_face* source,
    const henka_authoring_face* target, bool reflected)
{
    const size_t count = source->corner_count;
    for (size_t i = 0; i < count; ++i)
    {
        const size_t j = (i + 1U) % count;
        const size_t k = (j + 1U) % count;
        const henka_vec2* a = source->uvs;
        const henka_vec2* b = target->uvs;
        if ((a[i].x != a[j].x || a[i].y != a[j].y) &&
            b[i].x == b[j].x && b[i].y == b[j].y) return false;
        const double before = uv_corner_turn(a[i], a[j], a[k]);
        const double after = uv_corner_turn(b[i], b[j], b[k]);
        if (before != 0.0 && (after == 0.0 ||
            (((before < 0.0) != (after < 0.0)) != reflected))) return false;
    }
    return true;
}

henka_result henka_authoring_mesh_affine_uv(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id seed_face_id,
    bool whole_island,
    henka_vec2 scale,
    float radians,
    henka_vec2 pivot,
    henka_vec2 translation)
{
    henka_authoring_face_id* island = NULL;
    const henka_authoring_face_id* ids = &seed_face_id;
    size_t count = 1U;
    henka_authoring_mesh* candidate = NULL;
    henka_result result;
    double cosine, sine;
    if (mesh == NULL || !uv_finite_vec2(scale) || !isfinite(radians) ||
        !uv_finite_vec2(pivot) || !uv_finite_vec2(translation) ||
        scale.x == 0.0f || scale.y == 0.0f ||
        !henka_authoring_mesh_validate(mesh) || !uv_face_valid(mesh, seed_face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (whole_island)
    {
        result = uv_collect_island(mesh, seed_face_id, &island, &count);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        ids = island;
    }
    /* Match only exact binary32 representations of cardinal angles. */
    const float quarter = 1.5707963267948966f;
    if (fabsf(radians) == quarter)
    {
        cosine = 0.0;
        sine = copysign(1.0, radians);
    }
    else if (fabsf(radians) == 2.0f * quarter)
    {
        cosine = -1.0;
        sine = 0.0;
    }
    else
    {
        cosine = cos((double)radians);
        sine = sin((double)radians);
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (size_t i = 0U; i < count && result == HENKA_SUCCESS; ++i)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, ids[i]);
        if (face == NULL || !uv_face_valid(mesh, ids[i]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        for (size_t j = 0U; j < face->corner_count; ++j)
        {
            const double x = ((double)face->uvs[j].x - pivot.x) * scale.x;
            const double y = ((double)face->uvs[j].y - pivot.y) * scale.y;
            const double u = radians == 0.0f && scale.x == 1.0f
                ? (double)face->uvs[j].x + translation.x
                : cosine * x - sine * y + pivot.x + translation.x;
            const double v = radians == 0.0f && scale.y == 1.0f
                ? (double)face->uvs[j].y + translation.y
                : sine * x + cosine * y + pivot.y + translation.y;
            if (!isfinite(u) || !isfinite(v) || fabs(u) > FLT_MAX || fabs(v) > FLT_MAX)
            {
                result = HENKA_ERROR_NUMERIC_RANGE;
                break;
            }
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, ids[i], j, (henka_vec2){(float)u, (float)v});
            if (result != HENKA_SUCCESS)
            {
                break;
            }
        }
        if (result == HENKA_SUCCESS && !uv_affine_preserves_corners(face,
            henka_authoring_mesh_get_face(candidate, ids[i]), (scale.x < 0) != (scale.y < 0)))
        {
            result = HENKA_ERROR_NUMERIC_RANGE;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(island);
    return result;
}

static henka_result uv_measure_faces(const henka_authoring_mesh* mesh,
    const henka_authoring_face_id* ids, size_t count, henka_vec2* minimum, henka_vec2* maximum)
{
    henka_vec2 low = {FLT_MAX, FLT_MAX};
    henka_vec2 high = {-FLT_MAX, -FLT_MAX};
    if (!count) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; ++i)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, ids[i]);
        if (!face || !face->uvs || !face->corner_count) return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j = 0; j < face->corner_count; ++j)
        {
            const henka_vec2 uv = face->uvs[j];
            if (!uv_finite_vec2(uv)) return HENKA_ERROR_INVALID_ARGUMENT;
            if (uv.x < low.x) low.x = uv.x;
            if (uv.y < low.y) low.y = uv.y;
            if (uv.x > high.x) high.x = uv.x;
            if (uv.y > high.y) high.y = uv.y;
        }
    }
    *minimum = low;
    *maximum = high;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_get_uv_bounds(
    const henka_authoring_mesh* mesh, henka_authoring_face_id seed_face_id,
    bool whole_island, henka_vec2* out_minimum, henka_vec2* out_maximum)
{
    if (!mesh || !out_minimum || !out_maximum || out_minimum == out_maximum)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (!whole_island)
        return uv_measure_faces(mesh, &seed_face_id, 1U, out_minimum, out_maximum);
    henka_authoring_face_id* ids = NULL;
    size_t count = 0;
    henka_result result = uv_collect_island(mesh, seed_face_id, &ids, &count);
    if (result == HENKA_SUCCESS)
        result = uv_measure_faces(mesh, ids, count, out_minimum, out_maximum);
    henka_free(ids);
    return result;
}

/* Normalize against the original chart minimum before scaling. Direct
 * scale/offset arithmetic loses padding and detail through cancellation
 * for translated charts; binary32 extents can also overflow. */
static henka_result uv_apply_pack(
    const henka_authoring_mesh* source, henka_authoring_mesh* candidate,
    const henka_authoring_face_id* ids, size_t count,
    henka_vec2 minimum, double scale, double origin_x, double origin_y)
{
    for (size_t i = 0U; i < count; ++i)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(source, ids[i]);
        if (face == NULL || face->uvs == NULL)
            return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j = 0U; j < face->corner_count; ++j)
        {
            const double u = origin_x + ((double)face->uvs[j].x - minimum.x) * scale;
            const double v = origin_y + ((double)face->uvs[j].y - minimum.y) * scale;
            if (!isfinite(u) || !isfinite(v) || fabs(u) > FLT_MAX || fabs(v) > FLT_MAX)
                return HENKA_ERROR_NUMERIC_RANGE;
            const henka_vec2 packed = {(float)u, (float)v};
            if (packed.x < 0.0f || packed.y < 0.0f || packed.x > 1.0f || packed.y > 1.0f)
                return HENKA_ERROR_NUMERIC_RANGE;
            const henka_result result = henka_authoring_mesh_set_face_corner_uv(
                candidate, ids[i], j, packed);
            if (result != HENKA_SUCCESS)
                return result;
        }
        if (!uv_affine_preserves_corners(face,
                henka_authoring_mesh_get_face(candidate, ids[i]), false))
            return HENKA_ERROR_NUMERIC_RANGE;
    }
    return HENKA_SUCCESS;
}

static double uv_pack_scale(henka_vec2 minimum, henka_vec2 maximum, double width, double height)
{
    const double source_width = (double)maximum.x - minimum.x;
    const double source_height = (double)maximum.y - minimum.y;
    if (source_width > 0.0 && source_height > 0.0)
        return fmin(width / source_width, height / source_height);
    if (source_width > 0.0) return width / source_width;
    if (source_height > 0.0) return height / source_height;
    return 1.0;
}

henka_result henka_authoring_mesh_pack_face_uv(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    float padding)
{
    henka_authoring_mesh* candidate = NULL;
    henka_vec2 minimum = {0.0f, 0.0f};
    henka_vec2 maximum = {0.0f, 0.0f};
    henka_result result;
    if (mesh == NULL || !isfinite(padding) || padding < 0.0f || padding >= 0.5f ||
        !uv_face_valid(mesh, face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = uv_measure_faces(mesh, &face_id, 1U, &minimum, &maximum);
    if (result != HENKA_SUCCESS) return result;
    const double available = 1.0 - 2.0 * padding;
    const double scale = uv_pack_scale(minimum, maximum, available, available);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = uv_apply_pack(mesh, candidate, &face_id, 1U, minimum, scale, padding, padding);
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_pack_uv_island(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id seed_face_id,
    float padding)
{
    henka_authoring_face_id* face_ids = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_vec2 minimum = {0.0f, 0.0f};
    henka_vec2 maximum = {0.0f, 0.0f};
    size_t face_count = 0U;
    henka_result result;

    if (mesh == NULL || !isfinite(padding) || padding < 0.0f || padding >= 0.5f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = uv_collect_island(mesh, seed_face_id, &face_ids, &face_count);
    if (result == HENKA_SUCCESS)
        result = uv_measure_faces(mesh, face_ids, face_count, &minimum, &maximum);
    if (result == HENKA_SUCCESS)
    {
        const double available = 1.0 - 2.0 * padding;
        const double scale = uv_pack_scale(minimum, maximum, available, available);
        result = henka_authoring_mesh_clone(mesh, &candidate);
        if (result == HENKA_SUCCESS)
        {
            result = uv_apply_pack(mesh, candidate, face_ids, face_count,
                minimum, scale, padding, padding);
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(face_ids);
    return result;
}

typedef struct uv_island_layout
{
    henka_authoring_face_id* face_ids;
    size_t face_count;
    henka_vec2 minimum;
    henka_vec2 maximum;
    henka_authoring_uv_projection_axis axis;
} uv_island_layout;

static void uv_destroy_island_layouts(
    uv_island_layout* layouts,
    size_t layout_count)
{
    size_t index;
    if (layouts == NULL)
    {
        return;
    }
    for (index = 0U; index < layout_count; ++index)
    {
        henka_free(layouts[index].face_ids);
    }
    henka_free(layouts);
}

henka_result henka_authoring_mesh_pack_uv_islands(
    henka_authoring_mesh* mesh,
    float padding)
{
    const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(mesh);
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    uv_island_layout* layouts = NULL;
    henka_authoring_face_id* seen_ids = NULL;
    henka_authoring_mesh* candidate = NULL;
    size_t set_capacity = 1U;
    size_t island_count = 0U;
    size_t face_slot;
    size_t column_count;
    size_t row_count;
    size_t island_index;
    double interior_width = 0.0;
    double interior_height = 0.0;
    double cell_width = 0.0;
    double cell_height = 0.0;
    double available_width = 0.0;
    double available_height = 0.0;
    henka_result result = HENKA_SUCCESS;

    if (mesh == NULL || !isfinite(padding) || padding < 0.0f || padding >= 0.5f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (counts.faces == 0U)
    {
        return HENKA_SUCCESS;
    }
    if (counts.faces > SIZE_MAX / 2U)
    {
        return HENKA_ERROR_LIMIT;
    }
    while (set_capacity < counts.faces * 2U)
    {
        if (set_capacity > SIZE_MAX / 2U)
        {
            return HENKA_ERROR_LIMIT;
        }
        set_capacity *= 2U;
    }
    if (counts.faces > SIZE_MAX / sizeof(*layouts) ||
        set_capacity > SIZE_MAX / sizeof(*seen_ids))
    {
        return HENKA_ERROR_LIMIT;
    }
    layouts = henka_calloc(counts.faces, sizeof(*layouts));
    seen_ids = henka_calloc(set_capacity, sizeof(*seen_ids));
    if (layouts == NULL || seen_ids == NULL)
    {
        uv_destroy_island_layouts(layouts, island_count);
        henka_free(seen_ids);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_face_id* island_face_ids = NULL;
        size_t island_face_count = 0U;
        size_t face_index;

        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) != HENKA_SUCCESS ||
            uv_face_id_set_contains(seen_ids, set_capacity, face_id))
        {
            continue;
        }
        if (island_count >= counts.faces)
        {
            result = HENKA_ERROR_LIMIT;
            break;
        }
        result = uv_collect_island(mesh, face_id, &island_face_ids, &island_face_count);
        if (result != HENKA_SUCCESS)
        {
            break;
        }
        for (face_index = 0U; face_index < island_face_count; ++face_index)
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                mesh, island_face_ids[face_index]);
            size_t corner;
            if (face == NULL || face->uvs == NULL || face->corner_count == 0U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            if (!uv_face_id_set_insert(
                    seen_ids, set_capacity, island_face_ids[face_index]))
            {
                result = HENKA_ERROR_LIMIT;
                break;
            }
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                const henka_vec2 uv = face->uvs[corner];
                if (!uv_finite_vec2(uv))
                {
                    result = HENKA_ERROR_NUMERIC_RANGE;
                    break;
                }
                if (face_index == 0U && corner == 0U)
                {
                    layouts[island_count].minimum = uv;
                    layouts[island_count].maximum = uv;
                }
                else
                {
                    if (uv.x < layouts[island_count].minimum.x)
                        layouts[island_count].minimum.x = uv.x;
                    if (uv.y < layouts[island_count].minimum.y)
                        layouts[island_count].minimum.y = uv.y;
                    if (uv.x > layouts[island_count].maximum.x)
                        layouts[island_count].maximum.x = uv.x;
                    if (uv.y > layouts[island_count].maximum.y)
                        layouts[island_count].maximum.y = uv.y;
                }
            }
            if (result != HENKA_SUCCESS)
            {
                break;
            }
        }
        if (result != HENKA_SUCCESS)
        {
            henka_free(island_face_ids);
            break;
        }
        layouts[island_count].face_ids = island_face_ids;
        layouts[island_count].face_count = island_face_count;
        ++island_count;
    }
    if (result == HENKA_SUCCESS && island_count == 0U)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    column_count = 1U;
    while (result == HENKA_SUCCESS &&
           column_count <= island_count / column_count &&
           column_count * column_count < island_count)
    {
        if (column_count == SIZE_MAX)
        {
            result = HENKA_ERROR_LIMIT;
            break;
        }
        ++column_count;
    }
    if (result == HENKA_SUCCESS)
    {
        row_count = (island_count + column_count - 1U) / column_count;
        interior_width = 1.0 - 2.0 * padding * (double)column_count;
        interior_height = 1.0 - 2.0 * padding * (double)row_count;
        cell_width = interior_width / (double)column_count;
        cell_height = interior_height / (double)row_count;
        available_width = cell_width;
        available_height = cell_height;
        if (!isfinite(cell_width) || !isfinite(cell_height) ||
            available_width <= 0.0f || available_height <= 0.0f)
        {
            result = HENKA_ERROR_LIMIT;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_clone(mesh, &candidate);
    }
    for (island_index = 0U; result == HENKA_SUCCESS && island_index < island_count;
         ++island_index)
    {
        const uv_island_layout* layout = &layouts[island_index];
        const double width = (double)layout->maximum.x - layout->minimum.x;
        const double height = (double)layout->maximum.y - layout->minimum.y;
        const double scale = uv_pack_scale(layout->minimum, layout->maximum,
            available_width, available_height);
        const size_t column = island_index % column_count;
        const size_t row = island_index / column_count;
        const double cell_origin_x = padding + (double)column * (cell_width + 2.0 * padding);
        const double cell_origin_y = padding + (double)row * (cell_height + 2.0 * padding);
        const double origin_x = cell_origin_x + fmax(0.0, available_width - width * scale) * 0.5;
        const double origin_y = cell_origin_y + fmax(0.0, available_height - height * scale) * 0.5;
        result = uv_apply_pack(mesh, candidate, layout->face_ids, layout->face_count,
            layout->minimum, scale, origin_x, origin_y);
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    uv_destroy_island_layouts(layouts, island_count);
    henka_free(seen_ids);
    return result;
}

static bool uv_island_face_is_planar(
    const henka_authoring_mesh* mesh,
    const henka_authoring_face* face,
    henka_vec3* out_normal,
    henka_vec3* out_origin)
{
    henka_vec3 first;
    henka_vec3 second;
    henka_vec3 third;
    henka_vec3 normal = {0.0f, 0.0f, 0.0f};
    size_t corner;

    if (mesh == NULL || face == NULL || out_normal == NULL ||
        out_origin == NULL || face->vertices == NULL ||
        face->corner_count < 3U ||
        henka_authoring_mesh_get_vertex(mesh, face->vertices[0]) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, face->vertices[1]) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, face->vertices[2]) == NULL)
    {
        return false;
    }
    first = henka_authoring_mesh_get_vertex(mesh, face->vertices[0])->position;
    second = henka_authoring_mesh_get_vertex(mesh, face->vertices[1])->position;
    third = henka_authoring_mesh_get_vertex(mesh, face->vertices[2])->position;
    normal = henka_vec3_cross(
        henka_vec3_subtract(second, first),
        henka_vec3_subtract(third, first));
    if (henka_vec3_length(normal) <= 0.000001f)
    {
        return false;
    }
    *out_normal = henka_vec3_normalize(normal);
    *out_origin = first;
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            mesh, face->vertices[corner]);
        if (vertex == NULL ||
            fabsf(henka_vec3_dot(
                henka_vec3_subtract(vertex->position, first), *out_normal)) >
                0.0001f)
        {
            return false;
        }
    }
    return true;
}

static henka_authoring_uv_projection_axis uv_dominant_axis(henka_vec3 normal)
{
    const float x = fabsf(normal.x);
    const float y = fabsf(normal.y);
    const float z = fabsf(normal.z);
    if (x >= y && x >= z) return HENKA_AUTHORING_UV_PROJECT_X;
    if (y >= z) return HENKA_AUTHORING_UV_PROJECT_Y;
    return HENKA_AUTHORING_UV_PROJECT_Z;
}

static henka_result uv_apply_island_projection(
    henka_authoring_mesh* mesh,
    const uv_island_layout* layout)
{
    size_t face_index;
    if (mesh == NULL || layout == NULL || layout->face_ids == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (face_index = 0U; face_index < layout->face_count; ++face_index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, layout->face_ids[face_index]);
        size_t corner;
        if (face == NULL || face->vertices == NULL || face->uvs == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                mesh, face->vertices[corner]);
            const henka_vec2 value = vertex == NULL
                ? (henka_vec2){0.0f, 0.0f}
                : uv_projection(vertex->position, layout->axis);
            henka_result result;
            if (vertex == NULL || !uv_finite_vec2(value))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            result = henka_authoring_mesh_set_face_corner_uv(
                mesh, face->id, corner, value);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_unwrap_planar_faces(
    henka_authoring_mesh* mesh,
    float padding)
{
    const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(mesh);
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    uv_island_layout* layouts = NULL;
    henka_authoring_face_id* seen_ids = NULL;
    henka_authoring_mesh* candidate = NULL;
    size_t set_capacity = 1U;
    size_t island_count = 0U;
    size_t face_slot;
    size_t column_count = 1U;
    size_t row_count = 0U;
    size_t island_index;
    float interior_width = 0.0f;
    float interior_height = 0.0f;
    float cell_width = 0.0f;
    float cell_height = 0.0f;
    henka_result result = HENKA_SUCCESS;

    if (mesh == NULL || !isfinite(padding) || padding < 0.0f || padding >= 0.5f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (counts.faces == 0U)
    {
        return HENKA_SUCCESS;
    }
    if (counts.faces > SIZE_MAX / 2U)
    {
        return HENKA_ERROR_LIMIT;
    }
    while (set_capacity < counts.faces * 2U)
    {
        if (set_capacity > SIZE_MAX / 2U)
        {
            return HENKA_ERROR_LIMIT;
        }
        set_capacity *= 2U;
    }
    if (counts.faces > SIZE_MAX / sizeof(*layouts) ||
        set_capacity > SIZE_MAX / sizeof(*seen_ids))
    {
        return HENKA_ERROR_LIMIT;
    }
    layouts = henka_calloc(counts.faces, sizeof(*layouts));
    seen_ids = henka_calloc(set_capacity, sizeof(*seen_ids));
    if (layouts == NULL || seen_ids == NULL)
    {
        uv_destroy_island_layouts(layouts, island_count);
        henka_free(seen_ids);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_face_id* island_face_ids = NULL;
        size_t island_face_count = 0U;
        size_t face_index;
        henka_vec3 island_normal = {0.0f, 0.0f, 0.0f};
        henka_vec3 island_origin = {0.0f, 0.0f, 0.0f};
        henka_authoring_uv_projection_axis axis = HENKA_AUTHORING_UV_PROJECT_Z;
        bool have_normal = false;

        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) != HENKA_SUCCESS ||
            uv_face_id_set_contains(seen_ids, set_capacity, face_id))
        {
            continue;
        }
        if (island_count >= counts.faces ||
            uv_collect_island(mesh, face_id, &island_face_ids, &island_face_count) !=
                HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        for (face_index = 0U; face_index < island_face_count; ++face_index)
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                mesh, island_face_ids[face_index]);
            henka_vec3 face_normal;
            henka_vec3 face_origin;
            size_t corner;
            if (!uv_island_face_is_planar(
                    mesh, face, &face_normal, &face_origin) ||
                (have_normal && henka_vec3_dot(island_normal, face_normal) < 0.999f))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            if (!have_normal)
            {
                island_normal = face_normal;
                island_origin = face_origin;
                axis = uv_dominant_axis(island_normal);
                have_normal = true;
            }
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                    mesh, face->vertices[corner]);
                const henka_vec2 projected = vertex == NULL
                    ? (henka_vec2){0.0f, 0.0f}
                    : uv_projection(vertex->position, axis);
                if (vertex == NULL || !uv_finite_vec2(projected) ||
                    fabsf(henka_vec3_dot(
                        henka_vec3_subtract(vertex->position, island_origin),
                        island_normal)) > 0.0001f)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    break;
                }
                if (face_index == 0U && corner == 0U)
                {
                    layouts[island_count].minimum = projected;
                    layouts[island_count].maximum = projected;
                }
                else
                {
                    if (projected.x < layouts[island_count].minimum.x)
                        layouts[island_count].minimum.x = projected.x;
                    if (projected.y < layouts[island_count].minimum.y)
                        layouts[island_count].minimum.y = projected.y;
                    if (projected.x > layouts[island_count].maximum.x)
                        layouts[island_count].maximum.x = projected.x;
                    if (projected.y > layouts[island_count].maximum.y)
                        layouts[island_count].maximum.y = projected.y;
                }
            }
            if (result != HENKA_SUCCESS)
            {
                break;
            }
            if (!uv_face_id_set_insert(
                    seen_ids, set_capacity, island_face_ids[face_index]))
            {
                result = HENKA_ERROR_LIMIT;
                break;
            }
        }
        if (result != HENKA_SUCCESS)
        {
            henka_free(island_face_ids);
            break;
        }
        layouts[island_count].face_ids = island_face_ids;
        layouts[island_count].face_count = island_face_count;
        layouts[island_count].axis = axis;
        ++island_count;
    }
    if (result == HENKA_SUCCESS && island_count == 0U)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    while (result == HENKA_SUCCESS &&
           column_count <= island_count / column_count &&
           column_count * column_count < island_count)
    {
        if (column_count == SIZE_MAX)
        {
            result = HENKA_ERROR_LIMIT;
            break;
        }
        ++column_count;
    }
    if (result == HENKA_SUCCESS)
    {
        row_count = (island_count + column_count - 1U) / column_count;
        interior_width = 1.0f - 2.0f * padding * (float)column_count;
        interior_height = 1.0f - 2.0f * padding * (float)row_count;
        cell_width = interior_width / (float)column_count;
        cell_height = interior_height / (float)row_count;
        if (!isfinite(cell_width) || !isfinite(cell_height) ||
            cell_width <= 0.0f || cell_height <= 0.0f)
        {
            result = HENKA_ERROR_LIMIT;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_clone(mesh, &candidate);
    }
    for (island_index = 0U; result == HENKA_SUCCESS && island_index < island_count;
         ++island_index)
    {
        const uv_island_layout* layout = &layouts[island_index];
        const float width = layout->maximum.x - layout->minimum.x;
        const float height = layout->maximum.y - layout->minimum.y;
        const size_t column = island_index % column_count;
        const size_t row = island_index / column_count;
        const float cell_origin_x = padding + (float)column * (cell_width + 2.0f * padding);
        const float cell_origin_y = padding + (float)row * (cell_height + 2.0f * padding);
        float scale = 1.0f;
        float packed_width;
        float packed_height;
        henka_vec2 offset;
        henka_result transform_result;

        result = uv_apply_island_projection(candidate, layout);
        if (result != HENKA_SUCCESS || !isfinite(width) || !isfinite(height) ||
            width < 0.0f || height < 0.0f)
        {
            if (result == HENKA_SUCCESS) result = HENKA_ERROR_NUMERIC_RANGE;
            break;
        }
        if (width > 0.000001f) scale = cell_width / width;
        if (height > 0.000001f && cell_height / height < scale)
            scale = cell_height / height;
        if (!isfinite(scale) || scale <= 0.0f)
        {
            result = HENKA_ERROR_NUMERIC_RANGE;
            break;
        }
        packed_width = width * scale;
        packed_height = height * scale;
        offset = (henka_vec2){
            cell_origin_x + (cell_width - packed_width) * 0.5f -
                layout->minimum.x * scale,
            cell_origin_y + (cell_height - packed_height) * 0.5f -
                layout->minimum.y * scale};
        if (!uv_finite_vec2(offset) || !uv_finite_vec2((henka_vec2){scale, scale}))
        {
            result = HENKA_ERROR_NUMERIC_RANGE;
            break;
        }
        transform_result = uv_apply_island_transform(
            candidate, layout->face_ids, layout->face_count,
            (henka_vec2){scale, scale}, offset);
        if (transform_result != HENKA_SUCCESS)
        {
            result = transform_result;
            break;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    uv_destroy_island_layouts(layouts, island_count);
    henka_free(seen_ids);
    return result;
}

static bool uv_cylindrical_components(
    henka_vec3 position,
    henka_authoring_uv_projection_axis axis,
    float* out_axial,
    float* out_radial_first,
    float* out_radial_second)
{
    if (out_axial == NULL || out_radial_first == NULL || out_radial_second == NULL)
    {
        return false;
    }
    switch (axis)
    {
    case HENKA_AUTHORING_UV_PROJECT_X:
        *out_axial = position.x;
        *out_radial_first = position.y;
        *out_radial_second = position.z;
        return true;
    case HENKA_AUTHORING_UV_PROJECT_Y:
        *out_axial = position.y;
        *out_radial_first = position.x;
        *out_radial_second = position.z;
        return true;
    case HENKA_AUTHORING_UV_PROJECT_Z:
        *out_axial = position.z;
        *out_radial_first = position.x;
        *out_radial_second = position.y;
        return true;
    default:
        return false;
    }
}

henka_result henka_authoring_mesh_unwrap_cylindrical_faces(
    henka_authoring_mesh* mesh,
    henka_authoring_uv_projection_axis axis,
    float padding)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    henka_authoring_mesh* candidate = NULL;
    float axial_min = 0.0f;
    float axial_max = 0.0f;
    bool have_bounds = false;
    size_t face_slot;
    const float two_pi = 6.28318530717958647692f;
    henka_result result = HENKA_SUCCESS;

    if (mesh == NULL || axis > HENKA_AUTHORING_UV_PROJECT_Z ||
        !isfinite(padding) || padding < 0.0f || padding >= 0.5f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        size_t corner;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face == NULL || face->vertices == NULL || face->uvs == NULL ||
            face->edges == NULL || face->corner_count < 3U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                mesh, face->vertices[corner]);
            float axial;
            float radial_first;
            float radial_second;
            if (vertex == NULL || !uv_cylindrical_components(
                    vertex->position, axis, &axial, &radial_first, &radial_second) ||
                !isfinite(axial) || !isfinite(radial_first) ||
                !isfinite(radial_second) ||
                radial_first * radial_first + radial_second * radial_second <=
                    0.000001f)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            if (!have_bounds)
            {
                axial_min = axial;
                axial_max = axial;
                have_bounds = true;
            }
            else
            {
                if (axial < axial_min) axial_min = axial;
                if (axial > axial_max) axial_max = axial;
            }
        }
    }
    if (!have_bounds)
    {
        return HENKA_SUCCESS;
    }
    if (!isfinite(axial_min) || !isfinite(axial_max) ||
        axial_max - axial_min <= 0.000001f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (face_slot = 0U; result == HENKA_SUCCESS && face_slot < desc.max_faces;
         ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        size_t corner;
        if (henka_authoring_mesh_get_face_id_at(candidate, face_slot, &face_id) !=
            HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(candidate, face_id);
        if (face == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                candidate, face->vertices[corner]);
            float axial;
            float radial_first;
            float radial_second;
            float angle;
            henka_vec2 uv;
            if (vertex == NULL || !uv_cylindrical_components(
                    vertex->position, axis, &axial, &radial_first, &radial_second))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            angle = atan2f(radial_second, radial_first);
            uv = (henka_vec2){
                padding + ((angle + 3.14159265358979323846f) / two_pi) *
                    (1.0f - 2.0f * padding),
                padding + ((axial - axial_min) / (axial_max - axial_min)) *
                    (1.0f - 2.0f * padding)};
            if (!uv_finite_vec2(uv) ||
                henka_authoring_mesh_set_face_corner_uv(
                    candidate, face_id, corner, uv) != HENKA_SUCCESS)
            {
                result = HENKA_ERROR_NUMERIC_RANGE;
                break;
            }
        }
        for (corner = 0U; result == HENKA_SUCCESS && corner < face->corner_count;
             ++corner)
        {
            const henka_vec2 first = face->uvs[corner];
            const henka_vec2 second = face->uvs[(corner + 1U) % face->corner_count];
            if (fabsf(first.x - second.x) > 0.5f &&
                henka_authoring_mesh_set_edge_seam(
                    candidate, face->edges[corner], true) != HENKA_SUCCESS)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    if (result == HENKA_SUCCESS && !henka_authoring_mesh_validate(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_unwrap_spherical_faces(
    henka_authoring_mesh* mesh,
    henka_authoring_uv_projection_axis axis,
    float padding)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    henka_authoring_mesh* candidate = NULL;
    henka_vec3 center;
    henka_vec3 extents;
    const float half_pi = 1.57079632679489661923f;
    const float two_pi = 6.28318530717958647692f;
    henka_result result;
    size_t face_slot;

    if (mesh == NULL || axis > HENKA_AUTHORING_UV_PROJECT_Z ||
        !isfinite(padding) || padding < 0.0f || padding >= 0.5f ||
        !henka_authoring_mesh_validate(mesh) ||
        henka_authoring_mesh_get_bounds(mesh, &center, &extents) != HENKA_SUCCESS ||
        !isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z) ||
        !isfinite(extents.x) || !isfinite(extents.y) || !isfinite(extents.z) ||
        extents.x <= 0.000001f || extents.y <= 0.000001f || extents.z <= 0.000001f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (face_slot = 0U; result == HENKA_SUCCESS && face_slot < desc.max_faces;
         ++face_slot)
    {
        henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
        const henka_authoring_face* face;
        size_t corner;
        if (henka_authoring_mesh_get_face_id_at(candidate, face_slot, &face_id) !=
            HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(candidate, face_id);
        if (face == NULL || face->vertices == NULL || face->uvs == NULL ||
            face->edges == NULL || face->corner_count < 3U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                candidate, face->vertices[corner]);
            henka_vec3 relative;
            float axial;
            float radial_first;
            float radial_second;
            float axial_extent = 0.0f;
            float radial_first_extent = 0.0f;
            float radial_second_extent = 0.0f;
            float normalized_axial;
            float normalized_radial_first;
            float normalized_radial_second;
            float normalized_length;
            float latitude;
            float angle;
            henka_vec2 uv;
            if (vertex == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            relative = (henka_vec3){
                vertex->position.x - center.x,
                vertex->position.y - center.y,
                vertex->position.z - center.z};
            if (!uv_cylindrical_components(
                    relative, axis, &axial, &radial_first, &radial_second))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            switch (axis)
            {
            case HENKA_AUTHORING_UV_PROJECT_X:
                axial_extent = extents.x;
                radial_first_extent = extents.y;
                radial_second_extent = extents.z;
                break;
            case HENKA_AUTHORING_UV_PROJECT_Y:
                axial_extent = extents.y;
                radial_first_extent = extents.x;
                radial_second_extent = extents.z;
                break;
            case HENKA_AUTHORING_UV_PROJECT_Z:
                axial_extent = extents.z;
                radial_first_extent = extents.x;
                radial_second_extent = extents.y;
                break;
            default:
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            if (result != HENKA_SUCCESS)
            {
                break;
            }
            normalized_axial = axial / axial_extent;
            normalized_radial_first = radial_first / radial_first_extent;
            normalized_radial_second = radial_second / radial_second_extent;
            normalized_length = sqrtf(
                normalized_axial * normalized_axial +
                normalized_radial_first * normalized_radial_first +
                normalized_radial_second * normalized_radial_second);
            if (!isfinite(normalized_length) || normalized_length <= 0.000001f)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            latitude = normalized_axial / normalized_length;
            if (latitude < -1.0f) latitude = -1.0f;
            if (latitude > 1.0f) latitude = 1.0f;
            angle = atan2f(normalized_radial_second, normalized_radial_first);
            uv = (henka_vec2){
                padding + ((angle + 3.14159265358979323846f) / two_pi) *
                    (1.0f - 2.0f * padding),
                padding + ((asinf(latitude) + half_pi) / 3.14159265358979323846f) *
                    (1.0f - 2.0f * padding)};
            if (normalized_radial_first * normalized_radial_first +
                    normalized_radial_second * normalized_radial_second <=
                0.000001f)
            {
                uv.x = padding + 0.5f * (1.0f - 2.0f * padding);
            }
            if (!uv_finite_vec2(uv) ||
                henka_authoring_mesh_set_face_corner_uv(
                    candidate, face_id, corner, uv) != HENKA_SUCCESS)
            {
                result = HENKA_ERROR_NUMERIC_RANGE;
                break;
            }
        }
        for (corner = 0U; result == HENKA_SUCCESS && corner < face->corner_count;
             ++corner)
        {
            const henka_vec2 first = face->uvs[corner];
            const henka_vec2 second = face->uvs[(corner + 1U) % face->corner_count];
            if (fabsf(first.x - second.x) > 0.5f &&
                henka_authoring_mesh_set_edge_seam(
                    candidate, face->edges[corner], true) != HENKA_SUCCESS)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    if (result == HENKA_SUCCESS && !henka_authoring_mesh_validate(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = uv_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

bool henka_authoring_mesh_faces_share_uv_seam(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id first_face_id,
    henka_authoring_face_id second_face_id)
{
    const henka_authoring_face* first = henka_authoring_mesh_get_face(mesh, first_face_id);
    const henka_authoring_face* second = henka_authoring_mesh_get_face(mesh, second_face_id);
    size_t first_corner;
    size_t second_corner;
    if (first == NULL || second == NULL || first->uvs == NULL || second->uvs == NULL)
    {
        return false;
    }
    for (first_corner = 0U; first_corner < first->corner_count; ++first_corner)
    {
        const henka_authoring_vertex_id first_vertex = first->vertices[first_corner];
        const henka_authoring_vertex_id first_next = first->vertices[(first_corner + 1U) % first->corner_count];
        for (second_corner = 0U; second_corner < second->corner_count; ++second_corner)
        {
            const henka_authoring_vertex_id second_vertex = second->vertices[second_corner];
            const henka_authoring_vertex_id second_next = second->vertices[(second_corner + 1U) % second->corner_count];
            if ((first_vertex == second_vertex && first_next == second_next) ||
                (first_vertex == second_next && first_next == second_vertex))
            {
                const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, first->edges[first_corner]);
                if (edge != NULL && edge->seam)
                {
                    return true;
                }
                const henka_vec2 first_uv = first->uvs[first_corner];
                const henka_vec2 first_next_uv = first->uvs[(first_corner + 1U) % first->corner_count];
                const bool reversed = first_vertex == second_next && first_next == second_vertex;
                const henka_vec2 second_uv = second->uvs[reversed ?
                    (second_corner + 1U) % second->corner_count : second_corner];
                const henka_vec2 second_next_uv = second->uvs[reversed ?
                    second_corner : (second_corner + 1U) % second->corner_count];
                return fabsf(first_uv.x - second_uv.x) > 0.0001f || fabsf(first_uv.y - second_uv.y) > 0.0001f ||
                    fabsf(first_next_uv.x - second_next_uv.x) > 0.0001f || fabsf(first_next_uv.y - second_next_uv.y) > 0.0001f;
            }
        }
    }
    return false;
}

#include "authoring_uv_auto.inc"
#include "authoring_uv_harmonic.inc"
#include "authoring_uv_components.inc"

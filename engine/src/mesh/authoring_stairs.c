#include <henka/authoring_stairs.h>
#include <henka/memory.h>
#include "../core/checked.h"

#include <float.h>
#include <math.h>

typedef struct stair_pair
{
    henka_authoring_vertex_id left;
    henka_authoring_vertex_id right;
} stair_pair;

typedef struct stair_section
{
    stair_pair bottom;
    stair_pair high;
    stair_pair tread_end;
} stair_section;

typedef enum stair_chart
{
    STAIR_LEFT, STAIR_RIGHT, STAIR_TOP, STAIR_BOTTOM, STAIR_FRONT, STAIR_BACK
} stair_chart;

henka_authoring_stairs_desc henka_authoring_stairs_desc_default(void)
{
    return (henka_authoring_stairs_desc){1.0f, 0.18f, 0.28f, 12U, 0U};
}

static henka_result stair_add_pair(henka_authoring_mesh* mesh, float half_width,
    float y, float z, uint32_t region, stair_pair* pair)
{
    henka_result r = henka_authoring_mesh_add_vertex(mesh,
        (henka_vec3){-half_width, y, z}, (henka_vec2){0.0f, 0.0f}, region, &pair->left);
    if (r == HENKA_SUCCESS)
        r = henka_authoring_mesh_add_vertex(mesh,
            (henka_vec3){half_width, y, z}, (henka_vec2){0.0f, 0.0f}, region, &pair->right);
    return r;
}

/* Charts use local meters, not normalized face coordinates. Adjacent
 * coplanar pieces therefore meet with a continuous texture scale. */
static henka_vec2 stair_uv(henka_vec3 p, stair_chart chart)
{
    switch (chart)
    {
        case STAIR_LEFT: return (henka_vec2){p.z, p.y};
        case STAIR_RIGHT: return (henka_vec2){-p.z, p.y};
        case STAIR_TOP: return (henka_vec2){p.x, -p.z};
        case STAIR_BOTTOM: return (henka_vec2){p.x, p.z};
        case STAIR_FRONT: return (henka_vec2){-p.x, p.y};
        default: return (henka_vec2){p.x, p.y};
    }
}

static henka_result stair_face(henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* ids, size_t count,
    stair_chart chart, uint32_t region)
{
    henka_authoring_face_id face;
    henka_result r = henka_authoring_mesh_add_face(mesh, ids, count, region, false, &face);
    for (size_t i = 0U; r == HENKA_SUCCESS && i < count; ++i)
    {
        const henka_authoring_vertex* v = henka_authoring_mesh_get_vertex(mesh, ids[i]);
        if (v == NULL) return HENKA_ERROR_INVALID_STATE;
        r = henka_authoring_mesh_set_face_corner_uv(mesh, face, i, stair_uv(v->position, chart));
    }
    return r;
}

static henka_result stair_side(henka_authoring_mesh* mesh, stair_section a,
    stair_pair b, stair_pair low, bool first, uint32_t region)
{
    const henka_authoring_vertex_id left_quad[4] = {
        low.left, b.left, a.tread_end.left, a.high.left};
    const henka_authoring_vertex_id right_quad[4] = {
        a.high.right, a.tread_end.right, b.right, low.right};
    henka_result r = stair_face(mesh, left_quad, 4U, STAIR_LEFT, region);
    if (r == HENKA_SUCCESS)
        r = stair_face(mesh, right_quad, 4U, STAIR_RIGHT, region);
    if (r == HENKA_SUCCESS && !first)
    {
        const henka_authoring_vertex_id left_triangle[3] = {
            a.bottom.left, b.left, low.left};
        const henka_authoring_vertex_id right_triangle[3] = {
            low.right, b.right, a.bottom.right};
        r = stair_face(mesh, left_triangle, 3U, STAIR_LEFT, region);
        if (r == HENKA_SUCCESS)
            r = stair_face(mesh, right_triangle, 3U, STAIR_RIGHT, region);
    }
    return r;
}

/* Return the fixed coordinate axis of an axis-aligned face. */
static size_t stair_plane(const henka_authoring_mesh* mesh, const henka_authoring_face* face)
{
    const henka_authoring_vertex* v = henka_authoring_mesh_get_vertex(mesh, face->vertices[0U]);
    if (!v) return 3U;
    const henka_vec3 p = v->position;
    bool x = true, y = true, z = true;
    for (size_t i = 1U; i < face->corner_count; ++i)
    {
        v = henka_authoring_mesh_get_vertex(mesh, face->vertices[i]);
        if (!v) return 3U;
        x = x && v->position.x == p.x;
        y = y && v->position.y == p.y;
        z = z && v->position.z == p.z;
    }
    return x ? 0U : y ? 1U : z ? 2U : 3U;
}

static henka_result stair_mark_edges(henka_authoring_mesh* mesh, size_t edges)
{
    for (size_t i = 0U; i < edges; ++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh, i, &id) != HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_STATE;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, id);
        if (!edge || edge->face_count != 2U) return HENKA_ERROR_INVALID_STATE;
        const henka_authoring_face* a = henka_authoring_mesh_get_face(mesh, edge->faces[0U]);
        const henka_authoring_face* b = henka_authoring_mesh_get_face(mesh, edge->faces[1U]);
        if (!a || !b) return HENKA_ERROR_INVALID_STATE;
        const size_t pa = stair_plane(mesh, a), pb = stair_plane(mesh, b);
        if (pa == 3U || pb == 3U) return HENKA_ERROR_INVALID_STATE;
        if (pa != pb)
        {
            henka_result r = henka_authoring_mesh_set_edge_hard(mesh, id, true);
            if (r == HENKA_SUCCESS) r = henka_authoring_mesh_set_edge_seam(mesh, id, true);
            if (r != HENKA_SUCCESS) return r;
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_stairs_requirements(const henka_authoring_stairs_desc* desc,
    henka_authoring_mesh_desc* out_reserve)
{
    if (!out_reserve) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_reserve = (henka_authoring_mesh_desc){0U, 0U, 0U, 0U};
    if (!desc || !isfinite(desc->width) || !isfinite(desc->rise) || !isfinite(desc->run) ||
        desc->width <= 0.0f || desc->rise <= 0.0f || desc->run <= 0.0f ||
        desc->step_count == 0U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t n = desc->step_count;
    henka_authoring_mesh_desc reserve = {0U, 0U, 0U, 4U};
    size_t sections, bytes, required_storage;
    /* Each step contributes two shared tread-end pairs and one bottom
     * pair; there is one final bottom pair. The connected two-sided
     * shell has 6n+2 vertices, 13n-1 edges and 7n-1 faces. */
    if (!henka_checked_size_multiply(n, 6U, &reserve.max_vertices) ||
        !henka_checked_size_add(reserve.max_vertices, 2U, &reserve.max_vertices) ||
        !henka_checked_size_multiply(n, 13U, &reserve.max_edges) ||
        !henka_checked_size_multiply(n, 7U, &reserve.max_faces) ||
        !henka_checked_size_add(n, 1U, &sections) ||
        !henka_checked_size_multiply(sections, sizeof(stair_section), &bytes))
        return HENKA_ERROR_LIMIT;
    --reserve.max_edges;
    --reserve.max_faces;
    henka_result r = henka_authoring_mesh_desc_storage_bytes(&reserve, &required_storage);
    if (r != HENKA_SUCCESS) return r;
    const double half_depth = (double)n * (double)desc->run * 0.5;
    const double height = (double)n * (double)desc->rise;
    const float half_width = desc->width * 0.5f;
    if (height > (double)FLT_MAX || half_depth * 2.0 > (double)FLT_MAX || half_width <= 0.0f)
        return HENKA_ERROR_NUMERIC_RANGE;
    *out_reserve = reserve;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_create_stairs(
    const henka_authoring_stairs_desc* desc, henka_authoring_mesh** out_mesh)
{
    if (!out_mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_mesh = NULL;
    henka_authoring_mesh_desc reserve;
    henka_result r = henka_authoring_stairs_requirements(desc, &reserve);
    if (r != HENKA_SUCCESS) return r;
    const size_t n = desc->step_count;
    const size_t sections = n + 1U;
    const double half_depth = (double)n * (double)desc->run * 0.5;
    const float half_width = desc->width * 0.5f;

    henka_authoring_mesh* mesh = NULL;
    r = henka_authoring_mesh_create(&reserve, &mesh);
    if (r != HENKA_SUCCESS) return r;
    stair_section* section = henka_calloc(sections, sizeof(*section));
    if (!section) { henka_authoring_mesh_destroy(mesh); return HENKA_ERROR_OUT_OF_MEMORY; }

    float previous_z = 0.0f, previous_y = 0.0f;
    for (size_t i = 0U; r == HENKA_SUCCESS && i <= n; ++i)
    {
        const float z = (float)((double)i * (double)desc->run - half_depth);
        if (i > 0U && z <= previous_z) { r = HENKA_ERROR_NUMERIC_RANGE; break; }
        previous_z = z;
        r = stair_add_pair(mesh, half_width, 0.0f, z, desc->material_region, &section[i].bottom);
        if (r != HENKA_SUCCESS || i == n) continue;
        const float y = (float)((double)(i + 1U) * (double)desc->rise);
        const float next_z = (float)((double)(i + 1U) * (double)desc->run - half_depth);
        if (y <= previous_y || next_z <= z) { r = HENKA_ERROR_NUMERIC_RANGE; break; }
        previous_y = y;
        r = stair_add_pair(mesh, half_width, y, z, desc->material_region, &section[i].high);
        if (r == HENKA_SUCCESS)
            r = stair_add_pair(mesh, half_width, y, next_z, desc->material_region,
                &section[i].tread_end);
    }
    for (size_t i = 0U; r == HENKA_SUCCESS && i < n; ++i)
    {
        const stair_section a = section[i];
        const stair_pair b = section[i + 1U].bottom;
        const stair_pair low = i == 0U ? a.bottom : section[i - 1U].tread_end;
        const henka_authoring_vertex_id tread[4] = {a.high.left, a.tread_end.left,
            a.tread_end.right, a.high.right};
        const henka_authoring_vertex_id riser[4] = {low.left, a.high.left, a.high.right, low.right};
        const henka_authoring_vertex_id underside[4] = {a.bottom.left, a.bottom.right, b.right, b.left};
        r = stair_face(mesh, tread, 4U, STAIR_TOP, desc->material_region);
        if (r == HENKA_SUCCESS) r = stair_face(mesh, riser, 4U, STAIR_FRONT, desc->material_region);
        if (r == HENKA_SUCCESS) r = stair_face(mesh, underside, 4U, STAIR_BOTTOM, desc->material_region);
        if (r == HENKA_SUCCESS) r = stair_side(mesh, a, b, low, i == 0U, desc->material_region);
    }
    if (r == HENKA_SUCCESS)
    {
        const stair_pair b = section[n].bottom, t = section[n - 1U].tread_end;
        const henka_authoring_vertex_id back[4] = {b.left, b.right, t.right, t.left};
        r = stair_face(mesh, back, 4U, STAIR_BACK, desc->material_region);
    }
    henka_free(section);
    if (r == HENKA_SUCCESS) r = stair_mark_edges(mesh, reserve.max_edges);
    if (r == HENKA_SUCCESS)
    {
        const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(mesh);
        if (counts.vertices != reserve.max_vertices || counts.edges != reserve.max_edges ||
            counts.faces != reserve.max_faces || !henka_authoring_mesh_validate(mesh))
            r = HENKA_ERROR_INVALID_STATE;
    }
    if (r == HENKA_SUCCESS) *out_mesh = mesh;
    else henka_authoring_mesh_destroy(mesh);
    return r;
}

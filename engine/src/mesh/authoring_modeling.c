#include <henka/authoring_modeling.h>

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <henka/core.h>
#include <henka/memory.h>
#include <henka/authoring_topology.h>

#include "../core/checked.h"
#include "authoring_mesh_internal.h"

static henka_authoring_edge_id modeling_find_edge_between_vertices(
    const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first_vertex_id,
    henka_authoring_vertex_id second_vertex_id);

static henka_vec3 modeling_face_normal(
    const henka_authoring_mesh* mesh,
    const henka_authoring_face* face);

static bool modeling_finite_vec3(henka_vec3 value)
{
    return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

static bool modeling_finite_scalar(float value)
{
    return isfinite(value);
}

typedef struct modeling_projected_point
{
    float x;
    float y;
} modeling_projected_point;

static modeling_projected_point modeling_project_position(henka_vec3 position, int axis)
{
    if (axis == 0) return (modeling_projected_point){position.y, position.z};
    if (axis == 1) return (modeling_projected_point){position.x, position.z};
    return (modeling_projected_point){position.x, position.y};
}

static float modeling_projected_cross(
    modeling_projected_point first,
    modeling_projected_point second,
    modeling_projected_point third)
{
    return (second.x - first.x) * (third.y - first.y) -
        (second.y - first.y) * (third.x - first.x);
}

static bool modeling_projected_point_on_segment(
    modeling_projected_point point,
    modeling_projected_point first,
    modeling_projected_point second)
{
    const float epsilon = 1.0e-6f;
    return point.x >= fminf(first.x, second.x) - epsilon &&
        point.x <= fmaxf(first.x, second.x) + epsilon &&
        point.y >= fminf(first.y, second.y) - epsilon &&
        point.y <= fmaxf(first.y, second.y) + epsilon;
}

static bool modeling_projected_segments_intersect(
    modeling_projected_point first,
    modeling_projected_point second,
    modeling_projected_point third,
    modeling_projected_point fourth)
{
    const float epsilon = 1.0e-6f;
    const float first_cross = modeling_projected_cross(first, second, third);
    const float second_cross = modeling_projected_cross(first, second, fourth);
    const float third_cross = modeling_projected_cross(third, fourth, first);
    const float fourth_cross = modeling_projected_cross(third, fourth, second);
    const bool first_straddles = (first_cross > epsilon && second_cross < -epsilon) ||
        (first_cross < -epsilon && second_cross > epsilon);
    const bool second_straddles = (third_cross > epsilon && fourth_cross < -epsilon) ||
        (third_cross < -epsilon && fourth_cross > epsilon);
    return (first_straddles && second_straddles) ||
        (fabsf(first_cross) <= epsilon && modeling_projected_point_on_segment(third, first, second)) ||
        (fabsf(second_cross) <= epsilon && modeling_projected_point_on_segment(fourth, first, second)) ||
        (fabsf(third_cross) <= epsilon && modeling_projected_point_on_segment(first, third, fourth)) ||
        (fabsf(fourth_cross) <= epsilon && modeling_projected_point_on_segment(second, third, fourth));
}

static bool modeling_projected_point_in_triangle(
    modeling_projected_point point,
    modeling_projected_point first,
    modeling_projected_point second,
    modeling_projected_point third)
{
    const float epsilon = 1.0e-6f;
    const float first_cross = modeling_projected_cross(first, second, point);
    const float second_cross = modeling_projected_cross(second, third, point);
    const float third_cross = modeling_projected_cross(third, first, point);
    return (first_cross >= -epsilon && second_cross >= -epsilon && third_cross >= -epsilon) ||
        (first_cross <= epsilon && second_cross <= epsilon && third_cross <= epsilon);
}

static bool modeling_projected_polygon_is_simple(
    const modeling_projected_point* points,
    size_t point_count)
{
    size_t first_edge;
    if (points == NULL || point_count < 3U) return false;
    for (first_edge = 0U; first_edge < point_count; ++first_edge)
    {
        const size_t first_next = (first_edge + 1U) % point_count;
        size_t second_edge;
        for (second_edge = first_edge + 1U; second_edge < point_count; ++second_edge)
        {
            const size_t second_next = (second_edge + 1U) % point_count;
            if (first_edge == second_next || first_next == second_edge) continue;
            if (modeling_projected_segments_intersect(
                    points[first_edge], points[first_next],
                    points[second_edge], points[second_next]))
            {
                return false;
            }
        }
    }
    return true;
}

static void modeling_report_reset(henka_authoring_modeling_report* report)
{
    if (report == NULL) return;
    memset(report, 0, sizeof(*report));
    report->primary_vertex_id = HENKA_AUTHORING_INVALID_ID;
    report->primary_edge_id = HENKA_AUTHORING_INVALID_ID;
    report->primary_face_id = HENKA_AUTHORING_INVALID_ID;
}

static int modeling_vertex_id_compare(const void* left_pointer, const void* right_pointer)
{
    const henka_authoring_vertex_id left = *(const henka_authoring_vertex_id*)left_pointer;
    const henka_authoring_vertex_id right = *(const henka_authoring_vertex_id*)right_pointer;
    return left < right ? -1 : left > right ? 1 : 0;
}

static bool modeling_sorted_vertex_ids_contains(
    const henka_authoring_vertex_id* sorted_ids,
    size_t count,
    henka_authoring_vertex_id vertex_id)
{
    size_t low = 0U;
    size_t high = count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2U;
        if (sorted_ids[middle] < vertex_id)
        {
            low = middle + 1U;
        }
        else
        {
            high = middle;
        }
    }
    return low < count && sorted_ids[low] == vertex_id;
}

static size_t modeling_active_vertex_count(const henka_authoring_mesh* mesh)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    size_t count = 0U;
    size_t slot;
    for (slot = 0U; slot < desc.max_vertices; ++slot)
    {
        henka_authoring_vertex_id id;
        count += henka_authoring_mesh_get_vertex_id_at(mesh, slot, &id) == HENKA_SUCCESS ? 1U : 0U;
    }
    return count;
}

static bool modeling_face_geometry_is_valid(const henka_authoring_mesh* mesh)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    size_t slot;
    for (slot = 0U; slot < desc.max_faces; ++slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face = henka_authoring_mesh_get_face_id_at(mesh, slot, &face_id) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_face(mesh, face_id)
            : NULL;
        henka_vec3 normal = {0.0f, 0.0f, 0.0f};
        size_t corner;
        if (face == NULL) continue;
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex* first = henka_authoring_mesh_get_vertex(
                mesh, face->vertices[corner]);
            const henka_authoring_vertex* second = henka_authoring_mesh_get_vertex(
                mesh, face->vertices[(corner + 1U) % face->corner_count]);
            if (first == NULL || second == NULL ||
                !modeling_finite_vec3(first->position) || !modeling_finite_vec3(second->position) ||
                henka_vec3_length(henka_vec3_subtract(second->position, first->position)) <= 1.0e-7f)
            {
                return false;
            }
            normal.x += (first->position.y - second->position.y) *
                (first->position.z + second->position.z);
            normal.y += (first->position.z - second->position.z) *
                (first->position.x + second->position.x);
            normal.z += (first->position.x - second->position.x) *
                (first->position.y + second->position.y);
        }
        if (henka_vec3_length(normal) <= 1.0e-7f) return false;
    }
    return modeling_active_vertex_count(mesh) > 0U;
}

static henka_authoring_vertex_id modeling_mapped_vertex(
    const henka_authoring_vertex_id* selected,
    const henka_authoring_vertex_id* representatives,
    size_t count,
    henka_authoring_vertex_id id)
{
    size_t index;
    for (index = 0U; index < count; ++index)
    {
        if (selected[index] == id) return representatives[index];
    }
    return id;
}

static henka_result modeling_find_edge_for_pair(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first,
    henka_authoring_vertex_id second,
    henka_authoring_edge_id* out_edge_id)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    size_t slot;
    const henka_authoring_vertex_id low = first < second ? first : second;
    const henka_authoring_vertex_id high = first < second ? second : first;
    if (out_edge_id == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_edge_id = HENKA_AUTHORING_INVALID_ID;
    for (slot = 0U; slot < desc.max_edges; ++slot)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge_id_at(mesh, slot, &edge_id) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_edge(mesh, edge_id)
            : NULL;
        if (edge != NULL && edge->vertices[0] == low && edge->vertices[1] == high)
        {
            *out_edge_id = edge->id;
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

static void modeling_destroy_merge_updates(
    henka_authoring_face_loop_update* updates,
    size_t update_count);

static henka_result modeling_build_merge_updates(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* selected,
    const henka_authoring_vertex_id* representatives,
    size_t selected_count,
    henka_authoring_face_loop_update** out_updates,
    size_t* out_update_count)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    henka_authoring_face_loop_update* updates = NULL;
    henka_authoring_vertex_id* mapped = NULL;
    henka_vec2* mapped_uvs = NULL;
    size_t update_count = 0U;
    size_t updates_bytes;
    size_t mapped_bytes;
    size_t mapped_uv_bytes;
    size_t slot;
    henka_result result = HENKA_SUCCESS;
    if (out_updates == NULL || out_update_count == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_updates = NULL;
    *out_update_count = 0U;
    if (!henka_checked_size_multiply(
            desc.max_faces, sizeof(*updates), &updates_bytes) ||
        !henka_checked_size_multiply(
            desc.max_face_corners, sizeof(*mapped), &mapped_bytes) ||
        !henka_checked_size_multiply(
            desc.max_face_corners, sizeof(*mapped_uvs), &mapped_uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    updates = henka_calloc(1U, updates_bytes);
    mapped = henka_malloc(mapped_bytes);
    mapped_uvs = henka_malloc(mapped_uv_bytes);
    if (updates == NULL || mapped == NULL || mapped_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (slot = 0U; slot < desc.max_faces; ++slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face = henka_authoring_mesh_get_face_id_at(mesh, slot, &face_id) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_face(mesh, face_id)
            : NULL;
        size_t mapped_count = 0U;
        size_t mapped_vertex_bytes;
        size_t mapped_corner_uv_bytes;
        size_t corner;
        if (face == NULL) continue;
        if (face->corner_count > desc.max_face_corners)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex_id mapped_id = modeling_mapped_vertex(
                selected, representatives, selected_count, face->vertices[corner]);
            if (mapped_count == 0U || mapped[mapped_count - 1U] != mapped_id)
            {
                mapped[mapped_count++] = mapped_id;
            }
        }
        if (mapped_count > 1U && mapped[0] == mapped[mapped_count - 1U]) --mapped_count;
        updates[update_count].face_id = face_id;
        updates[update_count].material_region = face->material_region;
        updates[update_count].smooth = face->smooth;
        if (mapped_count < 3U)
        {
            updates[update_count].remove = true;
            ++update_count;
            continue;
        }
        if (!henka_checked_size_multiply(
                mapped_count, sizeof(*updates[update_count].vertices), &mapped_vertex_bytes) ||
            !henka_checked_size_multiply(
                mapped_count, sizeof(*updates[update_count].uvs), &mapped_corner_uv_bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        updates[update_count].vertices = henka_malloc(mapped_vertex_bytes);
        updates[update_count].uvs = henka_malloc(mapped_corner_uv_bytes);
        if (updates[update_count].vertices == NULL || updates[update_count].uvs == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto cleanup;
        }
        memcpy((void*)(uintptr_t)updates[update_count].vertices, mapped, mapped_vertex_bytes);
        updates[update_count].corner_count = mapped_count;
        for (corner = 0U; corner < mapped_count; ++corner)
        {
            size_t source_corner;
            size_t chosen = SIZE_MAX;
            henka_authoring_vertex_id lowest_source = HENKA_AUTHORING_INVALID_ID;
            for (source_corner = 0U; source_corner < face->corner_count; ++source_corner)
            {
                const henka_authoring_vertex_id source_id = face->vertices[source_corner];
                const henka_authoring_vertex_id source_mapped = modeling_mapped_vertex(
                    selected, representatives, selected_count, source_id);
                if (source_mapped != mapped[corner]) continue;
                if (source_id == mapped[corner])
                {
                    chosen = source_corner;
                    break;
                }
                if (lowest_source == HENKA_AUTHORING_INVALID_ID || source_id < lowest_source)
                {
                    lowest_source = source_id;
                    chosen = source_corner;
                }
            }
            if (chosen == SIZE_MAX)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            mapped_uvs[corner] = face->uvs[chosen];
        }
        memcpy((void*)(uintptr_t)updates[update_count].uvs, mapped_uvs, mapped_corner_uv_bytes);
        ++update_count;
    }
    henka_free(mapped);
    henka_free(mapped_uvs);
    *out_updates = updates;
    *out_update_count = update_count;
    return HENKA_SUCCESS;

cleanup:
    henka_free(mapped);
    henka_free(mapped_uvs);
    modeling_destroy_merge_updates(updates, desc.max_faces);
    return result;
}

static void modeling_destroy_merge_updates(
    henka_authoring_face_loop_update* updates,
    size_t update_count)
{
    size_t index;
    if (updates == NULL) return;
    for (index = 0U; index < update_count; ++index)
    {
        henka_free((void*)(uintptr_t)updates[index].vertices);
        henka_free((void*)(uintptr_t)updates[index].uvs);
    }
    henka_free(updates);
}

static henka_result modeling_apply_merge(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* selected,
    const henka_authoring_vertex_id* mappings,
    size_t selected_count,
    const henka_authoring_vertex_id* survivors,
    const henka_vec3* representative_position,
    size_t representative_count,
    henka_authoring_vertex_id* out_survivors,
    size_t survivor_capacity,
    size_t* out_survivor_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_loop_update* updates = NULL;
    size_t update_count = 0U;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result result;
    size_t index;

    if (mesh == NULL || selected == NULL || mappings == NULL || survivors == NULL || selected_count < 2U ||
        representative_position == NULL || representative_count == 0U || out_survivors == NULL ||
        out_survivor_count == NULL ||
        survivor_capacity < representative_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_survivor_count = 0U;
    modeling_report_reset(out_report);
    for (index = 0U; index < representative_count; ++index)
    {
        if (out_survivors != NULL) out_survivors[index] = survivors[index];
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) return result;
    for (index = 0U; index < representative_count; ++index)
    {
        result = henka_authoring_mesh_set_vertex_position(
            candidate, survivors[index], representative_position[index]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    result = modeling_build_merge_updates(
        candidate, selected, mappings, selected_count, &updates, &update_count);
    if (result != HENKA_SUCCESS) goto cleanup;
    result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, updates, update_count);
    if (result != HENKA_SUCCESS) goto cleanup;

    /* Hardness is an OR over all old edges that map to the same surviving
     * endpoint pair. The reconciliation seam preserves exact endpoint-pair
     * IDs; this pass covers newly created pairs caused by a collapse. */
    {
        const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
        size_t slot;
        for (slot = 0U; slot < desc.max_edges; ++slot)
        {
            henka_authoring_edge_id edge_id;
            const henka_authoring_edge* old_edge = henka_authoring_mesh_get_edge_id_at(mesh, slot, &edge_id) == HENKA_SUCCESS
                ? henka_authoring_mesh_get_edge(mesh, edge_id)
                : NULL;
            henka_authoring_vertex_id first;
            henka_authoring_vertex_id second;
            henka_authoring_edge_id new_edge_id;
            if (old_edge == NULL || !old_edge->hard) continue;
            first = modeling_mapped_vertex(selected, mappings, selected_count, old_edge->vertices[0]);
            second = modeling_mapped_vertex(selected, mappings, selected_count, old_edge->vertices[1]);
            if (first == second) continue;
            if (modeling_find_edge_for_pair(candidate, first, second, &new_edge_id) == HENKA_SUCCESS)
            {
                result = henka_authoring_mesh_set_edge_hard(candidate, new_edge_id, true);
                if (result != HENKA_SUCCESS) goto cleanup;
            }
        }
    }
    for (index = 0U; index < selected_count; ++index)
    {
        bool is_representative = false;
        size_t representative_index;
        for (representative_index = 0U; representative_index < representative_count; ++representative_index)
        {
            if (selected[index] == survivors[representative_index])
            {
                is_representative = true;
                break;
            }
        }
        if (!is_representative)
        {
            /* Each non-representative selected ID is removed exactly once. */
            result = henka_authoring_mesh_remove_vertex(candidate, selected[index]);
            if (result != HENKA_SUCCESS) goto cleanup;
        }
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        henka_authoring_mesh_get_counts(candidate).faces == 0U ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_survivor_count = representative_count;
        if (out_report != NULL)
        {
            out_report->changed = true;
            out_report->removed_vertices = before.vertices > after.vertices ? before.vertices - after.vertices : 0U;
            out_report->created_vertices = after.vertices > before.vertices ? after.vertices - before.vertices : 0U;
            out_report->removed_edges = before.edges > after.edges ? before.edges - after.edges : 0U;
            out_report->created_edges = after.edges > before.edges ? after.edges - before.edges : 0U;
            out_report->removed_faces = before.faces > after.faces ? before.faces - after.faces : 0U;
            out_report->created_faces = after.faces > before.faces ? after.faces - before.faces : 0U;
            out_report->primary_vertex_id = survivors[0];
        }
    }

cleanup:
    modeling_destroy_merge_updates(updates, update_count);
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_merge_vertices(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    henka_authoring_vertex_merge_mode mode,
    henka_authoring_vertex_id active_vertex_id,
    henka_authoring_vertex_id* out_surviving_vertices,
    size_t survivor_capacity,
    size_t* out_survivor_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_vertex_id* selected = NULL;
    henka_authoring_vertex_id representatives[1];
    henka_vec3 representative_position[1];
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh) : (henka_authoring_mesh_desc){0};
    size_t selected_bytes;
    size_t index;
    double sum_x = 0.0;
    double sum_y = 0.0;
    double sum_z = 0.0;
    henka_result result;
    if (out_survivor_count != NULL) *out_survivor_count = 0U;
    modeling_report_reset(out_report);
    if (mesh == NULL || vertex_ids == NULL || vertex_count < 2U || mode > HENKA_AUTHORING_VERTEX_MERGE_ACTIVE ||
        out_surviving_vertices == NULL || out_survivor_count == NULL || survivor_capacity < 1U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (vertex_count > desc.max_vertices ||
        !henka_checked_size_multiply(vertex_count, sizeof(*selected), &selected_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    selected = henka_malloc(selected_bytes);
    if (selected == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    memcpy(selected, vertex_ids, selected_bytes);
    qsort(selected, vertex_count, sizeof(*selected), modeling_vertex_id_compare);
    for (index = 0U; index < vertex_count; ++index)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, selected[index]);
        if (vertex == NULL || (index > 0U && selected[index - 1U] == selected[index]))
        {
            henka_free(selected);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        sum_x += (double)vertex->position.x;
        sum_y += (double)vertex->position.y;
        sum_z += (double)vertex->position.z;
    }
    representatives[0] = mode == HENKA_AUTHORING_VERTEX_MERGE_ACTIVE
        ? active_vertex_id : selected[0];
    if (mode == HENKA_AUTHORING_VERTEX_MERGE_ACTIVE)
    {
        bool active_selected = false;
        for (index = 0U; index < vertex_count; ++index)
            active_selected = active_selected || selected[index] == active_vertex_id;
        if (!active_selected)
        {
            henka_free(selected);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        representative_position[0] = henka_authoring_mesh_get_vertex(mesh, active_vertex_id)->position;
    }
    else
    {
        representative_position[0] = (henka_vec3){
            (float)(sum_x / (double)vertex_count),
            (float)(sum_y / (double)vertex_count),
            (float)(sum_z / (double)vertex_count)};
        if (!modeling_finite_vec3(representative_position[0]))
        {
            henka_free(selected);
            return HENKA_ERROR_NUMERIC_RANGE;
        }
    }
    {
        henka_authoring_vertex_id* maps = henka_malloc(selected_bytes);
        if (maps == NULL)
        {
            henka_free(selected);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        for (index = 0U; index < vertex_count; ++index) maps[index] = representatives[0];
        result = modeling_apply_merge(mesh, selected, maps, vertex_count,
            representatives, representative_position, 1U, out_surviving_vertices, survivor_capacity,
            out_survivor_count, out_report);
        henka_free(maps);
    }
    henka_free(selected);
    return result;
}

static float modeling_stitch_axis(henka_vec3 v,unsigned int axis)
{return axis==0U?v.x:axis==1U?v.y:v.z;}

typedef struct modeling_stitch_point {double x,y;} modeling_stitch_point;
static modeling_stitch_point modeling_stitch_project(henka_vec3 p,unsigned int axis)
{
    if (axis==0U) return (modeling_stitch_point){p.y,p.z};
    if (axis==1U) return (modeling_stitch_point){p.x,p.z};
    return (modeling_stitch_point){p.x,p.y};
}
static double modeling_stitch_cross(modeling_stitch_point a,modeling_stitch_point b,modeling_stitch_point c)
{return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);}
static bool modeling_stitch_on(modeling_stitch_point a,modeling_stitch_point b,modeling_stitch_point c)
{return c.x>=fmin(a.x,b.x) && c.x<=fmax(a.x,b.x) && c.y>=fmin(a.y,b.y) && c.y<=fmax(a.y,b.y);}
static bool modeling_stitch_intersects(modeling_stitch_point a,modeling_stitch_point b,
    modeling_stitch_point c,modeling_stitch_point d)
{
    const double p=modeling_stitch_cross(a,b,c),q=modeling_stitch_cross(a,b,d);
    const double r=modeling_stitch_cross(c,d,a),s=modeling_stitch_cross(c,d,b);
    return (((p<0.0 && q>0.0)||(p>0.0 && q<0.0)) &&
        ((r<0.0 && s>0.0)||(r>0.0 && s<0.0))) ||
        (p==0.0 && modeling_stitch_on(a,b,c)) || (q==0.0 && modeling_stitch_on(a,b,d)) ||
        (r==0.0 && modeling_stitch_on(c,d,a)) || (s==0.0 && modeling_stitch_on(c,d,b));
}
static int modeling_stitch_face_side(const henka_authoring_mesh* mesh,
    const henka_authoring_face* face,unsigned int axis,float plane)
{
    int side=0;
    for (size_t i=0U;i<face->corner_count;++i)
    {
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,face->vertices[i]);
        if (!v) return 0;
        const float position=modeling_stitch_axis(v->position,axis);
        const int next=position<plane?-1:position>plane?1:0;
        if (next && side && next!=side) return 0;
        if (next) side=next;
    }
    return side;
}

static int modeling_stitch_edge_direction(const henka_authoring_face* face,
    henka_authoring_vertex_id first,henka_authoring_vertex_id second)
{
    for (size_t i=0U;i<face->corner_count;++i)
    {
        const size_t j=(i+1U)%face->corner_count;
        if (face->vertices[i]==first && face->vertices[j]==second) return 1;
        if (face->vertices[i]==second && face->vertices[j]==first) return -1;
    }
    return 0;
}

henka_result henka_authoring_mesh_stitch_coincident_boundary_loops(
    henka_authoring_mesh* mesh,const henka_authoring_vertex_id* first,
    const henka_authoring_vertex_id* second,size_t count,unsigned int axis,
    henka_authoring_modeling_report* out_report)
{
    modeling_report_reset(out_report);
    if (!mesh || !first || !second || count<3U || axis>2U ||
        !henka_authoring_mesh_validate(mesh)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    const henka_authoring_mesh_counts before=henka_authoring_mesh_get_counts(mesh);
    if (count>before.vertices/2U || count>SIZE_MAX/(2U*sizeof(henka_authoring_vertex_id)) ||
        count>SIZE_MAX/sizeof(henka_vec3)) return HENKA_ERROR_LIMIT;
    const henka_authoring_vertex* v0=henka_authoring_mesh_get_vertex(mesh,first[0]);
    if (!v0) return HENKA_ERROR_INVALID_ARGUMENT;
    const float plane=modeling_stitch_axis(v0->position,axis);
    /* Exact matching and disjoint IDs/positions, not transitive proximity
     * clustering. Each plane position must occur solely in its named pair. */
    for (size_t i=0U;i<count;++i)
    {
        const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(mesh,first[i]);
        const henka_authoring_vertex* b=henka_authoring_mesh_get_vertex(mesh,second[i]);
        if (!a || !b || first[i]==second[i] || a->position.x!=b->position.x ||
            a->position.y!=b->position.y || a->position.z!=b->position.z ||
            modeling_stitch_axis(a->position,axis)!=plane) return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0U;j<i;++j)
        {
            const henka_authoring_vertex* prior=henka_authoring_mesh_get_vertex(mesh,first[j]);
            if (first[i]==first[j] || second[i]==second[j] || first[i]==second[j] || second[i]==first[j] ||
                (prior->position.x==a->position.x && prior->position.y==a->position.y &&
                 prior->position.z==a->position.z)) return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    for (size_t i=0U;i<count;++i)
    {
        const size_t j=(i+1U)%count,k=(i+2U)%count;
        const modeling_stitch_point a=modeling_stitch_project(henka_authoring_mesh_get_vertex(mesh,first[i])->position,axis);
        const modeling_stitch_point b=modeling_stitch_project(henka_authoring_mesh_get_vertex(mesh,first[j])->position,axis);
        const modeling_stitch_point c=modeling_stitch_project(henka_authoring_mesh_get_vertex(mesh,first[k])->position,axis);
        /* A collinear advance is acceptable; immediately reversing over the
         * preceding edge is not. Nonadjacent crossing/touching also fails. */
        if (modeling_stitch_cross(a,b,c)==0.0 &&
            (a.x-b.x)*(c.x-b.x)+(a.y-b.y)*(c.y-b.y)>0.0)
            return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t n=i+2U;n<count;++n)
        {
            const size_t next=(n+1U)%count;
            if (next==i) continue;
            const modeling_stitch_point d=modeling_stitch_project(henka_authoring_mesh_get_vertex(mesh,first[n])->position,axis);
            const modeling_stitch_point e=modeling_stitch_project(henka_authoring_mesh_get_vertex(mesh,first[next])->position,axis);
            if (modeling_stitch_intersects(a,b,d,e)) return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    int first_side=0,direction=0;
    for (size_t i=0U;i<count;++i)
    {
        const size_t j=(i+1U)%count;
        henka_authoring_edge_id ae,be;
        if (modeling_find_edge_for_pair(mesh,first[i],first[j],&ae)!=HENKA_SUCCESS ||
            modeling_find_edge_for_pair(mesh,second[i],second[j],&be)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_authoring_edge* a=henka_authoring_mesh_get_edge(mesh,ae);
        const henka_authoring_edge* b=henka_authoring_mesh_get_edge(mesh,be);
        if (!a || !b || a->face_count!=1U || b->face_count!=1U) return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_authoring_face* af=henka_authoring_mesh_get_face(mesh,a->faces[0]);
        const henka_authoring_face* bf=henka_authoring_mesh_get_face(mesh,b->faces[0]);
        if (!af || !bf) return HENKA_ERROR_INVALID_ARGUMENT;
        const int as=modeling_stitch_face_side(mesh,af,axis,plane),bs=modeling_stitch_face_side(mesh,bf,axis,plane);
        const int ad=modeling_stitch_edge_direction(af,first[i],first[j]);
        const int bd=modeling_stitch_edge_direction(bf,second[i],second[j]);
        if (!as || as!=-bs || !ad || ad!=-bd || (first_side && as!=first_side) ||
            (direction && direction!=ad))
            return HENKA_ERROR_INVALID_ARGUMENT;
        first_side=as;direction=ad;
    }
    size_t plane_edges=0U;
    for (size_t i=0U;i<desc.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,id);
        if (modeling_stitch_axis(v->position,axis)!=plane) continue;
        bool found=false;
        for (size_t j=0U;j<count;++j) if (id==first[j] || id==second[j]) {found=true;break;}
        if (!found) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t i=0U;i<desc.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        if (!modeling_stitch_face_side(mesh,henka_authoring_mesh_get_face(mesh,id),axis,plane))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t i=0U;i<desc.max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        const float a=modeling_stitch_axis(henka_authoring_mesh_get_vertex(mesh,edge->vertices[0])->position,axis);
        const float b=modeling_stitch_axis(henka_authoring_mesh_get_vertex(mesh,edge->vertices[1])->position,axis);
        if ((a<plane && b>plane) || (a>plane && b<plane)) return HENKA_ERROR_INVALID_ARGUMENT;
        if (a==plane && b==plane) ++plane_edges;
    }
    if (plane_edges!=count*2U) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_vertex_id* selected=henka_malloc(count*2U*sizeof(*selected));
    henka_authoring_vertex_id* maps=henka_malloc(count*2U*sizeof(*maps));
    henka_authoring_vertex_id* survivors=henka_malloc(count*sizeof(*survivors));
    henka_vec3* positions=henka_malloc(count*sizeof(*positions));
    henka_authoring_mesh* candidate=NULL;
    henka_result r=HENKA_ERROR_OUT_OF_MEMORY;
    if (!selected || !maps || !survivors || !positions) goto cleanup;
    for (size_t i=0U;i<count;++i)
    {
        selected[i]=first[i];selected[count+i]=second[i];
        maps[i]=first[i];maps[count+i]=first[i];
        positions[i]=henka_authoring_mesh_get_vertex(mesh,first[i])->position;
    }
    r=henka_authoring_mesh_clone(mesh,&candidate);
    size_t survivor_count=0U;
    henka_authoring_modeling_report report={0};
    if (r==HENKA_SUCCESS) r=modeling_apply_merge(candidate,selected,maps,count*2U,first,
        positions,count,survivors,count,&survivor_count,&report);
    if (r!=HENKA_SUCCESS) goto cleanup;
    /* Existing merge preserves hard edges; explicit seam tags must follow
     * remapped endpoint pairs too. Copy both flags without changing UVs. */
    for (size_t i=0U;i<desc.max_edges && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_edge_id id,new_id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        if (!edge->seam && !edge->hard) continue;
        const henka_authoring_vertex_id a=modeling_mapped_vertex(selected,maps,count*2U,edge->vertices[0]);
        const henka_authoring_vertex_id b=modeling_mapped_vertex(selected,maps,count*2U,edge->vertices[1]);
        r=modeling_find_edge_for_pair(candidate,a,b,&new_id);
        if (r==HENKA_SUCCESS && edge->seam) r=henka_authoring_mesh_set_edge_seam(candidate,new_id,true);
        if (r==HENKA_SUCCESS && edge->hard) r=henka_authoring_mesh_set_edge_hard(candidate,new_id,true);
    }
    const henka_authoring_mesh_counts after=henka_authoring_mesh_get_counts(candidate);
    if (r==HENKA_SUCCESS && (survivor_count!=count || after.vertices!=before.vertices-count ||
        after.edges!=before.edges-count || after.faces!=before.faces)) r=HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<count && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_edge_id id;
        r=modeling_find_edge_for_pair(candidate,first[i],first[(i+1U)%count],&id);
        if (r==HENKA_SUCCESS && henka_authoring_mesh_get_edge_face_count(candidate,id)!=2U)
            r=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (r==HENKA_SUCCESS && !henka_authoring_mesh_validate(candidate)) r=HENKA_ERROR_INVALID_ARGUMENT;
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_copy(mesh,candidate);
    if (r==HENKA_SUCCESS && out_report) *out_report=report;
cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(positions);henka_free(survivors);henka_free(maps);henka_free(selected);
    return r;
}

typedef struct modeling_spatial_cell
{
    int64_t x;
    int64_t y;
    int64_t z;
    size_t head;
    bool used;
} modeling_spatial_cell;

static size_t modeling_spatial_hash(int64_t x, int64_t y, int64_t z, size_t capacity)
{
    uint64_t value = (uint64_t)x * UINT64_C(73856093) ^
        (uint64_t)y * UINT64_C(19349663) ^ (uint64_t)z * UINT64_C(83492791);
    return (size_t)(value % (uint64_t)capacity);
}

static bool modeling_spatial_cell_lookup(
    modeling_spatial_cell* table,
    size_t capacity,
    int64_t x,
    int64_t y,
    int64_t z,
    size_t* out_slot)
{
    size_t probe;
    size_t slot = modeling_spatial_hash(x, y, z, capacity);
    for (probe = 0U; probe < capacity; ++probe)
    {
        modeling_spatial_cell* cell = &table[slot];
        if (!cell->used)
        {
            if (out_slot != NULL) *out_slot = slot;
            return false;
        }
        if (cell->x == x && cell->y == y && cell->z == z)
        {
            if (out_slot != NULL) *out_slot = slot;
            return true;
        }
        slot = (slot + 1U) % capacity;
    }
    return false;
}

static bool modeling_quantize_cell(float value, float tolerance, int64_t* out_cell)
{
    const double scaled = floor((double)value / (double)tolerance);
    if (out_cell == NULL || !isfinite(scaled) || scaled < (double)INT64_MIN || scaled > (double)INT64_MAX)
    {
        return false;
    }
    *out_cell = (int64_t)scaled;
    return true;
}

henka_result henka_authoring_mesh_merge_vertices_by_distance(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    float tolerance,
    henka_authoring_vertex_id* out_surviving_vertices,
    size_t survivor_capacity,
    size_t* out_survivor_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_vertex_id* selected = NULL;
    henka_authoring_vertex_id* representatives = NULL;
    henka_authoring_vertex_id* mappings = NULL;
    henka_vec3* representative_positions = NULL;
    size_t* parent = NULL;
    size_t* next = NULL;
    int64_t* cell_x = NULL;
    int64_t* cell_y = NULL;
    int64_t* cell_z = NULL;
    modeling_spatial_cell* table = NULL;
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh) : (henka_authoring_mesh_desc){0};
    size_t table_capacity;
    size_t index;
    size_t representative_count = 0U;
    bool changed = false;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_survivor_count != NULL) *out_survivor_count = 0U;
    modeling_report_reset(out_report);
    if (mesh == NULL || vertex_ids == NULL || vertex_count < 2U ||
        !modeling_finite_scalar(tolerance) || tolerance <= 0.0f || out_surviving_vertices == NULL ||
        out_survivor_count == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (vertex_count > desc.max_vertices ||
        !henka_checked_size_multiply(vertex_count, sizeof(*selected), &table_capacity) ||
        vertex_count > (SIZE_MAX - 1U) / 2U || survivor_capacity < 1U)
    {
        return HENKA_ERROR_LIMIT;
    }
    selected = henka_malloc(vertex_count * sizeof(*selected));
    parent = henka_malloc(vertex_count * sizeof(*parent));
    next = henka_malloc(vertex_count * sizeof(*next));
    cell_x = henka_malloc(vertex_count * sizeof(*cell_x));
    cell_y = henka_malloc(vertex_count * sizeof(*cell_y));
    cell_z = henka_malloc(vertex_count * sizeof(*cell_z));
    representatives = henka_malloc(vertex_count * sizeof(*representatives));
    mappings = henka_malloc(vertex_count * sizeof(*mappings));
    representative_positions = henka_malloc(vertex_count * sizeof(*representative_positions));
    table_capacity = vertex_count * 2U + 1U;
    table = henka_calloc(table_capacity, sizeof(*table));
    if (selected == NULL || parent == NULL || next == NULL || cell_x == NULL || cell_y == NULL ||
        cell_z == NULL || representatives == NULL || mappings == NULL ||
        representative_positions == NULL || table == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    memcpy(selected, vertex_ids, vertex_count * sizeof(*selected));
    qsort(selected, vertex_count, sizeof(*selected), modeling_vertex_id_compare);
    for (index = 0U; index < vertex_count; ++index)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, selected[index]);
        if (vertex == NULL || (index > 0U && selected[index - 1U] == selected[index]) ||
            !modeling_quantize_cell(vertex->position.x, tolerance, &cell_x[index]) ||
            !modeling_quantize_cell(vertex->position.y, tolerance, &cell_y[index]) ||
            !modeling_quantize_cell(vertex->position.z, tolerance, &cell_z[index]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        parent[index] = index;
        next[index] = SIZE_MAX;
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        size_t slot = SIZE_MAX;
        const bool found = modeling_spatial_cell_lookup(
            table, table_capacity, cell_x[index], cell_y[index], cell_z[index], &slot);
        if (slot >= table_capacity)
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto cleanup;
        }
        if (!found)
        {
            table[slot].used = true;
            table[slot].x = cell_x[index];
            table[slot].y = cell_y[index];
            table[slot].z = cell_z[index];
            table[slot].head = index;
        }
        else
        {
            next[index] = table[slot].head;
            table[slot].head = index;
        }
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        int64_t dx;
        int64_t dy;
        int64_t dz;
        for (dx = -1; dx <= 1; ++dx)
        {
            for (dy = -1; dy <= 1; ++dy)
            {
                for (dz = -1; dz <= 1; ++dz)
                {
                    size_t slot;
                    int64_t neighbor_x;
                    int64_t neighbor_y;
                    int64_t neighbor_z;
                    size_t other;
                    if ((dx < 0 && cell_x[index] == INT64_MIN) ||
                        (dy < 0 && cell_y[index] == INT64_MIN) ||
                        (dz < 0 && cell_z[index] == INT64_MIN) ||
                        (dx > 0 && cell_x[index] == INT64_MAX) ||
                        (dy > 0 && cell_y[index] == INT64_MAX) ||
                        (dz > 0 && cell_z[index] == INT64_MAX))
                    {
                        continue;
                    }
                    neighbor_x = cell_x[index] + dx;
                    neighbor_y = cell_y[index] + dy;
                    neighbor_z = cell_z[index] + dz;
                    if (!modeling_spatial_cell_lookup(table, table_capacity,
                        neighbor_x, neighbor_y, neighbor_z, &slot)) continue;
                    other = table[slot].head;
                    while (other != SIZE_MAX)
                    {
                        if (other > index)
                        {
                            const henka_authoring_vertex* left = henka_authoring_mesh_get_vertex(
                                mesh, selected[index]);
                            const henka_authoring_vertex* right = henka_authoring_mesh_get_vertex(
                                mesh, selected[other]);
                            const double x = (double)left->position.x - (double)right->position.x;
                            const double y = (double)left->position.y - (double)right->position.y;
                            const double z = (double)left->position.z - (double)right->position.z;
                            const double distance_squared = x * x + y * y + z * z;
                            const double tolerance_squared = (double)tolerance * (double)tolerance;
                            if (distance_squared <= tolerance_squared)
                            {
                                size_t left_root = index;
                                size_t right_root = other;
                                while (parent[left_root] != left_root) left_root = parent[left_root];
                                while (parent[right_root] != right_root) right_root = parent[right_root];
                                if (left_root != right_root)
                                {
                                    if (left_root < right_root) parent[right_root] = left_root;
                                    else parent[left_root] = right_root;
                                    changed = true;
                                }
                            }
                        }
                        other = next[other];
                    }
                }
            }
        }
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        size_t root = index;
        while (parent[root] != root) root = parent[root];
        parent[index] = root;
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        size_t member;
        if (parent[index] != index) continue;
        representatives[representative_count] = selected[index];
        {
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;
            size_t count = 0U;
            for (member = 0U; member < vertex_count; ++member)
            {
                if (parent[member] == index)
                {
                    const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
                        mesh, selected[member]);
                    x += (double)vertex->position.x;
                    y += (double)vertex->position.y;
                    z += (double)vertex->position.z;
                    ++count;
                }
            }
            representative_positions[representative_count] = (henka_vec3){
                (float)(x / (double)count), (float)(y / (double)count), (float)(z / (double)count)};
            if (!modeling_finite_vec3(representative_positions[representative_count]))
            {
                result = HENKA_ERROR_NUMERIC_RANGE;
                goto cleanup;
            }
        }
        ++representative_count;
    }
    if (survivor_capacity < representative_count)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        size_t representative_index;
        size_t root = parent[index];
        for (representative_index = 0U; representative_index < representative_count; ++representative_index)
        {
            if (representatives[representative_index] == selected[root]) break;
        }
        if (representative_index == representative_count)
        {
            result = HENKA_ERROR_UNKNOWN;
            goto cleanup;
        }
        mappings[index] = representatives[representative_index];
    }
    if (!changed)
    {
        memcpy(out_surviving_vertices, representatives, representative_count * sizeof(*representatives));
        *out_survivor_count = representative_count;
        if (out_report != NULL) out_report->changed = false;
        result = HENKA_SUCCESS;
        goto cleanup;
    }
    result = modeling_apply_merge(mesh, selected, mappings, vertex_count,
        representatives, representative_positions, representative_count, out_surviving_vertices,
        survivor_capacity, out_survivor_count, out_report);

cleanup:
    henka_free(selected);
    henka_free(representatives);
    henka_free(mappings);
    henka_free(representative_positions);
    henka_free(parent);
    henka_free(next);
    henka_free(cell_x);
    henka_free(cell_y);
    henka_free(cell_z);
    henka_free(table);
    return result;
}

static henka_result modeling_commit(
    henka_authoring_mesh* destination,
    henka_authoring_mesh* candidate)
{
    henka_result result = henka_authoring_mesh_copy(destination, candidate);
    henka_authoring_mesh_destroy(candidate);
    return result;
}

static bool modeling_face_contains_vertex(
    const henka_authoring_face* face,
    henka_authoring_vertex_id vertex_id,
    size_t* out_corner)
{
    size_t corner;
    if (face == NULL) return false;
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        if (face->vertices[corner] == vertex_id)
        {
            if (out_corner != NULL) *out_corner = corner;
            return true;
        }
    }
    return false;
}

static bool modeling_face_contains_edge(
    const henka_authoring_face* face,
    henka_authoring_edge_id edge_id,
    size_t* out_corner)
{
    size_t corner;
    if (face == NULL || face->edges == NULL)
    {
        return false;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        if (face->edges[corner] == edge_id)
        {
            if (out_corner != NULL) *out_corner = corner;
            return true;
        }
    }
    return false;
}

static bool modeling_face_contains_vertex_pair_edge(
    const henka_authoring_face* face,
    henka_authoring_vertex_id first_vertex_id,
    henka_authoring_vertex_id second_vertex_id)
{
    size_t corner;
    if (face == NULL || face->vertices == NULL || face->corner_count < 2U)
    {
        return false;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const size_t next = (corner + 1U) % face->corner_count;
        const henka_authoring_vertex_id first = face->vertices[corner];
        const henka_authoring_vertex_id second = face->vertices[next];
        if ((first == first_vertex_id && second == second_vertex_id) ||
            (first == second_vertex_id && second == first_vertex_id))
        {
            return true;
        }
    }
    return false;
}

static bool modeling_uv_near(henka_vec2 left, henka_vec2 right)
{
    return isfinite(left.x) && isfinite(left.y) && isfinite(right.x) && isfinite(right.y) &&
        fabsf(left.x - right.x) <= 1.0e-5f && fabsf(left.y - right.y) <= 1.0e-5f;
}

static henka_result modeling_dissolve_one_vertex(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id vertex_id)
{
    henka_authoring_mesh_desc desc = {0};
    henka_authoring_face_id* incident = NULL;
    henka_authoring_vertex_id* dissolved_vertices = NULL;
    henka_vec2* dissolved_uvs = NULL;
    size_t incident_count = 0U;
    size_t face_slot;
    size_t dissolved_vertices_bytes;
    size_t dissolved_uvs_bytes;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    if (mesh == NULL || henka_authoring_mesh_get_vertex(mesh, vertex_id) == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    incident = henka_malloc(desc.max_faces * sizeof(*incident));
    if (incident == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face = henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_face(mesh, face_id)
            : NULL;
        if (modeling_face_contains_vertex(face, vertex_id, NULL)) incident[incident_count++] = face_id;
    }
    if (incident_count == 0U)
    {
        result = henka_authoring_mesh_remove_vertex(mesh, vertex_id);
        goto cleanup;
    }
    if (incident_count == 1U)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, incident[0]);
        henka_authoring_face_loop_update update = {0};
        size_t corner;
        size_t write = 0U;
        if (face == NULL || face->corner_count <= 3U ||
            face->corner_count > desc.max_face_corners)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (!henka_checked_size_multiply(
                face->corner_count, sizeof(*dissolved_vertices), &dissolved_vertices_bytes) ||
            !henka_checked_size_multiply(
                face->corner_count, sizeof(*dissolved_uvs), &dissolved_uvs_bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        dissolved_vertices = henka_malloc(dissolved_vertices_bytes);
        dissolved_uvs = henka_malloc(dissolved_uvs_bytes);
        if (dissolved_vertices == NULL || dissolved_uvs == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto cleanup;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            if (face->vertices[corner] != vertex_id)
            {
                dissolved_vertices[write] = face->vertices[corner];
                dissolved_uvs[write++] = face->uvs[corner];
            }
        }
        update.face_id = face->id;
        update.vertices = dissolved_vertices;
        update.uvs = dissolved_uvs;
        update.corner_count = write;
        update.material_region = face->material_region;
        update.smooth = face->smooth;
        result = henka_authoring_mesh_apply_face_loop_updates_internal(mesh, &update, 1U);
        if (result == HENKA_SUCCESS) result = henka_authoring_mesh_remove_vertex(mesh, vertex_id);
        goto cleanup;
    }
    {
        henka_authoring_vertex_id* neighbors = NULL;
        henka_authoring_vertex_id* adjacent_first = NULL;
        henka_authoring_vertex_id* adjacent_second = NULL;
        henka_vec2* neighbor_uvs = NULL;
        henka_authoring_face_loop_update* updates = NULL;
        henka_authoring_vertex_id* boundary = NULL;
        henka_vec2* boundary_uvs = NULL;
        size_t neighbor_count = 0U;
        size_t adjacency_count = 0U;
        size_t boundary_bytes;
        size_t boundary_uv_bytes;
        size_t index;
        size_t start_index = SIZE_MAX;
        size_t current_index;
        size_t previous_index = SIZE_MAX;
        size_t boundary_count = 0U;
        uint32_t material_region = 0U;
        bool smooth = false;
        bool metadata_initialized = false;
        henka_vec2 center_uv = {0};

        size_t neighbor_capacity;
        if (!henka_checked_size_multiply(incident_count,2U,&neighbor_capacity) ||
            neighbor_capacity>SIZE_MAX/sizeof(*neighbors) ||
            neighbor_capacity>SIZE_MAX/sizeof(*neighbor_uvs) ||
            incident_count>SIZE_MAX/sizeof(*updates))
        {
            result = HENKA_ERROR_LIMIT;
            goto dissolve_cleanup;
        }
        neighbors = henka_calloc(neighbor_capacity, sizeof(*neighbors));
        adjacent_first = henka_calloc(incident_count, sizeof(*adjacent_first));
        adjacent_second = henka_calloc(incident_count, sizeof(*adjacent_second));
        neighbor_uvs = henka_calloc(neighbor_capacity, sizeof(*neighbor_uvs));
        updates = henka_calloc(incident_count, sizeof(*updates));
        if (neighbors == NULL || adjacent_first == NULL || adjacent_second == NULL ||
            neighbor_uvs == NULL || updates == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto dissolve_cleanup;
        }
        for (index = 0U; index < incident_count; ++index)
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, incident[index]);
            size_t corner;
            const henka_authoring_edge* previous_edge;
            const henka_authoring_edge* next_edge;
            if (face == NULL || face->corner_count != 3U ||
                !modeling_face_contains_vertex(face, vertex_id, &corner))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto dissolve_cleanup;
            }
            previous_edge = henka_authoring_mesh_get_edge(
                mesh, face->edges[(corner + face->corner_count - 1U) % face->corner_count]);
            next_edge = henka_authoring_mesh_get_edge(mesh, face->edges[corner]);
            if (previous_edge == NULL || next_edge == NULL || previous_edge->face_count != 2U ||
                next_edge->face_count != 2U || previous_edge->hard || next_edge->hard ||
                previous_edge->seam || next_edge->seam)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto dissolve_cleanup;
            }
            if (!metadata_initialized)
            {
                material_region = face->material_region;
                smooth = face->smooth;
                center_uv = face->uvs[corner];
                metadata_initialized = true;
            }
            else if (material_region != face->material_region || smooth != face->smooth)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto dissolve_cleanup;
            }
            /* The fan center can carry a distinct UV on each face even if
             * all retained boundary corners agree. Removing that center
             * would erase the chart split, just like an explicit radial seam. */
            if (!modeling_uv_near(center_uv, face->uvs[corner]))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto dissolve_cleanup;
            }
            adjacent_first[adjacency_count] = face->vertices[(corner + 2U) % 3U];
            adjacent_second[adjacency_count] = face->vertices[(corner + 1U) % 3U];
            ++adjacency_count;
            {
                const henka_authoring_vertex_id pair[2] = {
                    adjacent_first[adjacency_count - 1U], adjacent_second[adjacency_count - 1U]};
                size_t pair_index;
                for (pair_index = 0U; pair_index < 2U; ++pair_index)
                {
                    size_t neighbor_index;
                    bool found = false;
                    for (neighbor_index = 0U; neighbor_index < neighbor_count; ++neighbor_index)
                    {
                        if (neighbors[neighbor_index] == pair[pair_index])
                        {
                            if (!modeling_uv_near(neighbor_uvs[neighbor_index],
                                face->uvs[(corner + (pair_index == 0U ? 2U : 1U)) % 3U]))
                            {
                                result = HENKA_ERROR_INVALID_ARGUMENT;
                                goto dissolve_cleanup;
                            }
                            found = true;
                            break;
                        }
                    }
                    if (!found)
                    {
                        neighbors[neighbor_count] = pair[pair_index];
                        neighbor_uvs[neighbor_count] = face->uvs[
                            (corner + (pair_index == 0U ? 2U : 1U)) % 3U];
                        ++neighbor_count;
                    }
                }
            }
        }
        if (neighbor_count < 3U || adjacency_count != neighbor_count)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto dissolve_cleanup;
        }
        if (neighbor_count > desc.max_face_corners)
        {
            result = HENKA_ERROR_LIMIT;
            goto dissolve_cleanup;
        }
        if (!henka_checked_size_multiply(
                neighbor_count, sizeof(*boundary), &boundary_bytes) ||
            !henka_checked_size_multiply(
                neighbor_count, sizeof(*boundary_uvs), &boundary_uv_bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto dissolve_cleanup;
        }
        boundary = henka_malloc(boundary_bytes);
        boundary_uvs = henka_malloc(boundary_uv_bytes);
        if (boundary == NULL || boundary_uvs == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto dissolve_cleanup;
        }
        for (index = 0U; index < neighbor_count; ++index)
        {
            if (start_index == SIZE_MAX || neighbors[index] < neighbors[start_index]) start_index = index;
        }
        current_index = start_index;
        while (boundary_count < neighbor_count)
        {
            size_t edge_index;
            size_t next_index = SIZE_MAX;
            if (current_index == SIZE_MAX || current_index == previous_index)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto dissolve_cleanup;
            }
            boundary[boundary_count] = neighbors[current_index];
            boundary_uvs[boundary_count] = neighbor_uvs[current_index];
            ++boundary_count;
            for (edge_index = 0U; edge_index < adjacency_count; ++edge_index)
            {
                if (adjacent_first[edge_index] == neighbors[current_index])
                {
                    size_t candidate = 0U;
                    while (candidate < neighbor_count && neighbors[candidate] != adjacent_second[edge_index]) ++candidate;
                    if (candidate < neighbor_count && candidate != previous_index && candidate != start_index)
                    {
                        next_index = candidate;
                        break;
                    }
                }
                else if (adjacent_second[edge_index] == neighbors[current_index])
                {
                    size_t candidate = 0U;
                    while (candidate < neighbor_count && neighbors[candidate] != adjacent_first[edge_index]) ++candidate;
                    if (candidate < neighbor_count && candidate != previous_index && candidate != start_index)
                    {
                        next_index = candidate;
                        break;
                    }
                }
            }
            if (boundary_count == neighbor_count)
            {
                next_index = start_index;
            }
            if (next_index == SIZE_MAX)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto dissolve_cleanup;
            }
            previous_index = current_index;
            current_index = next_index;
        }
        for (index = 0U; index < incident_count; ++index)
        {
            updates[index].face_id = incident[index];
            updates[index].remove = index != 0U;
        }
        updates[0].vertices = boundary;
        updates[0].uvs = boundary_uvs;
        updates[0].corner_count = boundary_count;
        updates[0].material_region = material_region;
        updates[0].smooth = smooth;
        result = henka_authoring_mesh_apply_face_loop_updates_internal(mesh, updates, incident_count);
        if (result == HENKA_SUCCESS) result = henka_authoring_mesh_remove_vertex(mesh, vertex_id);

dissolve_cleanup:
        henka_free(neighbors);
        henka_free(adjacent_first);
        henka_free(adjacent_second);
        henka_free(neighbor_uvs);
        henka_free(updates);
        henka_free(boundary);
        henka_free(boundary_uvs);
    }
cleanup:
    henka_free(dissolved_vertices);
    henka_free(dissolved_uvs);
    henka_free(incident);
    return result;
}

static bool modeling_sorted_unique_vertex_ids(
    const henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* input,
    size_t count,
    henka_authoring_vertex_id** out_sorted)
{
    henka_authoring_vertex_id* sorted;
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh)
        : (henka_authoring_mesh_desc){0};
    size_t index;
    if (out_sorted == NULL || mesh == NULL || input == NULL || count == 0U ||
        count > desc.max_vertices || count > SIZE_MAX / sizeof(*sorted)) return false;
    sorted = henka_malloc(count * sizeof(*sorted));
    if (sorted == NULL) return false;
    memcpy(sorted, input, count * sizeof(*sorted));
    qsort(sorted, count, sizeof(*sorted), modeling_vertex_id_compare);
    for (index = 0U; index < count; ++index)
    {
        if (henka_authoring_mesh_get_vertex(mesh, sorted[index]) == NULL ||
            (index > 0U && sorted[index - 1U] == sorted[index]))
        {
            henka_free(sorted);
            return false;
        }
    }
    *out_sorted = sorted;
    return true;
}

static void modeling_report_count_delta(
    const henka_authoring_mesh_counts* before,
    const henka_authoring_mesh_counts* after,
    henka_authoring_modeling_report* report)
{
    if (report == NULL) return;
    report->changed = true;
    report->created_vertices = after->vertices > before->vertices ? after->vertices - before->vertices : 0U;
    report->removed_vertices = before->vertices > after->vertices ? before->vertices - after->vertices : 0U;
    report->created_edges = after->edges > before->edges ? after->edges - before->edges : 0U;
    report->removed_edges = before->edges > after->edges ? before->edges - after->edges : 0U;
    report->created_faces = after->faces > before->faces ? after->faces - before->faces : 0U;
    report->removed_faces = before->faces > after->faces ? before->faces - after->faces : 0U;
}

henka_result henka_authoring_mesh_smooth_vertices(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    float factor,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_vertex_id* sorted = NULL;
    henka_vec3* targets = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    size_t index;

    modeling_report_reset(out_report);
    if (mesh == NULL || !isfinite(factor) || factor < 0.0f || factor > 1.0f ||
        !modeling_sorted_unique_vertex_ids(mesh, vertex_ids, vertex_count, &sorted))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (factor == 0.0f)
    {
        henka_free(sorted);
        return HENKA_SUCCESS;
    }
    if (vertex_count > SIZE_MAX / sizeof(*targets))
    {
        henka_free(sorted);
        return HENKA_ERROR_LIMIT;
    }
    targets = henka_malloc(vertex_count * sizeof(*targets));
    if (targets == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    /* Calculate every target from the unchanged source mesh. This prevents a
     * multi-vertex selection from depending on iteration order. */
    for (index = 0U; index < vertex_count; ++index)
    {
        const henka_authoring_vertex* source_vertex =
            henka_authoring_mesh_get_vertex(mesh, sorted[index]);
        const size_t edge_count = henka_authoring_mesh_get_vertex_edge_count(
            mesh, sorted[index]);
        double sum_x = 0.0;
        double sum_y = 0.0;
        double sum_z = 0.0;
        size_t edge_index;

        if (source_vertex == NULL || edge_count == 0U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (edge_index = 0U; edge_index < edge_count; ++edge_index)
        {
            henka_authoring_edge_id edge_id;
            const henka_authoring_edge* edge;
            const henka_authoring_vertex* neighbor;
            henka_authoring_vertex_id neighbor_id;
            if (henka_authoring_mesh_get_vertex_edge_at(
                    mesh, sorted[index], edge_index, &edge_id) != HENKA_SUCCESS ||
                (edge = henka_authoring_mesh_get_edge(mesh, edge_id)) == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            neighbor_id = edge->vertices[0] == sorted[index]
                ? edge->vertices[1] : edge->vertices[0];
            neighbor = henka_authoring_mesh_get_vertex(mesh, neighbor_id);
            if (neighbor == NULL || !modeling_finite_vec3(neighbor->position))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            sum_x += (double)neighbor->position.x;
            sum_y += (double)neighbor->position.y;
            sum_z += (double)neighbor->position.z;
        }
        targets[index].x = source_vertex->position.x * (1.0f - factor) +
            (float)(sum_x / (double)edge_count) * factor;
        targets[index].y = source_vertex->position.y * (1.0f - factor) +
            (float)(sum_y / (double)edge_count) * factor;
        targets[index].z = source_vertex->position.z * (1.0f - factor) +
            (float)(sum_z / (double)edge_count) * factor;
        if (!modeling_finite_vec3(targets[index]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < vertex_count; ++index)
    {
        result = henka_authoring_mesh_set_vertex_position(
            candidate, sorted[index], targets[index]);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS && out_report != NULL)
        {
            out_report->changed = true;
            out_report->primary_vertex_id = sorted[0];
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(targets);
    henka_free(sorted);
    return result;
}

henka_result henka_authoring_mesh_dissolve_vertices(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_vertex_id* sorted = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result result;
    size_t index;
    modeling_report_reset(out_report);
    if (mesh == NULL || !modeling_sorted_unique_vertex_ids(mesh, vertex_ids, vertex_count, &sorted))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < vertex_count; ++index)
    {
        result = modeling_dissolve_one_vertex(candidate, sorted[index]);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) || henka_authoring_mesh_get_counts(candidate).faces == 0U ||
            !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS) modeling_report_count_delta(&before, &after, out_report);
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(sorted);
    return result;
}

henka_result henka_authoring_mesh_delete_vertices(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_vertex_id* sorted = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    henka_authoring_vertex_id* affected_vertices = NULL;
    size_t affected_count = 0U;
    henka_result result;
    size_t face_slot;
    size_t index;
    modeling_report_reset(out_report);
    if (mesh == NULL || !modeling_sorted_unique_vertex_ids(mesh, vertex_ids, vertex_count, &sorted))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    affected_vertices = henka_malloc(desc.max_vertices * sizeof(*affected_vertices));
    if (result == HENKA_SUCCESS && affected_vertices == NULL) result = HENKA_ERROR_OUT_OF_MEMORY;
    for (face_slot = 0U; result == HENKA_SUCCESS && face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face = henka_authoring_mesh_get_face_id_at(candidate, face_slot, &face_id) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_face(candidate, face_id)
            : NULL;
        bool affected = false;
        if (face == NULL) continue;
        for (index = 0U; index < vertex_count; ++index)
        {
            if (modeling_face_contains_vertex(face, sorted[index], NULL))
            {
                affected = true;
                break;
            }
        }
        if (!affected) continue;
        for (index = 0U; index < face->corner_count; ++index)
        {
            size_t prior;
            bool duplicate = false;
            for (prior = 0U; prior < affected_count; ++prior)
            {
                if (affected_vertices[prior] == face->vertices[index]) duplicate = true;
            }
            if (!duplicate) affected_vertices[affected_count++] = face->vertices[index];
        }
        result = henka_authoring_mesh_remove_face(candidate, face->id);
    }
    for (index = 0U; result == HENKA_SUCCESS && index < vertex_count; ++index)
    {
        result = henka_authoring_mesh_remove_vertex(candidate, sorted[index]);
    }
    for (index = 0U; result == HENKA_SUCCESS && index < affected_count; ++index)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(candidate, affected_vertices[index]);
        if (vertex != NULL) (void)henka_authoring_mesh_remove_vertex(candidate, vertex->id);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) || henka_authoring_mesh_get_counts(candidate).faces == 0U ||
            !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS) modeling_report_count_delta(&before, &after, out_report);
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(affected_vertices);
    henka_free(sorted);
    return result;
}

henka_result henka_authoring_mesh_rip_vertex_face(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id vertex_id,
    henka_authoring_face_id face_id,
    henka_authoring_vertex_id* out_new_vertex_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh) : (henka_authoring_mesh_desc){0};
    const henka_authoring_vertex* source_vertex;
    const henka_authoring_face* source_face;
    henka_authoring_face_loop_update update = {0};
    henka_authoring_vertex_id* vertices = NULL;
    henka_vec2* uvs = NULL;
    size_t vertices_bytes;
    size_t uvs_bytes;
    henka_authoring_edge_id preserved_edges[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    bool preserved_hard[2] = {false, false};
    bool preserved_seam[2] = {false, false};
    size_t source_corner = SIZE_MAX;
    size_t corner;
    size_t incident_count = 0U;
    size_t face_slot;
    henka_result result;

    if (out_new_vertex_id != NULL) *out_new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_vertex_id == NULL ||
        vertex_id == HENKA_AUTHORING_INVALID_ID || face_id == HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_vertex = henka_authoring_mesh_get_vertex(mesh, vertex_id);
    source_face = henka_authoring_mesh_get_face(mesh, face_id);
    if (source_vertex == NULL || source_face == NULL || source_face->corner_count < 3U ||
        source_face->corner_count > desc.max_face_corners ||
        !modeling_face_contains_vertex(source_face, vertex_id, &source_corner))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id incident_id;
        const henka_authoring_face* incident =
            henka_authoring_mesh_get_face_id_at(mesh, face_slot, &incident_id) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_face(mesh, incident_id)
            : NULL;
        if (modeling_face_contains_vertex(incident, vertex_id, NULL)) ++incident_count;
    }
    if (incident_count < 2U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(
            source_face->corner_count, sizeof(*vertices), &vertices_bytes) ||
        !henka_checked_size_multiply(
            source_face->corner_count, sizeof(*uvs), &uvs_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    vertices = henka_malloc(vertices_bytes);
    uvs = henka_malloc(uvs_bytes);
    if (vertices == NULL || uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (corner = 0U; corner < source_face->corner_count; ++corner)
    {
        vertices[corner] = source_face->vertices[corner];
        uvs[corner] = source_face->uvs[corner];
    }
    preserved_edges[0] = source_face->edges[source_corner];
    preserved_edges[1] = source_face->edges[
        (source_corner + source_face->corner_count - 1U) % source_face->corner_count];
    for (corner = 0U; corner < 2U; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, preserved_edges[corner]);
        if (edge == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        preserved_hard[corner] = edge->hard;
        preserved_seam[corner] = edge->seam;
    }

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_vertex(
            candidate, source_vertex->position, source_vertex->uv,
            source_vertex->material_region, out_new_vertex_id);
    }
    if (result == HENKA_SUCCESS)
    {
        vertices[source_corner] = *out_new_vertex_id;
        update.face_id = face_id;
        update.vertices = vertices;
        update.uvs = uvs;
        update.corner_count = source_face->corner_count;
        update.material_region = source_face->material_region;
        update.smooth = source_face->smooth;
        result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, &update, 1U);
    }
    if (result == HENKA_SUCCESS)
    {
        const henka_authoring_face* updated_face = henka_authoring_mesh_get_face(candidate, face_id);
        size_t updated_corner = SIZE_MAX;
        if (updated_face == NULL || !modeling_face_contains_vertex(
                updated_face, *out_new_vertex_id, &updated_corner))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        else
        {
            const henka_authoring_edge_id updated_edges[2] = {
                updated_face->edges[updated_corner],
                updated_face->edges[(updated_corner + updated_face->corner_count - 1U) %
                    updated_face->corner_count]};
            for (corner = 0U; corner < 2U && result == HENKA_SUCCESS; ++corner)
            {
                result = henka_authoring_mesh_set_edge_hard(
                    candidate, updated_edges[corner], preserved_hard[corner]);
                if (result == HENKA_SUCCESS)
                {
                    result = henka_authoring_mesh_set_edge_seam(
                        candidate, updated_edges[corner], preserved_seam[corner]);
                }
            }
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) || !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS && out_report != NULL)
        {
            modeling_report_count_delta(&before, &after, out_report);
            out_report->primary_vertex_id = *out_new_vertex_id;
        }
    }
cleanup:
    if (result != HENKA_SUCCESS) *out_new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_destroy(candidate);
    henka_free(vertices);
    henka_free(uvs);
    return result;
}

henka_result henka_authoring_mesh_rip_vertex_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    const henka_authoring_face_id* face_ids,
    size_t pair_count,
    henka_authoring_vertex_id* out_new_vertex_ids,
    size_t out_vertex_capacity,
    size_t* out_vertex_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report pair_report = {0};
    size_t index;
    henka_result result;

    if (out_vertex_count != NULL) *out_vertex_count = 0U;
    modeling_report_reset(out_report);
    if (mesh == NULL || vertex_ids == NULL || face_ids == NULL ||
        out_new_vertex_ids == NULL || out_vertex_count == NULL || pair_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (out_vertex_capacity < pair_count)
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < out_vertex_capacity; ++index)
    {
        out_new_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
    }
    for (index = 0U; index < pair_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, face_ids[index]);
        size_t corner;
        size_t previous;

        if (vertex_ids[index] == HENKA_AUTHORING_INVALID_ID ||
            face_ids[index] == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_get_vertex(mesh, vertex_ids[index]) == NULL ||
            face == NULL || face->corner_count < 3U ||
            !modeling_face_contains_vertex(face, vertex_ids[index], NULL))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (previous = 0U; previous < index; ++previous)
        {
            const henka_authoring_face* previous_face =
                henka_authoring_mesh_get_face(mesh, face_ids[previous]);
            if (vertex_ids[previous] == vertex_ids[index] ||
                face_ids[previous] == face_ids[index] || previous_face == NULL)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                size_t previous_corner;
                for (previous_corner = 0U;
                     previous_corner < previous_face->corner_count;
                     ++previous_corner)
                {
                    if (face->vertices[corner] == previous_face->vertices[previous_corner])
                    {
                        return HENKA_ERROR_INVALID_ARGUMENT;
                    }
                }
            }
        }
    }

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < pair_count; ++index)
    {
        result = henka_authoring_mesh_rip_vertex_face(
            candidate,
            vertex_ids[index],
            face_ids[index],
            &out_new_vertex_ids[index],
            &pair_report);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            *out_vertex_count = pair_count;
            if (out_report != NULL)
            {
                modeling_report_count_delta(&before, &after, out_report);
                out_report->primary_vertex_id = out_new_vertex_ids[0U];
            }
        }
    }
    if (result != HENKA_SUCCESS)
    {
        for (index = 0U; index < out_vertex_capacity; ++index)
        {
            out_new_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_connect_vertices(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first_vertex_id,
    henka_authoring_vertex_id second_vertex_id,
    henka_authoring_face_id* out_new_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh) : (henka_authoring_mesh_desc){0};
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_loop_update update = {0};
    henka_authoring_vertex_id* first_path = NULL;
    henka_authoring_vertex_id* second_path = NULL;
    henka_vec2* first_uvs = NULL;
    henka_vec2* second_uvs = NULL;
    size_t path_bytes;
    size_t path_uv_bytes;
    size_t first_index = SIZE_MAX;
    size_t second_index = SIZE_MAX;
    size_t corner;
    size_t first_count;
    size_t second_count;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    if (out_new_face_id != NULL) *out_new_face_id = HENKA_AUTHORING_INVALID_ID;
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_face_id == NULL || first_vertex_id == second_vertex_id ||
        henka_authoring_mesh_get_vertex(mesh, first_vertex_id) == NULL ||
        henka_authoring_mesh_get_vertex(mesh, second_vertex_id) == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    {
        size_t face_slot;
        for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
        {
            henka_authoring_face_id face_id;
            const henka_authoring_face* face = henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) == HENKA_SUCCESS
                ? henka_authoring_mesh_get_face(mesh, face_id)
                : NULL;
            if (face != NULL && modeling_face_contains_vertex(face, first_vertex_id, &corner) &&
                modeling_face_contains_vertex(face, second_vertex_id, NULL))
            {
                bool second_found = false;
                for (second_index = 0U; second_index < face->corner_count; ++second_index)
                {
                    if (face->vertices[second_index] == second_vertex_id) { second_found = true; break; }
                }
                if (!second_found) continue;
                first_index = corner;
                if ((first_index + 1U) % face->corner_count == second_index ||
                    (second_index + 1U) % face->corner_count == first_index)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                if (face->corner_count > desc.max_face_corners)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                if (!henka_checked_size_multiply(
                        face->corner_count, sizeof(*first_path), &path_bytes) ||
                    !henka_checked_size_multiply(
                        face->corner_count, sizeof(*first_uvs), &path_uv_bytes))
                {
                    return HENKA_ERROR_LIMIT;
                }
                first_path = henka_malloc(path_bytes);
                second_path = henka_malloc(path_bytes);
                first_uvs = henka_malloc(path_uv_bytes);
                second_uvs = henka_malloc(path_uv_bytes);
                if (first_path == NULL || second_path == NULL ||
                    first_uvs == NULL || second_uvs == NULL)
                {
                    henka_free(first_path);
                    henka_free(second_path);
                    henka_free(first_uvs);
                    henka_free(second_uvs);
                    return HENKA_ERROR_OUT_OF_MEMORY;
                }
                first_count = 0U;
                corner = first_index;
                while (true)
                {
                    first_path[first_count] = face->vertices[corner];
                    first_uvs[first_count++] = face->uvs[corner];
                    if (corner == second_index) break;
                    corner = (corner + 1U) % face->corner_count;
                }
                second_count = 0U;
                corner = second_index;
                while (true)
                {
                    second_path[second_count] = face->vertices[corner];
                    second_uvs[second_count++] = face->uvs[corner];
                    if (corner == first_index) break;
                    corner = (corner + 1U) % face->corner_count;
                }
                if (first_count < 3U || second_count < 3U)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto connect_cleanup;
                }
                before = henka_authoring_mesh_get_counts(mesh);
                result = henka_authoring_mesh_clone(mesh, &candidate);
                if (result == HENKA_SUCCESS)
                {
                    result = henka_authoring_mesh_add_face(candidate, second_path, second_count,
                        face->material_region, face->smooth, &new_face_id);
                }
                for (corner = 0U; result == HENKA_SUCCESS && corner < second_count; ++corner)
                {
                    result = henka_authoring_mesh_set_face_corner_uv(
                        candidate, new_face_id, corner, second_uvs[corner]);
                }
                update.face_id = face->id;
                update.vertices = first_path;
                update.uvs = first_uvs;
                update.corner_count = first_count;
                update.material_region = face->material_region;
                update.smooth = face->smooth;
                if (result == HENKA_SUCCESS) result = henka_authoring_mesh_apply_face_loop_updates_internal(
                    candidate, &update, 1U);
                if (result == HENKA_SUCCESS &&
                    (!henka_authoring_mesh_validate(candidate) || !modeling_face_geometry_is_valid(candidate)))
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                }
                if (result == HENKA_SUCCESS)
                {
                    after = henka_authoring_mesh_get_counts(candidate);
                    result = henka_authoring_mesh_copy(mesh, candidate);
                    if (result == HENKA_SUCCESS)
                    {
                        *out_new_face_id = new_face_id;
                        modeling_report_count_delta(&before, &after, out_report);
                        if (out_report != NULL) out_report->primary_face_id = new_face_id;
                    }
                }
connect_cleanup:
                henka_authoring_mesh_destroy(candidate);
                henka_free(first_path);
                henka_free(second_path);
                henka_free(first_uvs);
                henka_free(second_uvs);
                return result;
            }
        }
    }
    return result;
}

henka_result henka_authoring_mesh_loop_cut_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    size_t edge_offset,
    float factor,
    henka_authoring_face_id* out_new_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_face* source_face;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_face_loop_update update = {0};
    henka_authoring_vertex_id source_vertices[4];
    henka_vec2 source_uvs[4];
    henka_authoring_vertex_id cut_vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_vec2 cut_uvs[2];
    henka_vec3 cut_positions[2];
    uint32_t cut_material_regions[2];
    henka_authoring_vertex_id first_face_vertices[4];
    henka_vec2 first_face_uvs[4];
    henka_authoring_vertex_id second_face_vertices[4];
    henka_vec2 second_face_uvs[4];
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    size_t corner;
    size_t pair;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_new_face_id != NULL) *out_new_face_id = HENKA_AUTHORING_INVALID_ID;
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_face_id == NULL || edge_offset > 1U ||
        !isfinite(factor) || factor <= 0.0f || factor >= 1.0f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_face = henka_authoring_mesh_get_face(mesh, face_id);
    if (source_face == NULL || source_face->corner_count != 4U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (corner = 0U; corner < 4U; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, source_face->edges[corner]);
        if (edge == NULL || edge->face_count != 1U || edge->faces[0] != face_id)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        source_vertices[corner] = source_face->vertices[corner];
        source_uvs[corner] = source_face->uvs[corner];
    }
    for (pair = 0U; pair < 2U; ++pair)
    {
        const size_t first_corner = (edge_offset + pair * 2U) % 4U;
        const size_t second_corner = (first_corner + 1U) % 4U;
        const henka_authoring_vertex* first_vertex = henka_authoring_mesh_get_vertex(
            mesh, source_vertices[first_corner]);
        const henka_authoring_vertex* second_vertex = henka_authoring_mesh_get_vertex(
            mesh, source_vertices[second_corner]);
        const henka_vec3 delta = first_vertex != NULL && second_vertex != NULL
            ? henka_vec3_subtract(second_vertex->position, first_vertex->position)
            : (henka_vec3){0.0f, 0.0f, 0.0f};
        const float length = henka_vec3_length(delta);
        if (first_vertex == NULL || second_vertex == NULL ||
            !isfinite(length) || length <= 1.0e-7f)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        cut_positions[pair] = henka_vec3_add(
            first_vertex->position, henka_vec3_scale(delta, factor));
        cut_uvs[pair] = (henka_vec2){
            first_vertex->uv.x + (second_vertex->uv.x - first_vertex->uv.x) * factor,
            first_vertex->uv.y + (second_vertex->uv.y - first_vertex->uv.y) * factor};
        cut_material_regions[pair] = first_vertex->material_region;
        if (!isfinite(cut_positions[pair].x) || !isfinite(cut_positions[pair].y) ||
            !isfinite(cut_positions[pair].z) || !isfinite(cut_uvs[pair].x) ||
            !isfinite(cut_uvs[pair].y))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
        if (desc.max_vertices < before.vertices || desc.max_faces < before.faces ||
            desc.max_vertices - before.vertices < 2U || desc.max_faces == before.faces)
        {
            return HENKA_ERROR_LIMIT;
        }
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (pair = 0U; pair < 2U; ++pair)
    {
        result = henka_authoring_mesh_add_vertex(
            candidate, cut_positions[pair], cut_uvs[pair],
            cut_material_regions[pair], &cut_vertices[pair]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    {
        const size_t first_corner = edge_offset;
        const size_t second_corner = (edge_offset + 1U) % 4U;
        const size_t third_corner = (edge_offset + 2U) % 4U;
        const size_t fourth_corner = (edge_offset + 3U) % 4U;
        first_face_vertices[0] = source_vertices[first_corner];
        first_face_vertices[1] = cut_vertices[0];
        first_face_vertices[2] = cut_vertices[1];
        first_face_vertices[3] = source_vertices[fourth_corner];
        first_face_uvs[0] = source_uvs[first_corner];
        first_face_uvs[1] = cut_uvs[0];
        first_face_uvs[2] = cut_uvs[1];
        first_face_uvs[3] = source_uvs[fourth_corner];
        second_face_vertices[0] = cut_vertices[0];
        second_face_vertices[1] = source_vertices[second_corner];
        second_face_vertices[2] = source_vertices[third_corner];
        second_face_vertices[3] = cut_vertices[1];
        second_face_uvs[0] = cut_uvs[0];
        second_face_uvs[1] = source_uvs[second_corner];
        second_face_uvs[2] = source_uvs[third_corner];
        second_face_uvs[3] = cut_uvs[1];
    }
    update.face_id = source_face->id;
    update.vertices = first_face_vertices;
    update.uvs = first_face_uvs;
    update.corner_count = 4U;
    update.material_region = source_face->material_region;
    update.smooth = source_face->smooth;
    result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, &update, 1U);
    if (result != HENKA_SUCCESS) goto cleanup;
    result = henka_authoring_mesh_add_face(
        candidate, second_face_vertices, 4U,
        source_face->material_region, source_face->smooth, &new_face_id);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (corner = 0U; corner < 4U; ++corner)
    {
        result = henka_authoring_mesh_set_face_corner_uv(
            candidate, new_face_id, corner, second_face_uvs[corner]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_new_face_id = new_face_id;
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL) out_report->primary_face_id = new_face_id;
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_loop_cut_face_multi(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    size_t edge_offset,
    size_t cut_count,
    henka_authoring_face_id* out_last_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_face* source_face;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_vertex_id source_vertices[4];
    henka_vec2 source_uvs[4];
    henka_authoring_vertex_id* cut_vertices = NULL;
    henka_vec2* cut_uvs = NULL;
    size_t strip_count;
    size_t cut_pair_count;
    size_t cut_bytes;
    size_t cut_uv_bytes;
    size_t created_edges;
    size_t index;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_last_face_id != NULL)
    {
        *out_last_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    modeling_report_reset(out_report);
    if (mesh == NULL || out_last_face_id == NULL || edge_offset > 1U || cut_count == 0U ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_add(cut_count, 1U, &strip_count) ||
        !henka_checked_size_multiply(cut_count, 3U, &created_edges) ||
        !henka_checked_size_multiply(cut_count, 2U, &cut_pair_count) ||
        !henka_checked_size_multiply(cut_pair_count, sizeof(*cut_vertices), &cut_bytes) ||
        !henka_checked_size_multiply(cut_pair_count, sizeof(*cut_uvs), &cut_uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    source_face = henka_authoring_mesh_get_face(mesh, face_id);
    if (source_face == NULL || source_face->corner_count != 4U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < 4U; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, source_face->edges[index]);
        if (edge == NULL || edge->face_count != 1U || edge->faces[0] != face_id)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        source_vertices[index] = source_face->vertices[index];
        source_uvs[index] = source_face->uvs[index];
        if (henka_authoring_mesh_get_vertex(mesh, source_vertices[index]) == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
        size_t required_vertices;
        if (!henka_checked_size_multiply(cut_count, 2U, &required_vertices) ||
            desc.max_vertices < before.vertices || desc.max_edges < before.edges ||
            desc.max_faces < before.faces ||
            desc.max_vertices - before.vertices < required_vertices ||
            desc.max_edges - before.edges < created_edges ||
            desc.max_faces - before.faces < cut_count)
        {
            return HENKA_ERROR_LIMIT;
        }
    }
    cut_vertices = (henka_authoring_vertex_id*)henka_malloc(cut_bytes);
    cut_uvs = (henka_vec2*)henka_malloc(cut_uv_bytes);
    if (cut_vertices == NULL || cut_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < cut_count; ++index)
    {
        const size_t first_corner = edge_offset;
        const size_t second_corner = (edge_offset + 1U) % 4U;
        const size_t opposite_corner = (edge_offset + 2U) % 4U;
        const size_t fourth_corner = (edge_offset + 3U) % 4U;
        const henka_authoring_vertex* first_vertex = henka_authoring_mesh_get_vertex(
            mesh, source_vertices[first_corner]);
        const henka_authoring_vertex* second_vertex = henka_authoring_mesh_get_vertex(
            mesh, source_vertices[second_corner]);
        const henka_authoring_vertex* opposite_vertex = henka_authoring_mesh_get_vertex(
            mesh, source_vertices[opposite_corner]);
        const henka_authoring_vertex* fourth_vertex = henka_authoring_mesh_get_vertex(
            mesh, source_vertices[fourth_corner]);
        const float factor = (float)(index + 1U) / (float)strip_count;
        const float opposite_factor = 1.0f - factor;
        const henka_vec3 first_delta = henka_vec3_subtract(
            second_vertex->position, first_vertex->position);
        const henka_vec3 opposite_delta = henka_vec3_subtract(
            fourth_vertex->position, opposite_vertex->position);
        const float first_length = henka_vec3_length(first_delta);
        const float opposite_length = henka_vec3_length(opposite_delta);
        const size_t first_cut = index * 2U;
        const size_t opposite_cut = first_cut + 1U;
        if (!isfinite(factor) || factor <= 0.0f || factor >= 1.0f ||
            !isfinite(opposite_factor) || opposite_factor <= 0.0f ||
            opposite_factor >= 1.0f ||
            !isfinite(first_length) || first_length <= 1.0e-7f ||
            !isfinite(opposite_length) || opposite_length <= 1.0e-7f)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        cut_uvs[first_cut] = (henka_vec2){
            source_uvs[first_corner].x +
                (source_uvs[second_corner].x - source_uvs[first_corner].x) * factor,
            source_uvs[first_corner].y +
                (source_uvs[second_corner].y - source_uvs[first_corner].y) * factor};
        cut_uvs[opposite_cut] = (henka_vec2){
            source_uvs[opposite_corner].x +
                (source_uvs[fourth_corner].x - source_uvs[opposite_corner].x) * opposite_factor,
            source_uvs[opposite_corner].y +
                (source_uvs[fourth_corner].y - source_uvs[opposite_corner].y) * opposite_factor};
        if (!isfinite(cut_uvs[first_cut].x) || !isfinite(cut_uvs[first_cut].y) ||
            !isfinite(cut_uvs[opposite_cut].x) || !isfinite(cut_uvs[opposite_cut].y))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        result = henka_authoring_mesh_add_vertex(
            candidate,
            henka_vec3_add(first_vertex->position, henka_vec3_scale(first_delta, factor)),
            cut_uvs[first_cut], first_vertex->material_region, &cut_vertices[first_cut]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        result = henka_authoring_mesh_add_vertex(
            candidate,
            henka_vec3_add(
                opposite_vertex->position,
                henka_vec3_scale(opposite_delta, opposite_factor)),
            cut_uvs[opposite_cut], opposite_vertex->material_region,
            &cut_vertices[opposite_cut]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    {
        henka_authoring_face_loop_update update = {0};
        henka_authoring_vertex_id vertices[4];
        henka_vec2 uvs[4];
        const size_t first_corner = edge_offset;
        const size_t second_corner = (edge_offset + 1U) % 4U;
        const size_t opposite_corner = (edge_offset + 2U) % 4U;
        const size_t fourth_corner = (edge_offset + 3U) % 4U;
        vertices[0] = source_vertices[first_corner];
        vertices[1] = cut_vertices[0];
        vertices[2] = cut_vertices[1];
        vertices[3] = source_vertices[fourth_corner];
        uvs[0] = source_uvs[first_corner];
        uvs[1] = cut_uvs[0];
        uvs[2] = cut_uvs[1];
        uvs[3] = source_uvs[fourth_corner];
        update.face_id = source_face->id;
        update.vertices = vertices;
        update.uvs = uvs;
        update.corner_count = 4U;
        update.material_region = source_face->material_region;
        update.smooth = source_face->smooth;
        result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, &update, 1U);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 1U; index <= cut_count; ++index)
        {
            henka_authoring_vertex_id new_face_vertices[4];
            henka_vec2 new_face_uvs[4];
            size_t new_face_corner = 0U;
            if (index == cut_count)
            {
                new_face_vertices[0] = cut_vertices[(index - 1U) * 2U];
                new_face_vertices[1] = source_vertices[second_corner];
                new_face_vertices[2] = source_vertices[opposite_corner];
                new_face_vertices[3] = cut_vertices[(index - 1U) * 2U + 1U];
                new_face_uvs[0] = cut_uvs[(index - 1U) * 2U];
                new_face_uvs[1] = source_uvs[second_corner];
                new_face_uvs[2] = source_uvs[opposite_corner];
                new_face_uvs[3] = cut_uvs[(index - 1U) * 2U + 1U];
            }
            else
            {
                new_face_vertices[0] = cut_vertices[(index - 1U) * 2U];
                new_face_vertices[1] = cut_vertices[index * 2U];
                new_face_vertices[2] = cut_vertices[index * 2U + 1U];
                new_face_vertices[3] = cut_vertices[(index - 1U) * 2U + 1U];
                new_face_uvs[0] = cut_uvs[(index - 1U) * 2U];
                new_face_uvs[1] = cut_uvs[index * 2U];
                new_face_uvs[2] = cut_uvs[index * 2U + 1U];
                new_face_uvs[3] = cut_uvs[(index - 1U) * 2U + 1U];
            }
            result = henka_authoring_mesh_add_face(
                candidate, new_face_vertices, 4U,
                source_face->material_region, source_face->smooth, &last_face_id);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            for (new_face_corner = 0U; new_face_corner < 4U; ++new_face_corner)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, last_face_id, new_face_corner, new_face_uvs[new_face_corner]);
                if (result != HENKA_SUCCESS)
                {
                    goto cleanup;
                }
            }
        }
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_last_face_id = last_face_id;
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_face_id = last_face_id;
        }
    }

cleanup:
    henka_free(cut_vertices);
    henka_free(cut_uvs);
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_loop_cut_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    size_t edge_offset,
    float factor,
    henka_authoring_face_id* out_new_face_ids,
    size_t out_face_capacity,
    size_t* out_face_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    size_t required_vertices;
    size_t required_edges;
    size_t required_faces;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_face_count != NULL) *out_face_count = 0U;
    modeling_report_reset(out_report);
    if (mesh == NULL || face_ids == NULL || face_count == 0U ||
        edge_offset > 1U || !isfinite(factor) || factor <= 0.0f || factor >= 1.0f ||
        out_new_face_ids == NULL || out_face_capacity < face_count ||
        out_face_count == NULL || !henka_authoring_mesh_validate(mesh))
    {
        return result;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (face_count > desc.max_faces ||
        !henka_checked_size_multiply(face_count, 2U, &required_vertices) ||
        !henka_checked_size_multiply(face_count, 3U, &required_edges) ||
        !henka_checked_size_multiply(face_count, 1U, &required_faces))
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < face_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_ids[index]);
        size_t corner;
        if (face == NULL || face->corner_count != 4U)
        {
            return result;
        }
        out_new_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        for (corner = 0U; corner < 4U; ++corner)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                mesh, face->edges[corner]);
            if (edge == NULL || edge->face_count != 1U || edge->faces[0] != face_ids[index] ||
                henka_authoring_mesh_get_vertex(mesh, face->vertices[corner]) == NULL)
            {
                return result;
            }
        }
        for (corner = 0U; corner < index; ++corner)
        {
            const henka_authoring_face* prior = henka_authoring_mesh_get_face(mesh, face_ids[corner]);
            size_t face_corner;
            size_t prior_corner;
            if (face_ids[corner] == face_ids[index]) return result;
            for (face_corner = 0U; face_corner < 4U; ++face_corner)
            {
                for (prior_corner = 0U; prior_corner < 4U; ++prior_corner)
                {
                    if (face->vertices[face_corner] == prior->vertices[prior_corner])
                    {
                        return result;
                    }
                }
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices < before.vertices || desc.max_edges < before.edges ||
        desc.max_faces < before.faces || desc.max_vertices - before.vertices < required_vertices ||
        desc.max_edges - before.edges < required_edges ||
        desc.max_faces - before.faces < required_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (index = 0U; index < face_count; ++index)
    {
        result = henka_authoring_mesh_loop_cut_face(
            candidate, face_ids[index], edge_offset, factor, &out_new_face_ids[index], NULL);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_face_count = face_count;
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL) out_report->primary_face_id = out_new_face_ids[0];
    }

cleanup:
    if (result != HENKA_SUCCESS)
    {
        for (index = 0U; index < face_count; ++index)
            out_new_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        *out_face_count = 0U;
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_loop_cut_quad_strip(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id start_edge_id,
    float factor,
    henka_authoring_face_id* out_new_face_id,
    henka_authoring_edge_id* out_primary_cut_edge_id,
    bool* out_closed,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_quad_strip_step* steps = NULL;
    henka_authoring_face_loop_update* updates = NULL;
    henka_authoring_face_id* new_face_ids = NULL;
    henka_authoring_vertex_id* cut_vertices = NULL;
    henka_authoring_vertex_id* first_face_vertices = NULL;
    henka_authoring_vertex_id* second_face_vertices = NULL;
    henka_vec2* cut_uvs = NULL;
    henka_vec2* first_face_uvs = NULL;
    henka_vec2* second_face_uvs = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_edge* start_edge;
    size_t step_count = 0U;
    size_t cut_count;
    size_t index;
    size_t bytes;
    size_t face_corner_count;
    bool closed = false;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_new_face_id != NULL) *out_new_face_id = HENKA_AUTHORING_INVALID_ID;
    if (out_primary_cut_edge_id != NULL)
    {
        *out_primary_cut_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_closed != NULL) *out_closed = false;
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_face_id == NULL || out_primary_cut_edge_id == NULL ||
        out_closed == NULL || !isfinite(factor) || factor <= 0.0f || factor >= 1.0f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    start_edge = henka_authoring_mesh_get_edge(mesh, start_edge_id);
    if (start_edge == NULL || start_edge->face_count == 0U ||
        start_edge->face_count > 2U || start_edge->hard)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_topology_walk_quad_strip(
        mesh, start_edge_id, NULL, 0U, &step_count, &closed);
    if (result != HENKA_SUCCESS || step_count == 0U ||
        (!closed && start_edge->face_count != 1U))
    {
        return result == HENKA_SUCCESS ? HENKA_ERROR_INVALID_ARGUMENT : result;
    }
    if (closed)
    {
        cut_count = step_count;
    }
    else if (!henka_checked_size_add(step_count, 1U, &cut_count))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(
            step_count, sizeof(*steps), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    steps = (henka_authoring_quad_strip_step*)henka_malloc(bytes);
    if (steps == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    result = henka_authoring_topology_walk_quad_strip(
        mesh, start_edge_id, steps, step_count, &step_count, &closed);
    if (result != HENKA_SUCCESS)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
        if (desc.max_vertices < before.vertices || desc.max_faces < before.faces ||
            desc.max_vertices - before.vertices < cut_count ||
            desc.max_faces - before.faces < step_count)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
    }
    if (!henka_checked_size_multiply(cut_count, sizeof(*cut_vertices), &bytes)) goto limit_cleanup;
    cut_vertices = (henka_authoring_vertex_id*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(cut_count, sizeof(*cut_uvs), &bytes)) goto limit_cleanup;
    cut_uvs = (henka_vec2*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(step_count, sizeof(*updates), &bytes)) goto limit_cleanup;
    updates = (henka_authoring_face_loop_update*)henka_calloc(1U, bytes);
    if (!henka_checked_size_multiply(step_count, sizeof(*new_face_ids), &bytes)) goto limit_cleanup;
    new_face_ids = (henka_authoring_face_id*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(step_count, 4U, &face_corner_count) ||
        !henka_checked_size_multiply(face_corner_count, sizeof(*first_face_vertices), &bytes)) goto limit_cleanup;
    first_face_vertices = (henka_authoring_vertex_id*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(face_corner_count, sizeof(*second_face_vertices), &bytes)) goto limit_cleanup;
    second_face_vertices = (henka_authoring_vertex_id*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(face_corner_count, sizeof(*first_face_uvs), &bytes)) goto limit_cleanup;
    first_face_uvs = (henka_vec2*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(face_corner_count, sizeof(*second_face_uvs), &bytes)) goto limit_cleanup;
    second_face_uvs = (henka_vec2*)henka_malloc(bytes);
    if (cut_vertices == NULL || cut_uvs == NULL || updates == NULL || new_face_ids == NULL ||
        first_face_vertices == NULL || second_face_vertices == NULL ||
        first_face_uvs == NULL || second_face_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < cut_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, index == 0U ? steps[0].face_id : steps[index - 1U].face_id);
        const henka_authoring_edge_id edge_id = index == 0U
            ? steps[0].entry_edge_id : steps[index - 1U].exit_edge_id;
        size_t corner;
        const henka_authoring_vertex* first_vertex;
        const henka_authoring_vertex* second_vertex;
        henka_vec3 delta;
        float length;
        if (face == NULL || !modeling_face_contains_edge(face, edge_id, &corner))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        first_vertex = henka_authoring_mesh_get_vertex(mesh, face->vertices[corner]);
        second_vertex = henka_authoring_mesh_get_vertex(mesh, face->vertices[(corner + 1U) % 4U]);
        if (first_vertex == NULL || second_vertex == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        delta = henka_vec3_subtract(second_vertex->position, first_vertex->position);
        length = henka_vec3_length(delta);
        if (!isfinite(length) || length <= 1.0e-7f)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        cut_uvs[index] = (henka_vec2){
            face->uvs[corner].x +
                (face->uvs[(corner + 1U) % 4U].x - face->uvs[corner].x) * factor,
            face->uvs[corner].y +
                (face->uvs[(corner + 1U) % 4U].y - face->uvs[corner].y) * factor};
        if (!isfinite(cut_uvs[index].x) || !isfinite(cut_uvs[index].y))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (index = 0U; index < cut_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, index == 0U ? steps[0].face_id : steps[index - 1U].face_id);
        const henka_authoring_edge_id edge_id = index == 0U
            ? steps[0].entry_edge_id : steps[index - 1U].exit_edge_id;
        size_t corner;
        const henka_authoring_vertex* first_vertex;
        const henka_authoring_vertex* second_vertex;
        henka_vec3 position;
        if (!modeling_face_contains_edge(face, edge_id, &corner))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        first_vertex = henka_authoring_mesh_get_vertex(mesh, face->vertices[corner]);
        second_vertex = henka_authoring_mesh_get_vertex(mesh, face->vertices[(corner + 1U) % 4U]);
        position = henka_vec3_add(
            first_vertex->position,
            henka_vec3_scale(
                henka_vec3_subtract(second_vertex->position, first_vertex->position), factor));
        result = henka_authoring_mesh_add_vertex(
            candidate, position, cut_uvs[index], first_vertex->material_region,
            &cut_vertices[index]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    for (index = 0U; index < step_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, steps[index].face_id);
        size_t corner;
        size_t next;
        size_t prior;
        henka_authoring_vertex_id* first = &first_face_vertices[index * 4U];
        henka_authoring_vertex_id* second = &second_face_vertices[index * 4U];
        henka_vec2* first_uv = &first_face_uvs[index * 4U];
        henka_vec2* second_uv = &second_face_uvs[index * 4U];
        if (face == NULL || !modeling_face_contains_edge(face, steps[index].entry_edge_id, &corner))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        next = (corner + 1U) % 4U;
        prior = (corner + 3U) % 4U;
        first[0] = face->vertices[corner];
        first[1] = cut_vertices[index];
        first[2] = cut_vertices[(index + 1U) % cut_count];
        first[3] = face->vertices[prior];
        first_uv[0] = face->uvs[corner];
        first_uv[1] = cut_uvs[index];
        first_uv[2] = cut_uvs[(index + 1U) % cut_count];
        first_uv[3] = face->uvs[prior];
        second[0] = cut_vertices[index];
        second[1] = face->vertices[next];
        second[2] = face->vertices[(corner + 2U) % 4U];
        second[3] = cut_vertices[(index + 1U) % cut_count];
        second_uv[0] = cut_uvs[index];
        second_uv[1] = face->uvs[next];
        second_uv[2] = face->uvs[(corner + 2U) % 4U];
        second_uv[3] = cut_uvs[(index + 1U) % cut_count];
        updates[index].face_id = face->id;
        updates[index].vertices = first;
        updates[index].uvs = first_uv;
        updates[index].corner_count = 4U;
        updates[index].material_region = face->material_region;
        updates[index].smooth = face->smooth;
    }
    result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, updates, step_count);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (index = 0U; index < step_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, steps[index].face_id);
        result = henka_authoring_mesh_add_face(
            candidate, &second_face_vertices[index * 4U], 4U,
            face->material_region, face->smooth, &new_face_ids[index]);
        if (result != HENKA_SUCCESS) goto cleanup;
        for (size_t corner = 0U; corner < 4U; ++corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, new_face_ids[index], corner,
                second_face_uvs[index * 4U + corner]);
            if (result != HENKA_SUCCESS) goto cleanup;
        }
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_new_face_id = new_face_ids[step_count - 1U];
        *out_primary_cut_edge_id = modeling_find_edge_between_vertices(
            mesh, cut_vertices[0], cut_vertices[1]);
        *out_closed = closed;
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_face_id = *out_new_face_id;
            out_report->primary_edge_id = *out_primary_cut_edge_id;
        }
    }
    goto cleanup;

limit_cleanup:
    result = HENKA_ERROR_LIMIT;
cleanup:
    henka_free(second_face_uvs);
    henka_free(first_face_uvs);
    henka_free(second_face_vertices);
    henka_free(first_face_vertices);
    henka_free(new_face_ids);
    henka_free(cut_uvs);
    henka_free(cut_vertices);
    henka_free(updates);
    henka_free(steps);
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_loop_cut_quad_strip_multi(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id start_edge_id,
    size_t cut_count,
    henka_authoring_face_id* out_last_face_id,
    henka_authoring_edge_id* out_primary_cut_edge_id,
    bool* out_closed,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_quad_strip_step* steps = NULL;
    henka_authoring_face_loop_update* updates = NULL;
    henka_authoring_vertex_id* cut_vertices = NULL;
    henka_vec2* cut_uvs = NULL;
    henka_authoring_face_id* new_face_ids = NULL;
    henka_authoring_vertex_id* face_vertices = NULL;
    henka_vec2* face_uvs = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_edge* start_edge;
    size_t step_count = 0U;
    size_t path_vertex_count;
    size_t strip_count;
    size_t total_cut_vertices;
    size_t new_face_count;
    size_t face_quad_count;
    size_t index;
    size_t cut_index;
    size_t bytes;
    bool closed = false;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_last_face_id != NULL) *out_last_face_id = HENKA_AUTHORING_INVALID_ID;
    if (out_primary_cut_edge_id != NULL)
    {
        *out_primary_cut_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_closed != NULL) *out_closed = false;
    modeling_report_reset(out_report);
    if (mesh == NULL || out_last_face_id == NULL || out_primary_cut_edge_id == NULL ||
        out_closed == NULL || cut_count == 0U || !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    start_edge = henka_authoring_mesh_get_edge(mesh, start_edge_id);
    if (start_edge == NULL || start_edge->face_count == 0U ||
        start_edge->face_count > 2U || start_edge->hard)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_topology_walk_quad_strip(
        mesh, start_edge_id, NULL, 0U, &step_count, &closed);
    if (result != HENKA_SUCCESS || step_count == 0U ||
        (!closed && start_edge->face_count != 1U))
    {
        return result == HENKA_SUCCESS ? HENKA_ERROR_INVALID_ARGUMENT : result;
    }
    path_vertex_count = closed ? step_count : step_count + 1U;
    if (path_vertex_count < 2U ||
        !henka_checked_size_add(cut_count, 1U, &strip_count) ||
        !henka_checked_size_multiply(cut_count, path_vertex_count, &total_cut_vertices) ||
        !henka_checked_size_multiply(cut_count, step_count, &new_face_count) ||
        !henka_checked_size_multiply(step_count, strip_count, &face_quad_count))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(step_count, sizeof(*steps), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    steps = (henka_authoring_quad_strip_step*)henka_malloc(bytes);
    if (steps == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    result = henka_authoring_topology_walk_quad_strip(
        mesh, start_edge_id, steps, step_count, &step_count, &closed);
    if (result != HENKA_SUCCESS)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
        if (desc.max_vertices < before.vertices || desc.max_faces < before.faces ||
            desc.max_vertices - before.vertices < total_cut_vertices ||
            desc.max_faces - before.faces < new_face_count)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
    }
    if (!henka_checked_size_multiply(total_cut_vertices, sizeof(*cut_vertices), &bytes)) goto limit_cleanup;
    cut_vertices = (henka_authoring_vertex_id*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(total_cut_vertices, sizeof(*cut_uvs), &bytes)) goto limit_cleanup;
    cut_uvs = (henka_vec2*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(step_count, sizeof(*updates), &bytes)) goto limit_cleanup;
    updates = (henka_authoring_face_loop_update*)henka_calloc(1U, bytes);
    if (!henka_checked_size_multiply(new_face_count, sizeof(*new_face_ids), &bytes)) goto limit_cleanup;
    new_face_ids = (henka_authoring_face_id*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(face_quad_count, 4U, &bytes) ||
        !henka_checked_size_multiply(bytes, sizeof(*face_vertices), &bytes)) goto limit_cleanup;
    face_vertices = (henka_authoring_vertex_id*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(face_quad_count, 4U, &bytes) ||
        !henka_checked_size_multiply(bytes, sizeof(*face_uvs), &bytes)) goto limit_cleanup;
    face_uvs = (henka_vec2*)henka_malloc(bytes);
    if (cut_vertices == NULL || cut_uvs == NULL || updates == NULL ||
        new_face_ids == NULL || face_vertices == NULL || face_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (cut_index = 0U; cut_index < cut_count; ++cut_index)
    {
        const float factor = (float)(cut_index + 1U) / (float)strip_count;
        for (index = 0U; index < path_vertex_count; ++index)
        {
            const size_t source_step = index == 0U ? 0U : index - 1U;
            const henka_authoring_face_id path_face_id = steps[source_step].face_id;
            const henka_authoring_edge_id path_edge_id = index == 0U
                ? steps[0].entry_edge_id : steps[source_step].exit_edge_id;
            const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, path_face_id);
            const henka_authoring_edge* path_edge = henka_authoring_mesh_get_edge(mesh, path_edge_id);
            const henka_authoring_vertex* first_vertex;
            const henka_authoring_vertex* second_vertex;
            size_t first_corner;
            size_t second_corner;
            size_t corner;
            henka_vec3 position;
            henka_vec2 uv;
            if (face == NULL || path_edge == NULL || path_edge->face_count == 0U ||
                !modeling_face_contains_edge(face, path_edge_id, &corner))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            first_corner = index == 0U
                ? corner : (corner + 1U) % face->corner_count;
            second_corner = index == 0U ?
                (corner + 1U) % face->corner_count : corner;
            first_vertex = henka_authoring_mesh_get_vertex(mesh, face->vertices[first_corner]);
            second_vertex = henka_authoring_mesh_get_vertex(
                mesh, face->vertices[second_corner]);
            if (first_vertex == NULL || second_vertex == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            position = henka_vec3_add(
                first_vertex->position,
                henka_vec3_scale(
                    henka_vec3_subtract(second_vertex->position, first_vertex->position), factor));
            uv = (henka_vec2){
                face->uvs[first_corner].x +
                    (face->uvs[second_corner].x - face->uvs[first_corner].x) * factor,
                face->uvs[first_corner].y +
                    (face->uvs[second_corner].y - face->uvs[first_corner].y) * factor};
            if (!isfinite(position.x) || !isfinite(position.y) || !isfinite(position.z) ||
                !isfinite(uv.x) || !isfinite(uv.y))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            cut_uvs[cut_index * path_vertex_count + index] = uv;
            result = henka_authoring_mesh_add_vertex(
                candidate, position, uv, first_vertex->material_region,
                &cut_vertices[cut_index * path_vertex_count + index]);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    for (index = 0U; index < step_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, steps[index].face_id);
        const size_t next_path_index = closed
            ? (index + 1U) % path_vertex_count : index + 1U;
        size_t corner;
        size_t strip;
        if (face == NULL || !modeling_face_contains_edge(face, steps[index].entry_edge_id, &corner))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (strip = 0U; strip < strip_count; ++strip)
        {
            henka_authoring_vertex_id* vertices = &face_vertices[(index * strip_count + strip) * 4U];
            henka_vec2* uvs = &face_uvs[(index * strip_count + strip) * 4U];
            if (strip == 0U)
            {
                vertices[0] = face->vertices[corner];
                vertices[1] = cut_vertices[index];
                vertices[2] = cut_vertices[next_path_index];
                vertices[3] = face->vertices[(corner + face->corner_count - 1U) % face->corner_count];
                uvs[0] = face->uvs[corner];
                uvs[1] = cut_uvs[index];
                uvs[2] = cut_uvs[next_path_index];
                uvs[3] = face->uvs[(corner + face->corner_count - 1U) % face->corner_count];
            }
            else if (strip == cut_count)
            {
                const size_t prior = (cut_count - 1U) * path_vertex_count;
                vertices[0] = cut_vertices[prior + index];
                vertices[1] = face->vertices[(corner + 1U) % face->corner_count];
                vertices[2] = face->vertices[(corner + 2U) % face->corner_count];
                vertices[3] = cut_vertices[prior + next_path_index];
                uvs[0] = cut_uvs[prior + index];
                uvs[1] = face->uvs[(corner + 1U) % face->corner_count];
                uvs[2] = face->uvs[(corner + 2U) % face->corner_count];
                uvs[3] = cut_uvs[prior + next_path_index];
            }
            else
            {
                const size_t prior = (strip - 1U) * path_vertex_count;
                const size_t current = strip * path_vertex_count;
                vertices[0] = cut_vertices[prior + index];
                vertices[1] = cut_vertices[current + index];
                vertices[2] = cut_vertices[current + next_path_index];
                vertices[3] = cut_vertices[prior + next_path_index];
                uvs[0] = cut_uvs[prior + index];
                uvs[1] = cut_uvs[current + index];
                uvs[2] = cut_uvs[current + next_path_index];
                uvs[3] = cut_uvs[prior + next_path_index];
            }
            if (strip == 0U)
            {
                updates[index].face_id = face->id;
                updates[index].vertices = vertices;
                updates[index].uvs = uvs;
                updates[index].corner_count = 4U;
                updates[index].material_region = face->material_region;
                updates[index].smooth = face->smooth;
            }
        }
    }
    result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, updates, step_count);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < step_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, steps[index].face_id);
        size_t strip;
        if (face == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (strip = 1U; strip < strip_count; ++strip)
        {
            const size_t face_index = index * cut_count + (strip - 1U);
            const henka_authoring_vertex_id* vertices =
                &face_vertices[(index * strip_count + strip) * 4U];
            const henka_vec2* uvs = &face_uvs[(index * strip_count + strip) * 4U];
            result = henka_authoring_mesh_add_face(
                candidate, vertices, 4U, face->material_region, face->smooth,
                &new_face_ids[face_index]);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            for (size_t corner = 0U; corner < 4U; ++corner)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, new_face_ids[face_index], corner, uvs[corner]);
                if (result != HENKA_SUCCESS)
                {
                    goto cleanup;
                }
            }
        }
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_last_face_id = new_face_ids[new_face_count - 1U];
        *out_primary_cut_edge_id = modeling_find_edge_between_vertices(
            mesh, cut_vertices[0], cut_vertices[1]);
        *out_closed = closed;
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_face_id = *out_last_face_id;
            out_report->primary_edge_id = *out_primary_cut_edge_id;
        }
    }
    goto cleanup;

limit_cleanup:
    result = HENKA_ERROR_LIMIT;
cleanup:
    henka_free(face_uvs);
    henka_free(face_vertices);
    henka_free(new_face_ids);
    henka_free(cut_uvs);
    henka_free(cut_vertices);
    henka_free(updates);
    henka_free(steps);
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_loop_cut_quad_strips_multi(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* start_edge_ids,
    size_t strip_count,
    size_t cut_count,
    henka_authoring_face_id* out_last_face_ids,
    henka_authoring_edge_id* out_primary_cut_edge_ids,
    bool* out_closed,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    size_t* execution_order = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || start_edge_ids == NULL || out_last_face_ids == NULL ||
        out_primary_cut_edge_ids == NULL || out_closed == NULL ||
        strip_count == 0U || cut_count == 0U ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (strip_count > desc.max_faces ||
        strip_count > SIZE_MAX / sizeof(*execution_order))
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < strip_count; ++index)
    {
        out_last_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_primary_cut_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_closed[index] = false;
    }
    execution_order = (size_t*)henka_malloc(strip_count * sizeof(*execution_order));
    if (execution_order == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (index = 0U; index < strip_count; ++index)
    {
        size_t query_count = 0U;
        bool query_closed = false;
        if (start_edge_ids[index] == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_topology_walk_quad_strip(
                mesh, start_edge_ids[index], NULL, 0U,
                &query_count, &query_closed) != HENKA_SUCCESS ||
            query_count == 0U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (size_t prior = 0U; prior < index; ++prior)
        {
            if (start_edge_ids[prior] == start_edge_ids[index])
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
        }
        execution_order[index] = index;
    }
    for (index = 1U; index < strip_count; ++index)
    {
        const size_t key = execution_order[index];
        size_t position = index;
        while (position > 0U &&
               start_edge_ids[execution_order[position - 1U]] > start_edge_ids[key])
        {
            execution_order[position] = execution_order[position - 1U];
            --position;
        }
        execution_order[position] = key;
    }

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < strip_count; ++index)
    {
        const size_t strip_index = execution_order[index];
        henka_authoring_modeling_report local_report = {0};
        result = henka_authoring_mesh_loop_cut_quad_strip_multi(
            candidate, start_edge_ids[strip_index], cut_count,
            &out_last_face_ids[strip_index], &out_primary_cut_edge_ids[strip_index],
            &out_closed[strip_index], &local_report);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            const size_t primary_index = execution_order[0U];
            out_report->primary_face_id = out_last_face_ids[primary_index];
            out_report->primary_edge_id = out_primary_cut_edge_ids[primary_index];
        }
    }

cleanup:
    if (result != HENKA_SUCCESS)
    {
        for (index = 0U; index < strip_count; ++index)
        {
            out_last_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
            out_primary_cut_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
            out_closed[index] = false;
        }
    }
    henka_free(execution_order);
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_dissolve_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh) : (henka_authoring_mesh_desc){0};
    const henka_authoring_edge* edge;
    const henka_authoring_face* first_face;
    const henka_authoring_face* second_face;
    henka_authoring_face_loop_update updates[2] = {{0}};
    henka_authoring_vertex_id* merged_vertices = NULL;
    henka_vec2* merged_uvs = NULL;
    size_t merged_vertices_bytes;
    size_t merged_uvs_bytes;
    size_t first_corner;
    size_t second_corner;
    size_t merged_count;
    size_t corner;
    henka_authoring_face_id primary_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;

    modeling_report_reset(out_report);
    if (mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (edge == NULL || edge->face_count != 2U || edge->hard)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    first_face = henka_authoring_mesh_get_face(mesh, edge->faces[0]);
    second_face = henka_authoring_mesh_get_face(mesh, edge->faces[1]);
    if (first_face == NULL || second_face == NULL ||
        first_face->corner_count < 3U || second_face->corner_count < 3U ||
        first_face->corner_count > desc.max_face_corners ||
        second_face->corner_count > desc.max_face_corners ||
        first_face->material_region != second_face->material_region ||
        first_face->smooth != second_face->smooth ||
        !modeling_face_contains_edge(first_face, edge_id, &first_corner) ||
        !modeling_face_contains_edge(second_face, edge_id, &second_corner))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (first_face->vertices[first_corner] !=
            second_face->vertices[(second_corner + 1U) % second_face->corner_count] ||
        first_face->vertices[(first_corner + 1U) % first_face->corner_count] !=
            second_face->vertices[second_corner])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!modeling_uv_near(
            first_face->uvs[first_corner],
            second_face->uvs[(second_corner + 1U) % second_face->corner_count]) ||
        !modeling_uv_near(
            first_face->uvs[(first_corner + 1U) % first_face->corner_count],
            second_face->uvs[second_corner]))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_add(
            first_face->corner_count, second_face->corner_count, &merged_count) ||
        merged_count < 2U)
    {
        return HENKA_ERROR_LIMIT;
    }
    merged_count -= 2U;
    if (merged_count < 3U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (merged_count > desc.max_face_corners)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(
            merged_count, sizeof(*merged_vertices), &merged_vertices_bytes) ||
        !henka_checked_size_multiply(
            merged_count, sizeof(*merged_uvs), &merged_uvs_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    merged_vertices = henka_malloc(merged_vertices_bytes);
    merged_uvs = henka_malloc(merged_uvs_bytes);
    if (merged_vertices == NULL || merged_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    corner = 0U;
    while (corner < first_face->corner_count)
    {
        const size_t source_corner =
            (first_corner + 1U + corner) % first_face->corner_count;
        merged_vertices[corner] = first_face->vertices[source_corner];
        merged_uvs[corner] = first_face->uvs[source_corner];
        if (!isfinite(merged_uvs[corner].x) || !isfinite(merged_uvs[corner].y))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        ++corner;
    }
    {
        size_t source_corner = (second_corner + 2U) % second_face->corner_count;
        while (source_corner != second_corner)
        {
            if (corner >= merged_count)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            merged_vertices[corner] = second_face->vertices[source_corner];
            merged_uvs[corner] = second_face->uvs[source_corner];
            if (!isfinite(merged_uvs[corner].x) || !isfinite(merged_uvs[corner].y))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            ++corner;
            source_corner = (source_corner + 1U) % second_face->corner_count;
        }
    }
    if (corner != merged_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (corner = 0U; corner < merged_count; ++corner)
    {
        size_t prior;
        for (prior = 0U; prior < corner; ++prior)
        {
            if (merged_vertices[prior] == merged_vertices[corner])
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
        }
    }
    primary_face_id = first_face->id;

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        updates[0].face_id = primary_face_id;
        updates[0].vertices = merged_vertices;
        updates[0].uvs = merged_uvs;
        updates[0].corner_count = merged_count;
        updates[0].material_region = first_face->material_region;
        updates[0].smooth = first_face->smooth;
        updates[1].face_id = second_face->id;
        updates[1].remove = true;
        result = henka_authoring_mesh_apply_face_loop_updates_internal(
            candidate, updates, 2U);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = primary_face_id;
            }
        }
    }
cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(merged_vertices);
    henka_free(merged_uvs);
    return result;
}

henka_result henka_authoring_mesh_dissolve_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_face_id primary_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;
    size_t index;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (edge_count > henka_authoring_mesh_get_desc(mesh).max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, edge_ids[index]);
        size_t prior;
        if (edge == NULL || edge->face_count != 2U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (prior = 0U; prior < index; ++prior)
        {
            const henka_authoring_edge* previous = henka_authoring_mesh_get_edge(
                mesh, edge_ids[prior]);
            if (previous == NULL || edge_ids[prior] == edge_ids[index] ||
                edge->vertices[0] == previous->vertices[0] ||
                edge->vertices[0] == previous->vertices[1] ||
                edge->vertices[1] == previous->vertices[0] ||
                edge->vertices[1] == previous->vertices[1] ||
                edge->faces[0] == previous->faces[0] ||
                edge->faces[0] == previous->faces[1] ||
                edge->faces[1] == previous->faces[0] ||
                edge->faces[1] == previous->faces[1])
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < edge_count; ++index)
    {
        henka_authoring_modeling_report step_report = {0};
        result = henka_authoring_mesh_dissolve_edge(
            candidate, edge_ids[index], &step_report);
        if (result == HENKA_SUCCESS)
        {
            primary_face_id = step_report.primary_face_id;
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = primary_face_id;
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

static henka_result modeling_collect_closed_boundary_loop(
    const henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* ordered_edges,
    size_t edge_count,
    henka_authoring_vertex_id* out_vertices,
    henka_vec2* out_uvs,
    uint32_t* out_material_region,
    bool* out_smooth)
{
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh) : (henka_authoring_mesh_desc){0};
    size_t edge_index;

    if (mesh == NULL || ordered_edges == NULL || out_vertices == NULL ||
        out_uvs == NULL || out_material_region == NULL || out_smooth == NULL ||
        edge_count < 3U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    {
        const henka_authoring_edge* first_edge = henka_authoring_mesh_get_edge(
            mesh, ordered_edges[0]);
        if (first_edge == NULL || first_edge->face_count != 1U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        out_vertices[0] = first_edge->vertices[0] < first_edge->vertices[1]
            ? first_edge->vertices[0] : first_edge->vertices[1];
    }
    for (edge_index = 0U; edge_index < edge_count; ++edge_index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, ordered_edges[edge_index]);
        const henka_authoring_face* face;
        size_t current_corner = SIZE_MAX;
        size_t next_corner = SIZE_MAX;
        henka_authoring_vertex_id current_vertex = out_vertices[edge_index];
        henka_authoring_vertex_id next_vertex;
        size_t corner;

        if (edge == NULL || edge->face_count != 1U || edge->hard || edge->seam)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        face = henka_authoring_mesh_get_face(mesh, edge->faces[0]);
        if (face == NULL || face->corner_count < 3U ||
            face->corner_count > desc.max_face_corners)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (edge->vertices[0] == current_vertex)
        {
            next_vertex = edge->vertices[1];
        }
        else if (edge->vertices[1] == current_vertex)
        {
            next_vertex = edge->vertices[0];
        }
        else
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            if (face->vertices[corner] == current_vertex)
            {
                current_corner = corner;
            }
            if (face->vertices[corner] == next_vertex)
            {
                next_corner = corner;
            }
        }
        if (current_corner == SIZE_MAX || next_corner == SIZE_MAX ||
            !isfinite(face->uvs[current_corner].x) ||
            !isfinite(face->uvs[current_corner].y) ||
            !isfinite(face->uvs[next_corner].x) ||
            !isfinite(face->uvs[next_corner].y))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (edge_index == 0U)
        {
            *out_material_region = face->material_region;
            *out_smooth = face->smooth;
        }
        else if (face->material_region != *out_material_region ||
                 face->smooth != *out_smooth ||
                 !modeling_uv_near(out_uvs[edge_index], face->uvs[current_corner]))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        out_uvs[edge_index] = face->uvs[current_corner];
        out_vertices[edge_index + 1U] = next_vertex;
        out_uvs[edge_index + 1U] = face->uvs[next_corner];
    }
    if (out_vertices[edge_count] != out_vertices[0] ||
        !modeling_uv_near(out_uvs[edge_count], out_uvs[0]))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    /* The topology ordering helper accepts only one connected degree-two cycle.
     * With self-edges and duplicate selected edges rejected, uniqueness follows
     * from that graph invariant; avoid rechecking every vertex pair here. */
    return HENKA_SUCCESS;
}

static henka_result modeling_collect_boundary_chain(
    const henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_edge_id* out_ordered_edges,
    henka_authoring_vertex_id* out_vertices,
    henka_vec2* out_uvs,
    uint32_t* out_material_region,
    bool* out_smooth,
    bool* out_closed)
{
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh) : (henka_authoring_mesh_desc){0};
    size_t ordered_count = 0U;
    bool closed = false;
    size_t edge_index;
    henka_result result;

    if (mesh == NULL || edge_ids == NULL || out_ordered_edges == NULL ||
        out_vertices == NULL || out_uvs == NULL || out_material_region == NULL ||
        out_smooth == NULL || out_closed == NULL || edge_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    result = henka_authoring_topology_order_edge_loop(
        mesh, edge_ids, edge_count, out_ordered_edges,
        edge_count, &ordered_count, &closed);
    if (result != HENKA_SUCCESS || ordered_count != edge_count)
    {
        return result == HENKA_SUCCESS ? HENKA_ERROR_INVALID_ARGUMENT : result;
    }
    *out_closed = closed;
    if (closed)
    {
        return modeling_collect_closed_boundary_loop(
            mesh, out_ordered_edges, edge_count, out_vertices, out_uvs,
            out_material_region, out_smooth);
    }
    out_vertices[0] = HENKA_AUTHORING_INVALID_ID;
    for (edge_index = 0U; edge_index < edge_count; ++edge_index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, out_ordered_edges[edge_index]);
        const henka_authoring_face* face;
        size_t current_corner = SIZE_MAX;
        size_t next_corner = SIZE_MAX;
        henka_authoring_vertex_id current_vertex;
        henka_authoring_vertex_id next_vertex;
        size_t corner;

        if (edge == NULL || edge->face_count != 1U || edge->hard || edge->seam)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        face = henka_authoring_mesh_get_face(mesh, edge->faces[0]);
        if (face == NULL || face->corner_count < 3U ||
            face->corner_count > desc.max_face_corners)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (edge_index == 0U)
        {
            out_vertices[0] = edge->vertices[0] < edge->vertices[1]
                ? edge->vertices[0] : edge->vertices[1];
        }
        current_vertex = out_vertices[edge_index];
        if (edge->vertices[0] == current_vertex)
        {
            next_vertex = edge->vertices[1];
        }
        else if (edge->vertices[1] == current_vertex)
        {
            next_vertex = edge->vertices[0];
        }
        else
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            if (face->vertices[corner] == current_vertex)
            {
                current_corner = corner;
            }
            if (face->vertices[corner] == next_vertex)
            {
                next_corner = corner;
            }
        }
        if (current_corner == SIZE_MAX || next_corner == SIZE_MAX ||
            !isfinite(face->uvs[current_corner].x) ||
            !isfinite(face->uvs[current_corner].y) ||
            !isfinite(face->uvs[next_corner].x) ||
            !isfinite(face->uvs[next_corner].y))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (edge_index == 0U)
        {
            *out_material_region = face->material_region;
            *out_smooth = face->smooth;
        }
        else if (face->material_region != *out_material_region ||
                 face->smooth != *out_smooth)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (edge_index > 0U && !modeling_uv_near(
                out_uvs[edge_index], face->uvs[current_corner]))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        out_uvs[edge_index] = face->uvs[current_corner];
        out_vertices[edge_index + 1U] = next_vertex;
        out_uvs[edge_index + 1U] = face->uvs[next_corner];
    }
    /* A connected graph with exactly two degree-one vertices and all other
     * degrees two is a simple path, so repeated vertices cannot occur. */
    return HENKA_SUCCESS;
}

static henka_result modeling_bridge_boundary_edge_chains_with_scratch(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* first_edge_ids,
    size_t first_edge_count,
    const henka_authoring_edge_id* second_edge_ids,
    size_t second_edge_count,
    henka_authoring_edge_id* first_ordered,
    henka_authoring_edge_id* second_ordered,
    henka_authoring_vertex_id* first_vertices,
    henka_authoring_vertex_id* second_vertices,
    henka_vec2* first_uvs,
    henka_vec2* second_uvs,
    henka_authoring_face_id* out_first_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh) : (henka_authoring_mesh_desc){0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_face_id first_bridge_face = HENKA_AUTHORING_INVALID_ID;
    uint32_t material_region = 0U;
    uint32_t second_material_region = 0U;
    bool smooth = false;
    bool second_smooth = false;
    bool first_closed = false;
    bool second_closed = false;
    bool reverse_second = false;
    size_t second_offset = 0U;
    size_t index;
    double direct_cost = 0.0;
    double reverse_cost = 0.0;
    henka_result result;

    if (mesh == NULL || first_edge_ids == NULL || second_edge_ids == NULL ||
        first_ordered == NULL || second_ordered == NULL || first_vertices == NULL ||
        second_vertices == NULL || first_uvs == NULL || second_uvs == NULL ||
        out_first_face_id == NULL || first_edge_count == 0U ||
        first_edge_count != second_edge_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (first_edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    result = modeling_collect_boundary_chain(
        mesh, first_edge_ids, first_edge_count, first_ordered,
        first_vertices, first_uvs, &material_region, &smooth, &first_closed);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = modeling_collect_boundary_chain(
        mesh, second_edge_ids, second_edge_count, second_ordered,
        second_vertices, second_uvs, &second_material_region, &second_smooth,
        &second_closed);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (first_closed != second_closed ||
        second_material_region != material_region || second_smooth != smooth)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index <= first_edge_count; ++index)
    {
        const henka_authoring_vertex* first_vertex = henka_authoring_mesh_get_vertex(
            mesh, first_vertices[index]);
        const henka_authoring_vertex* second_vertex = henka_authoring_mesh_get_vertex(
            mesh, second_vertices[index]);
        const henka_authoring_vertex* reversed_vertex = henka_authoring_mesh_get_vertex(
            mesh, second_vertices[first_edge_count - index]);
        if (first_vertex == NULL || second_vertex == NULL || reversed_vertex == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        direct_cost += (double)henka_vec3_length(henka_vec3_subtract(
            first_vertex->position, second_vertex->position));
        reverse_cost += (double)henka_vec3_length(henka_vec3_subtract(
            first_vertex->position, reversed_vertex->position));
    }
    {
        const size_t unique_vertex_count = first_edge_count +
            (first_closed ? 0U : 1U);
        henka_authoring_vertex_id* sorted_first_vertices =
            (henka_authoring_vertex_id*)first_ordered;
        /* Ordered edge IDs are no longer needed after collection. Reuse the
         * first scratch buffer, provisioned for edge_count + 1 IDs, to check
         * chain disjointness in O(n log n) rather than comparing every pair. */
        for (index = 0U; index < unique_vertex_count; ++index)
        {
            sorted_first_vertices[index] = first_vertices[index];
        }
        qsort(sorted_first_vertices, unique_vertex_count,
            sizeof(*sorted_first_vertices), modeling_vertex_id_compare);
        for (index = 0U; index < unique_vertex_count; ++index)
        {
            if (modeling_sorted_vertex_ids_contains(
                    sorted_first_vertices, unique_vertex_count, second_vertices[index]))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    if (!isfinite(direct_cost) || !isfinite(reverse_cost) ||
        (direct_cost <= 1.0e-7 && reverse_cost <= 1.0e-7))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (first_closed)
    {
        size_t direction;
        size_t shift;
        double best_cost = DBL_MAX;
        for (direction = 0U; direction < 2U; ++direction)
        {
            for (shift = 0U; shift < first_edge_count; ++shift)
            {
                double cost = 0.0;
                for (index = 0U; index < first_edge_count; ++index)
                {
                    const size_t second_index = direction == 0U
                        ? (shift + index) % first_edge_count
                        : (shift + first_edge_count - index) % first_edge_count;
                    const henka_authoring_vertex* first_vertex =
                        henka_authoring_mesh_get_vertex(mesh, first_vertices[index]);
                    const henka_authoring_vertex* second_vertex =
                        henka_authoring_mesh_get_vertex(mesh, second_vertices[second_index]);
                    if (first_vertex == NULL || second_vertex == NULL)
                    {
                        return HENKA_ERROR_INVALID_ARGUMENT;
                    }
                    cost += (double)henka_vec3_length(henka_vec3_subtract(
                        first_vertex->position, second_vertex->position));
                }
                if (cost < best_cost)
                {
                    best_cost = cost;
                    second_offset = shift;
                    reverse_second = direction != 0U;
                }
            }
        }
        if (!isfinite(best_cost))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    else
    {
        reverse_second = reverse_cost < direct_cost;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    for (index = 0U; result == HENKA_SUCCESS && index < first_edge_count; ++index)
    {
        size_t second_start;
        size_t second_end;
        if (first_closed)
        {
            second_start = reverse_second
                ? (second_offset + first_edge_count - index) % first_edge_count
                : (second_offset + index) % first_edge_count;
            second_end = reverse_second
                ? (second_offset + first_edge_count - index - 1U) % first_edge_count
                : (second_offset + index + 1U) % first_edge_count;
        }
        else
        {
            second_start = reverse_second
                ? first_edge_count - index - 1U : index;
            second_end = reverse_second
                ? first_edge_count - index : index + 1U;
        }
        const henka_authoring_vertex_id bridge_vertices[4] = {
            first_vertices[index], first_vertices[index + 1U],
            second_vertices[second_end], second_vertices[second_start]};
        const henka_vec2 bridge_uvs[4] = {
            first_uvs[index], first_uvs[index + 1U],
            reverse_second ? second_uvs[second_start] : second_uvs[second_end],
            reverse_second ? second_uvs[second_end] : second_uvs[second_start]};
        henka_authoring_face_id bridge_face_id = HENKA_AUTHORING_INVALID_ID;
        size_t corner;

        result = henka_authoring_mesh_add_face(
            candidate, bridge_vertices, 4U, material_region, smooth, &bridge_face_id);
        for (corner = 0U; result == HENKA_SUCCESS && corner < 4U; ++corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, bridge_face_id, corner, bridge_uvs[corner]);
        }
        if (index == 0U && result == HENKA_SUCCESS)
        {
            first_bridge_face = bridge_face_id;
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            *out_first_face_id = first_bridge_face;
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = first_bridge_face;
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_bridge_boundary_edge_chains(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* first_edge_ids,
    size_t first_edge_count,
    const henka_authoring_edge_id* second_edge_ids,
    size_t second_edge_count,
    henka_authoring_face_id* out_first_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_edge_id* first_ordered = NULL;
    henka_authoring_edge_id* second_ordered = NULL;
    henka_authoring_vertex_id* first_vertices = NULL;
    henka_authoring_vertex_id* second_vertices = NULL;
    henka_vec2* first_uvs = NULL;
    henka_vec2* second_uvs = NULL;
    henka_authoring_mesh_desc desc;
    size_t vertex_count;
    size_t edge_bytes;
    size_t vertex_bytes;
    size_t uv_bytes;
    henka_result result;

    modeling_report_reset(out_report);
    if (out_first_face_id != NULL)
    {
        *out_first_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || first_edge_ids == NULL || second_edge_ids == NULL ||
        out_first_face_id == NULL || first_edge_count == 0U ||
        first_edge_count != second_edge_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (first_edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_add(first_edge_count, 1U, &vertex_count) ||
        !henka_checked_size_multiply(first_edge_count, sizeof(*first_ordered), &edge_bytes) ||
        !henka_checked_size_multiply(vertex_count, sizeof(*first_vertices), &vertex_bytes) ||
        !henka_checked_size_multiply(vertex_count, sizeof(*first_uvs), &uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }

    first_ordered = (henka_authoring_edge_id*)henka_malloc(vertex_bytes);
    second_ordered = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    first_vertices = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    second_vertices = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    first_uvs = (henka_vec2*)henka_malloc(uv_bytes);
    second_uvs = (henka_vec2*)henka_malloc(uv_bytes);
    if (first_ordered == NULL || second_ordered == NULL ||
        first_vertices == NULL || second_vertices == NULL ||
        first_uvs == NULL || second_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    result = modeling_bridge_boundary_edge_chains_with_scratch(
        mesh, first_edge_ids, first_edge_count, second_edge_ids, second_edge_count,
        first_ordered, second_ordered, first_vertices, second_vertices,
        first_uvs, second_uvs, out_first_face_id, out_report);

cleanup:
    henka_free(first_ordered);
    henka_free(second_ordered);
    henka_free(first_vertices);
    henka_free(second_vertices);
    henka_free(first_uvs);
    henka_free(second_uvs);
    return result;
}

henka_result henka_authoring_mesh_bridge_boundary_edge_chain_pairs(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_face_id* out_face_ids,
    size_t out_face_capacity,
    size_t* out_face_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_edge_id* component_edges = NULL;
    size_t* component_offsets = NULL;
    size_t* component_counts = NULL;
    bool* consumed = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_mesh_desc desc = mesh == NULL
        ? (henka_authoring_mesh_desc){0}
        : henka_authoring_mesh_get_desc(mesh);
    size_t component_count = 0U;
    size_t component_edge_count = 0U;
    size_t bytes = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (out_face_count != NULL)
    {
        *out_face_count = 0U;
    }
    if (out_face_ids != NULL)
    {
        for (index = 0U; index < out_face_capacity; ++index)
        {
            out_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    if (mesh == NULL || edge_ids == NULL || out_face_ids == NULL ||
        out_face_count == NULL || edge_count < 2U || (edge_count % 2U) != 0U ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (out_face_capacity < edge_count / 2U)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (edge_count > desc.max_edges ||
        !henka_checked_size_multiply(edge_count, sizeof(*component_edges), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    component_edges = (henka_authoring_edge_id*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(edge_count, sizeof(*component_offsets), &bytes))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    component_offsets = (size_t*)henka_malloc(bytes);
    if (!henka_checked_size_multiply(edge_count, sizeof(*component_counts), &bytes))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    component_counts = (size_t*)henka_malloc(bytes);
    consumed = (bool*)henka_calloc(edge_count, sizeof(*consumed));
    if (component_edges == NULL || component_offsets == NULL ||
        component_counts == NULL || consumed == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    for (index = 0U; index < edge_count; ++index)
    {
        size_t component_start;
        size_t component_end;
        size_t scan;
        if (consumed[index])
        {
            continue;
        }
        if (component_count >= edge_count)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        component_start = component_edge_count;
        component_offsets[component_count] = component_start;
        component_edges[component_edge_count++] = edge_ids[index];
        consumed[index] = true;
        component_end = component_edge_count;
        scan = component_start;
        while (scan < component_end)
        {
            const henka_authoring_edge* current = henka_authoring_mesh_get_edge(
                mesh, component_edges[scan]);
            size_t candidate_index;
            if (current == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            for (candidate_index = 0U; candidate_index < edge_count; ++candidate_index)
            {
                const henka_authoring_edge* next;
                bool connected;
                if (consumed[candidate_index])
                {
                    continue;
                }
                next = henka_authoring_mesh_get_edge(mesh, edge_ids[candidate_index]);
                if (next == NULL)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                connected = current->vertices[0] == next->vertices[0] ||
                    current->vertices[0] == next->vertices[1] ||
                    current->vertices[1] == next->vertices[0] ||
                    current->vertices[1] == next->vertices[1];
                if (connected)
                {
                    if (component_edge_count >= edge_count)
                    {
                        result = HENKA_ERROR_LIMIT;
                        goto cleanup;
                    }
                    consumed[candidate_index] = true;
                    component_edges[component_edge_count++] = edge_ids[candidate_index];
                    component_end = component_edge_count;
                }
            }
            ++scan;
        }
        component_counts[component_count] = component_end - component_start;
        ++component_count;
    }
    if (component_count < 2U || (component_count % 2U) != 0U)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < component_count && result == HENKA_SUCCESS; index += 2U)
    {
        henka_authoring_modeling_report pair_report = {0};
        henka_authoring_face_id bridge_face_id = HENKA_AUTHORING_INVALID_ID;
        result = henka_authoring_mesh_bridge_boundary_edge_chains(
            candidate,
            &component_edges[component_offsets[index]], component_counts[index],
            &component_edges[component_offsets[index + 1U]], component_counts[index + 1U],
            &bridge_face_id, &pair_report);
        if (result == HENKA_SUCCESS)
        {
            out_face_ids[index / 2U] = bridge_face_id;
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            *out_face_count = component_count / 2U;
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = out_face_ids[0];
            }
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(component_edges);
    henka_free(component_offsets);
    henka_free(component_counts);
    henka_free(consumed);
    return result;
}

henka_result henka_authoring_mesh_bridge_boundary_edges(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id first_edge_id,
    henka_authoring_edge_id second_edge_id,
    henka_authoring_face_id* out_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_edge* first_edge;
    const henka_authoring_edge* second_edge;
    const henka_authoring_face* first_face;
    const henka_authoring_face* second_face;
    henka_authoring_vertex_id bridge_vertices[4];
    henka_vec2 bridge_uvs[4];
    henka_authoring_face_id bridge_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_desc desc;
    size_t first_corner[2] = {SIZE_MAX, SIZE_MAX};
    size_t second_corner[2] = {SIZE_MAX, SIZE_MAX};
    size_t corner;
    bool swap_second = false;
    const henka_authoring_vertex* first_vertex_zero;
    const henka_authoring_vertex* first_vertex_one;
    const henka_authoring_vertex* second_vertex_zero;
    const henka_authoring_vertex* second_vertex_one;
    float paired_cost;
    henka_vec3 first_normal;
    henka_vec3 bridge_normal;
    henka_result result;

    modeling_report_reset(out_report);
    if (out_face_id != NULL)
    {
        *out_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_face_id == NULL || first_edge_id == second_edge_id)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    first_edge = henka_authoring_mesh_get_edge(mesh, first_edge_id);
    second_edge = henka_authoring_mesh_get_edge(mesh, second_edge_id);
    if (first_edge == NULL || second_edge == NULL ||
        first_edge->face_count != 1U || second_edge->face_count != 1U ||
        first_edge->faces[0] == second_edge->faces[0])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    first_face = henka_authoring_mesh_get_face(mesh, first_edge->faces[0]);
    second_face = henka_authoring_mesh_get_face(mesh, second_edge->faces[0]);
    if (first_face == NULL || second_face == NULL ||
        first_face->corner_count < 3U || second_face->corner_count < 3U ||
        first_face->corner_count > desc.max_face_corners ||
        second_face->corner_count > desc.max_face_corners ||
        first_face->material_region != second_face->material_region ||
        first_face->smooth != second_face->smooth)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (corner = 0U; corner < first_face->corner_count; ++corner)
    {
        if (first_face->vertices[corner] == first_edge->vertices[0])
        {
            first_corner[0] = corner;
        }
        if (first_face->vertices[corner] == first_edge->vertices[1])
        {
            first_corner[1] = corner;
        }
    }
    for (corner = 0U; corner < second_face->corner_count; ++corner)
    {
        if (second_face->vertices[corner] == second_edge->vertices[0])
        {
            second_corner[0] = corner;
        }
        if (second_face->vertices[corner] == second_edge->vertices[1])
        {
            second_corner[1] = corner;
        }
    }
    if (first_corner[0] == SIZE_MAX || first_corner[1] == SIZE_MAX ||
        second_corner[0] == SIZE_MAX || second_corner[1] == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    first_vertex_zero = henka_authoring_mesh_get_vertex(mesh, first_edge->vertices[0]);
    first_vertex_one = henka_authoring_mesh_get_vertex(mesh, first_edge->vertices[1]);
    second_vertex_zero = henka_authoring_mesh_get_vertex(mesh, second_edge->vertices[0]);
    second_vertex_one = henka_authoring_mesh_get_vertex(mesh, second_edge->vertices[1]);
    if (first_vertex_zero == NULL || first_vertex_one == NULL ||
        second_vertex_zero == NULL || second_vertex_one == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (first_edge->vertices[0] == second_edge->vertices[0] ||
        first_edge->vertices[0] == second_edge->vertices[1] ||
        first_edge->vertices[1] == second_edge->vertices[0] ||
        first_edge->vertices[1] == second_edge->vertices[1])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    paired_cost = henka_vec3_length(henka_vec3_subtract(
        first_vertex_zero->position, second_vertex_zero->position));
    paired_cost += henka_vec3_length(henka_vec3_subtract(
        first_vertex_one->position, second_vertex_one->position));
    {
        const float crossed_cost = henka_vec3_length(henka_vec3_subtract(
            first_vertex_zero->position, second_vertex_one->position)) +
            henka_vec3_length(henka_vec3_subtract(
                first_vertex_one->position, second_vertex_zero->position));
        swap_second = crossed_cost < paired_cost;
        paired_cost = swap_second ? crossed_cost : paired_cost;
    }
    if (!isfinite(paired_cost) || paired_cost <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    bridge_vertices[0] = first_edge->vertices[0];
    bridge_vertices[1] = first_edge->vertices[1];
    bridge_vertices[2] = swap_second ? second_edge->vertices[0] : second_edge->vertices[1];
    bridge_vertices[3] = swap_second ? second_edge->vertices[1] : second_edge->vertices[0];
    bridge_uvs[0] = first_face->uvs[first_corner[0]];
    bridge_uvs[1] = first_face->uvs[first_corner[1]];
    bridge_uvs[2] = swap_second ? second_face->uvs[second_corner[0]] : second_face->uvs[second_corner[1]];
    bridge_uvs[3] = swap_second ? second_face->uvs[second_corner[1]] : second_face->uvs[second_corner[0]];
    for (corner = 0U; corner < 4U; ++corner)
    {
        if (!isfinite(bridge_uvs[corner].x) || !isfinite(bridge_uvs[corner].y))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    first_normal = modeling_face_normal(mesh, first_face);
    bridge_normal = henka_vec3_cross(
        henka_vec3_subtract(
            bridge_vertices[1] == first_edge->vertices[0] ? first_vertex_zero->position : first_vertex_one->position,
            bridge_vertices[0] == first_edge->vertices[0] ? first_vertex_zero->position : first_vertex_one->position),
        henka_vec3_subtract(
            bridge_vertices[2] == second_edge->vertices[0] ? second_vertex_zero->position : second_vertex_one->position,
            bridge_vertices[0] == first_edge->vertices[0] ? first_vertex_zero->position : first_vertex_one->position));
    if (!modeling_finite_vec3(bridge_normal) || henka_vec3_length(bridge_normal) <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    bridge_normal = henka_vec3_normalize(bridge_normal);
    if (henka_vec3_dot(bridge_normal, first_normal) < 0.0f)
    {
        henka_authoring_vertex_id vertex_swap = bridge_vertices[0];
        henka_vec2 uv_swap = bridge_uvs[0];
        bridge_vertices[0] = bridge_vertices[1];
        bridge_vertices[1] = vertex_swap;
        bridge_uvs[0] = bridge_uvs[1];
        bridge_uvs[1] = uv_swap;
        vertex_swap = bridge_vertices[2];
        uv_swap = bridge_uvs[2];
        bridge_vertices[2] = bridge_vertices[3];
        bridge_vertices[3] = vertex_swap;
        bridge_uvs[2] = bridge_uvs[3];
        bridge_uvs[3] = uv_swap;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_face(
            candidate,
            bridge_vertices,
            4U,
            first_face->material_region,
            first_face->smooth,
            &bridge_face_id);
        for (corner = 0U; result == HENKA_SUCCESS && corner < 4U; ++corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, bridge_face_id, corner, bridge_uvs[corner]);
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            *out_face_id = bridge_face_id;
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = bridge_face_id;
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_fill_boundary_loop(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_face_id* out_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_edge_id* ordered_edges = NULL;
    henka_authoring_vertex_id* vertices = NULL;
    henka_vec2* uvs = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    henka_authoring_face_id filled_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    uint32_t material_region = 0U;
    bool smooth = false;
    bool closed = false;
    bool have_source_metadata = false;
    size_t ordered_count = 0U;
    size_t vertex_capacity = 0U;
    size_t ordered_edge_bytes;
    size_t vertex_bytes;
    size_t uv_bytes;
    size_t corner;
    size_t vertex_count = 0U;
    size_t active_vertices = 0U;
    henka_vec3 loop_center = {0.0f, 0.0f, 0.0f};
    henka_vec3 mesh_center = {0.0f, 0.0f, 0.0f};
    henka_vec3 polygon_normal = {0.0f, 0.0f, 0.0f};
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (out_face_id != NULL)
    {
        *out_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || edge_ids == NULL || out_face_id == NULL ||
        edge_count < 3U || !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges || edge_count > desc.max_face_corners)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_add(edge_count, 1U, &vertex_capacity) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*ordered_edges), &ordered_edge_bytes) ||
        !henka_checked_size_multiply(
            vertex_capacity, sizeof(*vertices), &vertex_bytes) ||
        !henka_checked_size_multiply(vertex_capacity, sizeof(*uvs), &uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    ordered_edges = henka_malloc(ordered_edge_bytes);
    vertices = henka_malloc(vertex_bytes);
    uvs = henka_malloc(uv_bytes);
    if (ordered_edges == NULL || vertices == NULL || uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    result = henka_authoring_topology_order_edge_loop(
        mesh, edge_ids, edge_count, ordered_edges, edge_count,
        &ordered_count, &closed);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (!closed || ordered_count != edge_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (corner = 0U; corner < ordered_count; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, ordered_edges[corner]);
        const henka_authoring_face* source_face;
        if (edge == NULL || edge->face_count != 1U ||
            edge->faces[0] == HENKA_AUTHORING_INVALID_ID)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        source_face = henka_authoring_mesh_get_face(mesh, edge->faces[0]);
        if (source_face == NULL || source_face->corner_count < 3U ||
            source_face->corner_count > desc.max_face_corners)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (!have_source_metadata)
        {
            source_face_id = source_face->id;
            material_region = source_face->material_region;
            smooth = source_face->smooth;
            have_source_metadata = true;
        }
        else if (source_face->material_region != material_region ||
                 source_face->smooth != smooth)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    if (!have_source_metadata || source_face_id == HENKA_AUTHORING_INVALID_ID)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    vertices[0] = henka_authoring_mesh_get_edge(mesh, ordered_edges[0])->vertices[0];
    vertices[1] = henka_authoring_mesh_get_edge(mesh, ordered_edges[0])->vertices[1];
    for (corner = 1U; corner < ordered_count; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, ordered_edges[corner]);
        const henka_authoring_vertex_id previous = vertices[corner];
        henka_authoring_vertex_id next_vertex;
        if (edge->vertices[0] == previous)
        {
            next_vertex = edge->vertices[1];
        }
        else if (edge->vertices[1] == previous)
        {
            next_vertex = edge->vertices[0];
        }
        else
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (corner + 1U < ordered_count)
        {
            vertices[corner + 1U] = next_vertex;
        }
        else if (next_vertex != vertices[0])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    vertex_count = ordered_count;
    for (corner = 0U; corner < vertex_count; ++corner)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            mesh, vertices[corner]);
        size_t edge_index;
        bool found_uv = false;
        if (vertex == NULL || !modeling_finite_vec3(vertex->position))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        loop_center = henka_vec3_add(loop_center, vertex->position);
        for (edge_index = 0U; edge_index < ordered_count && !found_uv; ++edge_index)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                mesh, ordered_edges[edge_index]);
            const henka_authoring_face* source_face = edge != NULL
                ? henka_authoring_mesh_get_face(mesh, edge->faces[0])
                : NULL;
            size_t source_corner;
            if (source_face == NULL) continue;
            for (source_corner = 0U;
                 source_corner < source_face->corner_count;
                 ++source_corner)
            {
                if (source_face->vertices[source_corner] == vertices[corner])
                {
                    uvs[corner] = source_face->uvs[source_corner];
                    found_uv = isfinite(uvs[corner].x) && isfinite(uvs[corner].y);
                    break;
                }
            }
        }
        if (!found_uv)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    loop_center = henka_vec3_scale(loop_center, 1.0f / (float)vertex_count);
    for (corner = 0U; corner < desc.max_vertices; ++corner)
    {
        henka_authoring_vertex_id vertex_id;
        const henka_authoring_vertex* vertex;
        if (henka_authoring_mesh_get_vertex_id_at(mesh, corner, &vertex_id) != HENKA_SUCCESS ||
            (vertex = henka_authoring_mesh_get_vertex(mesh, vertex_id)) == NULL)
        {
            continue;
        }
        mesh_center = henka_vec3_add(mesh_center, vertex->position);
        ++active_vertices;
    }
    if (active_vertices == 0U)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    mesh_center = henka_vec3_scale(mesh_center, 1.0f / (float)active_vertices);
    for (corner = 0U; corner < vertex_count; ++corner)
    {
        const henka_authoring_vertex* first = henka_authoring_mesh_get_vertex(
            mesh, vertices[corner]);
        const henka_authoring_vertex* second = henka_authoring_mesh_get_vertex(
            mesh, vertices[(corner + 1U) % vertex_count]);
        polygon_normal = henka_vec3_add(
            polygon_normal,
            henka_vec3_cross(first->position, second->position));
    }
    if (!modeling_finite_vec3(polygon_normal) || henka_vec3_length(polygon_normal) <= 1.0e-7f)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    polygon_normal = henka_vec3_normalize(polygon_normal);
    if (henka_vec3_dot(
            polygon_normal,
            henka_vec3_subtract(loop_center, mesh_center)) < -1.0e-7f)
    {
        for (corner = 0U; corner < vertex_count / 2U; ++corner)
        {
            const size_t opposite = vertex_count - 1U - corner;
            const henka_authoring_vertex_id vertex_swap = vertices[corner];
            const henka_vec2 uv_swap = uvs[corner];
            vertices[corner] = vertices[opposite];
            uvs[corner] = uvs[opposite];
            vertices[opposite] = vertex_swap;
            uvs[opposite] = uv_swap;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_face(
            candidate, vertices, vertex_count, material_region, smooth, &filled_face_id);
        for (corner = 0U; result == HENKA_SUCCESS && corner < vertex_count; ++corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, filled_face_id, corner, uvs[corner]);
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            *out_face_id = filled_face_id;
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = filled_face_id;
            }
        }
    }
cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(ordered_edges);
    henka_free(vertices);
    henka_free(uvs);
    return result;
}

henka_result henka_authoring_mesh_fill_boundary_loops(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_face_id* out_face_ids,
    size_t out_face_capacity,
    size_t* out_face_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    size_t* component_labels = NULL;
    size_t* component_sizes = NULL;
    size_t* component_offsets = NULL;
    size_t* component_positions = NULL;
    size_t* vertex_offsets = NULL;
    size_t* vertex_counts = NULL;
    size_t* vertex_degrees = NULL;
    henka_authoring_edge_id* component_edges = NULL;
    henka_authoring_vertex_id* component_vertices = NULL;
    size_t component_count = 0U;
    size_t component_vertex_capacity = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (out_face_count != NULL)
    {
        *out_face_count = 0U;
    }
    if (out_face_ids != NULL)
    {
        for (index = 0U; index < out_face_capacity; ++index)
        {
            out_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    if (mesh == NULL || edge_ids == NULL || edge_count < 3U ||
        out_face_ids == NULL || out_face_count == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges ||
        !henka_checked_size_multiply(edge_count, 2U, &component_vertex_capacity) ||
        !henka_checked_size_multiply(edge_count, sizeof(*component_labels), &index))
    {
        return HENKA_ERROR_LIMIT;
    }
    component_labels = henka_malloc(edge_count * sizeof(*component_labels));
    component_sizes = henka_calloc(edge_count, sizeof(*component_sizes));
    component_offsets = henka_calloc(edge_count, sizeof(*component_offsets));
    component_positions = henka_calloc(edge_count, sizeof(*component_positions));
    vertex_offsets = henka_calloc(edge_count, sizeof(*vertex_offsets));
    vertex_counts = henka_calloc(edge_count, sizeof(*vertex_counts));
    vertex_degrees = henka_calloc(component_vertex_capacity, sizeof(*vertex_degrees));
    component_edges = henka_malloc(edge_count * sizeof(*component_edges));
    component_vertices = henka_malloc(
        component_vertex_capacity * sizeof(*component_vertices));
    if (component_labels == NULL || component_sizes == NULL ||
        component_offsets == NULL || component_positions == NULL ||
        vertex_offsets == NULL || vertex_counts == NULL ||
        vertex_degrees == NULL || component_edges == NULL ||
        component_vertices == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, edge_ids[index]);
        size_t prior;
        if (edge == NULL || edge->face_count != 1U ||
            edge->vertices[0] == HENKA_AUTHORING_INVALID_ID ||
            edge->vertices[1] == HENKA_AUTHORING_INVALID_ID ||
            edge->vertices[0] == edge->vertices[1])
        {
            goto cleanup;
        }
        for (prior = 0U; prior < index; ++prior)
        {
            if (edge_ids[prior] == edge_ids[index])
            {
                goto cleanup;
            }
        }
        component_labels[index] = SIZE_MAX;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        size_t stack_count = 0U;
        size_t stack_position = 0U;
        size_t* stack = component_positions;
        if (component_labels[index] != SIZE_MAX)
        {
            continue;
        }
        if (component_count >= edge_count)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        stack[stack_count++] = index;
        component_labels[index] = component_count;
        while (stack_position < stack_count)
        {
            const henka_authoring_edge* current = henka_authoring_mesh_get_edge(
                mesh, edge_ids[stack[stack_position++]]);
            size_t other_index;
            if (current == NULL)
            {
                goto cleanup;
            }
            for (other_index = 0U; other_index < edge_count; ++other_index)
            {
                const henka_authoring_edge* other;
                bool shares_endpoint = false;
                if (component_labels[other_index] != SIZE_MAX)
                {
                    continue;
                }
                other = henka_authoring_mesh_get_edge(mesh, edge_ids[other_index]);
                if (other == NULL)
                {
                    goto cleanup;
                }
                shares_endpoint = other->vertices[0] == current->vertices[0] ||
                    other->vertices[0] == current->vertices[1] ||
                    other->vertices[1] == current->vertices[0] ||
                    other->vertices[1] == current->vertices[1];
                if (shares_endpoint)
                {
                    if (stack_count >= edge_count)
                    {
                        result = HENKA_ERROR_LIMIT;
                        goto cleanup;
                    }
                    component_labels[other_index] = component_count;
                    stack[stack_count++] = other_index;
                }
            }
        }
        ++component_count;
    }
    if (component_count == 0U || out_face_capacity < component_count)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    component_offsets[0] = 0U;
    vertex_offsets[0] = 0U;
    for (index = 0U; index < component_count; ++index)
    {
        size_t next_offset;
        if (index > 0U)
        {
            component_offsets[index] = component_offsets[index - 1U] +
                component_sizes[index - 1U];
            vertex_offsets[index] = vertex_offsets[index - 1U] +
                component_sizes[index - 1U] * 2U;
        }
        component_sizes[index] = 0U;
        for (next_offset = 0U; next_offset < edge_count; ++next_offset)
        {
            if (component_labels[next_offset] == index)
            {
                ++component_sizes[index];
            }
        }
        if (component_sizes[index] < 3U)
        {
            goto cleanup;
        }
    }
    memset(component_positions, 0, edge_count * sizeof(*component_positions));
    for (index = 0U; index < edge_count; ++index)
    {
        const size_t component = component_labels[index];
        size_t edge_position = component_positions[component]++;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, edge_ids[index]);
        size_t endpoint;
        component_edges[component_offsets[component] + edge_position] = edge_ids[index];
        for (endpoint = 0U; endpoint < 2U; ++endpoint)
        {
            const henka_authoring_vertex_id vertex_id = edge->vertices[endpoint];
            size_t vertex_position;
            for (vertex_position = 0U;
                 vertex_position < vertex_counts[component]; ++vertex_position)
            {
                if (component_vertices[vertex_offsets[component] + vertex_position] == vertex_id)
                {
                    ++vertex_degrees[vertex_offsets[component] + vertex_position];
                    break;
                }
            }
            if (vertex_position == vertex_counts[component])
            {
                const size_t capacity = component_sizes[component] * 2U;
                if (vertex_counts[component] >= capacity)
                {
                    result = HENKA_ERROR_LIMIT;
                    goto cleanup;
                }
                component_vertices[vertex_offsets[component] + vertex_position] = vertex_id;
                vertex_degrees[vertex_offsets[component] + vertex_position] = 1U;
                ++vertex_counts[component];
            }
        }
    }
    for (index = 0U; index < component_count; ++index)
    {
        size_t vertex_position;
        if (vertex_counts[index] != component_sizes[index])
        {
            goto cleanup;
        }
        for (vertex_position = 0U; vertex_position < vertex_counts[index]; ++vertex_position)
        {
            if (vertex_degrees[vertex_offsets[index] + vertex_position] != 2U)
            {
                goto cleanup;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < component_count; ++index)
    {
        result = henka_authoring_mesh_fill_boundary_loop(
            candidate,
            &component_edges[component_offsets[index]],
            component_sizes[index],
            &out_face_ids[index],
            NULL);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_face_count = component_count;
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_face_id = out_face_ids[0U];
        }
    }

cleanup:
    if (result != HENKA_SUCCESS && out_face_ids != NULL)
    {
        for (index = 0U; index < out_face_capacity; ++index)
        {
            out_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(component_labels);
    henka_free(component_sizes);
    henka_free(component_offsets);
    henka_free(component_positions);
    henka_free(vertex_offsets);
    henka_free(vertex_counts);
    henka_free(vertex_degrees);
    henka_free(component_edges);
    henka_free(component_vertices);
    return result;
}

henka_result henka_authoring_mesh_delete_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_edge* edge;
    henka_authoring_face_id incident_faces[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    size_t incident_count;
    size_t index;
    henka_result result;

    modeling_report_reset(out_report);
    if (mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (edge == NULL || edge->face_count == 0U || edge->face_count > 2U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    incident_count = edge->face_count;
    for (index = 0U; index < incident_count; ++index)
    {
        if (edge->faces[index] == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_get_face(mesh, edge->faces[index]) == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        incident_faces[index] = edge->faces[index];
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.faces <= incident_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < incident_count; ++index)
    {
        result = henka_authoring_mesh_remove_face(candidate, incident_faces[index]);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         henka_authoring_mesh_get_counts(candidate).faces == 0U ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_delete_face_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    henka_authoring_face_id* incident_faces = NULL;
    henka_authoring_vertex_id* selected_vertices = NULL;
    size_t incident_capacity;
    size_t incident_bytes;
    size_t incident_count = 0U;
    size_t selected_vertex_count = 0U;
    size_t selected_vertex_bytes;
    size_t index;
    size_t face_index;
    henka_result result;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(edge_count, 2U, &incident_capacity) ||
        !henka_checked_size_multiply(
            incident_capacity, sizeof(*incident_faces), &incident_bytes) ||
        !henka_checked_size_multiply(
            incident_capacity, sizeof(*selected_vertices), &selected_vertex_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    incident_faces = (henka_authoring_face_id*)henka_malloc(incident_bytes);
    selected_vertices = (henka_authoring_vertex_id*)henka_malloc(selected_vertex_bytes);
    if (incident_faces == NULL || selected_vertices == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        if (edge == NULL || edge->face_count == 0U || edge->face_count > 2U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        selected_vertices[selected_vertex_count++] = edge->vertices[0];
        selected_vertices[selected_vertex_count++] = edge->vertices[1];
        for (face_index = 0U; face_index < edge->face_count; ++face_index)
        {
            const henka_authoring_face_id face_id = edge->faces[face_index];
            if (face_id == HENKA_AUTHORING_INVALID_ID ||
                henka_authoring_mesh_get_face(mesh, face_id) == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            incident_faces[incident_count++] = face_id;
        }
    }
    qsort(selected_vertices, selected_vertex_count, sizeof(*selected_vertices),
        modeling_vertex_id_compare);
    for (index = 1U; index < selected_vertex_count; ++index)
    {
        if (selected_vertices[index - 1U] == selected_vertices[index])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    qsort(incident_faces, incident_count, sizeof(*incident_faces),
        modeling_vertex_id_compare);
    for (index = 1U; index < incident_count; ++index)
    {
        if (incident_faces[index - 1U] == incident_faces[index])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    if (incident_count == 0U)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.faces <= incident_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < incident_count; ++index)
    {
        result = henka_authoring_mesh_remove_face(candidate, incident_faces[index]);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         henka_authoring_mesh_get_counts(candidate).faces == 0U ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(selected_vertices);
    henka_free(incident_faces);
    return result;
}

henka_result henka_authoring_mesh_delete_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    size_t other_index;
    henka_result result;

    modeling_report_reset(out_report);
    if (mesh == NULL || face_ids == NULL || face_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (face_count > henka_authoring_mesh_get_desc(mesh).max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (face_count >= before.faces)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < face_count; ++index)
    {
        if (henka_authoring_mesh_get_face(mesh, face_ids[index]) == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            if (face_ids[other_index] == face_ids[index])
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < face_count; ++index)
    {
        result = henka_authoring_mesh_remove_face(candidate, face_ids[index]);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         henka_authoring_mesh_get_counts(candidate).faces == 0U ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL) out_report->primary_face_id = face_ids[0];
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_delete_loose_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_vertex_id* selected_vertices = NULL;
    size_t selected_vertex_count;
    size_t selected_vertex_bytes;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(edge_count, 2U, &selected_vertex_count) ||
        !henka_checked_size_multiply(
            selected_vertex_count, sizeof(*selected_vertices), &selected_vertex_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    selected_vertices = henka_malloc(selected_vertex_bytes);
    if (selected_vertices == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        if (edge == NULL || edge->face_count != 0U ||
            edge->vertices[0] == edge->vertices[1])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (henka_authoring_mesh_get_vertex(mesh, edge->vertices[0]) == NULL ||
            henka_authoring_mesh_get_vertex(mesh, edge->vertices[1]) == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        selected_vertices[index * 2U] = edge->vertices[0];
        selected_vertices[index * 2U + 1U] = edge->vertices[1];
    }
    qsort(selected_vertices, selected_vertex_count, sizeof(*selected_vertices),
        modeling_vertex_id_compare);
    for (index = 1U; index < selected_vertex_count; ++index)
    {
        if (selected_vertices[index - 1U] == selected_vertices[index])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < edge_count; ++index)
    {
        result = henka_authoring_mesh_remove_edge(candidate, edge_ids[index]);
    }
    if (result == HENKA_SUCCESS && !henka_authoring_mesh_validate(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(selected_vertices);
    return result;
}

static size_t modeling_vertex_incident_face_count(
    const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id vertex_id)
{
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh)
        : (henka_authoring_mesh_desc){0};
    size_t count = 0U;
    size_t face_slot;
    if (mesh == NULL) return 0U;
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(mesh, face_id);
        if (face != NULL && modeling_face_contains_vertex(face, vertex_id, NULL)) ++count;
    }
    return count;
}

static henka_authoring_edge_id modeling_find_edge_between_vertices(
    const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id first_vertex_id,
    henka_authoring_vertex_id second_vertex_id)
{
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh)
        : (henka_authoring_mesh_desc){0};
    size_t edge_slot;
    if (mesh == NULL) return HENKA_AUTHORING_INVALID_ID;
    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_edge_id_at(mesh, edge_slot, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        if (edge != NULL &&
            ((edge->vertices[0] == first_vertex_id && edge->vertices[1] == second_vertex_id) ||
             (edge->vertices[0] == second_vertex_id && edge->vertices[1] == first_vertex_id)))
        {
            return edge_id;
        }
    }
    return HENKA_AUTHORING_INVALID_ID;
}

typedef struct modeling_edge_slide_vertex
{
    henka_authoring_vertex_id id;
    henka_authoring_vertex_id side_a;
    henka_authoring_vertex_id side_b;
    size_t selected_degree;
    bool has_side_a;
    bool has_side_b;
} modeling_edge_slide_vertex;

static size_t modeling_edge_slide_vertex_index(
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    henka_authoring_vertex_id vertex_id)
{
    size_t first = 0U;
    size_t last = vertex_count;
    while (first < last)
    {
        const size_t middle = first + (last - first) / 2U;
        if (vertex_ids[middle] < vertex_id)
        {
            first = middle + 1U;
        }
        else if (vertex_ids[middle] > vertex_id)
        {
            last = middle;
        }
        else
        {
            return middle;
        }
    }
    return SIZE_MAX;
}

static bool modeling_edge_slide_assign_side(
    modeling_edge_slide_vertex* vertex,
    bool side_a,
    henka_authoring_vertex_id side_id)
{
    henka_authoring_vertex_id* destination;
    bool* present;
    if (vertex == NULL || side_id == vertex->id)
    {
        return false;
    }
    destination = side_a ? &vertex->side_a : &vertex->side_b;
    present = side_a ? &vertex->has_side_a : &vertex->has_side_b;
    if (*present)
    {
        return *destination == side_id;
    }
    if ((side_a && vertex->has_side_b && vertex->side_b == side_id) ||
        (!side_a && vertex->has_side_a && vertex->side_a == side_id))
    {
        return false;
    }
    *destination = side_id;
    *present = true;
    return true;
}

static bool modeling_edge_slide_faces_share_uv(
    const henka_authoring_face* first,
    size_t first_corner,
    const henka_authoring_face* second,
    size_t second_corner)
{
    return first != NULL && second != NULL && first->corner_count == 4U &&
        second->corner_count == 4U &&
        first->vertices[first_corner] ==
            second->vertices[(second_corner + 1U) % 4U] &&
        first->vertices[(first_corner + 1U) % 4U] ==
            second->vertices[second_corner] &&
        modeling_uv_near(
            first->uvs[first_corner],
            second->uvs[(second_corner + 1U) % 4U]) &&
        modeling_uv_near(
            first->uvs[(first_corner + 1U) % 4U],
            second->uvs[second_corner]);
}

henka_result henka_authoring_mesh_slide_edge_loop(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float factor,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_edge_id* sorted_edges = NULL;
    henka_authoring_vertex_id* raw_vertices = NULL;
    modeling_edge_slide_vertex* vertices = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    size_t vertex_count = 0U;
    size_t bytes;
    size_t index;
    size_t endpoint_count = 0U;
    size_t endpoint_vertices = 0U;
    size_t usable_vertex_count = 0U;
    size_t ordered_edge_count = 0U;
    bool ordered_closed = false;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        !isfinite(factor) || factor <= -1.0f || factor >= 1.0f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges ||
        !henka_checked_size_multiply(edge_count, sizeof(*sorted_edges), &bytes) ||
        !henka_checked_size_multiply(edge_count, 2U, &endpoint_vertices) ||
        !henka_checked_size_multiply(
            endpoint_vertices, sizeof(*raw_vertices), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    sorted_edges = (henka_authoring_edge_id*)henka_malloc(
        edge_count * sizeof(*sorted_edges));
    raw_vertices = (henka_authoring_vertex_id*)henka_malloc(bytes);
    if (sorted_edges == NULL || raw_vertices == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    result = henka_authoring_topology_order_edge_loop(
        mesh, edge_ids, edge_count, sorted_edges, edge_count,
        &ordered_edge_count, &ordered_closed);
    if (result != HENKA_SUCCESS || ordered_edge_count != edge_count)
    {
        result = result == HENKA_SUCCESS ? HENKA_ERROR_INVALID_ARGUMENT : result;
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, sorted_edges[index]);
        if (edge == NULL || edge->face_count != 2U || edge->hard ||
            (index > 0U && sorted_edges[index - 1U] == sorted_edges[index]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        raw_vertices[endpoint_count++] = edge->vertices[0];
        raw_vertices[endpoint_count++] = edge->vertices[1];
    }
    qsort(raw_vertices, endpoint_count, sizeof(*raw_vertices), modeling_vertex_id_compare);
    for (index = 0U; index < endpoint_count; ++index)
    {
        if (vertex_count == 0U || raw_vertices[index] != raw_vertices[vertex_count - 1U])
        {
            raw_vertices[vertex_count++] = raw_vertices[index];
        }
    }
    if (vertex_count == 0U ||
        !henka_checked_size_multiply(vertex_count, sizeof(*vertices), &bytes))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    vertices = (modeling_edge_slide_vertex*)henka_calloc(1U, bytes);
    if (vertices == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        vertices[index].id = raw_vertices[index];
        vertices[index].side_a = HENKA_AUTHORING_INVALID_ID;
        vertices[index].side_b = HENKA_AUTHORING_INVALID_ID;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, sorted_edges[index]);
        const henka_authoring_face* first_face;
        const henka_authoring_face* second_face;
        const henka_authoring_face* ordered_faces[2];
        size_t edge_corners[2] = {SIZE_MAX, SIZE_MAX};
        size_t endpoint_index;
        size_t side_index;
        if (edge == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        ordered_faces[0] = henka_authoring_mesh_get_face(
            mesh, edge->faces[0] < edge->faces[1] ? edge->faces[0] : edge->faces[1]);
        ordered_faces[1] = henka_authoring_mesh_get_face(
            mesh, edge->faces[0] < edge->faces[1] ? edge->faces[1] : edge->faces[0]);
        first_face = ordered_faces[0];
        second_face = ordered_faces[1];
        if (first_face == NULL || second_face == NULL ||
            !modeling_face_contains_edge(first_face, edge->id, &edge_corners[0]) ||
            !modeling_face_contains_edge(second_face, edge->id, &edge_corners[1]) ||
            first_face->material_region != second_face->material_region ||
            first_face->smooth != second_face->smooth ||
            !modeling_edge_slide_faces_share_uv(
                first_face, edge_corners[0], second_face, edge_corners[1]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (side_index = 0U; side_index < 2U; ++side_index)
        {
            const bool side_a = side_index == 0U;
            const henka_authoring_face* face = side_a ? first_face : second_face;
            const size_t corner = side_a ? edge_corners[0] : edge_corners[1];
            for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
            {
                const henka_authoring_vertex_id endpoint = edge->vertices[endpoint_index];
                const henka_authoring_vertex_id side_vertex =
                    face->vertices[corner] == endpoint
                        ? face->vertices[(corner + 3U) % 4U]
                        : face->vertices[(corner + 2U) % 4U];
                const size_t vertex_index = modeling_edge_slide_vertex_index(
                    raw_vertices, vertex_count, endpoint);
                if (vertex_index == SIZE_MAX ||
                    !modeling_edge_slide_assign_side(
                        &vertices[vertex_index], side_a, side_vertex))
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                if (side_index == 1U)
                {
                    ++vertices[vertex_index].selected_degree;
                }
            }
        }
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        if (vertices[index].selected_degree == 0U ||
            vertices[index].selected_degree > 2U ||
            !vertices[index].has_side_a || !vertices[index].has_side_b ||
            modeling_edge_slide_vertex_index(
                raw_vertices, vertex_count, vertices[index].side_a) != SIZE_MAX ||
            modeling_edge_slide_vertex_index(
                raw_vertices, vertex_count, vertices[index].side_b) != SIZE_MAX)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        ++usable_vertex_count;
    }
    if (usable_vertex_count < 2U)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    {
        size_t open_endpoints = 0U;
        for (index = 0U; index < vertex_count; ++index)
        {
            if (vertices[index].selected_degree == 1U) ++open_endpoints;
        }
        if ((ordered_closed && open_endpoints != 0U) ||
            (!ordered_closed && open_endpoints != 2U))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (index = 0U; index < vertex_count; ++index)
    {
        const henka_authoring_vertex* current =
            henka_authoring_mesh_get_vertex(mesh, vertices[index].id);
        const henka_authoring_vertex* side = henka_authoring_mesh_get_vertex(
            mesh, factor >= 0.0f ? vertices[index].side_b : vertices[index].side_a);
        const henka_vec3 delta = side != NULL && current != NULL
            ? henka_vec3_subtract(side->position, current->position)
            : (henka_vec3){0.0f, 0.0f, 0.0f};
        const henka_vec3 position = current != NULL
            ? henka_vec3_add(
                current->position,
                henka_vec3_scale(delta, fabsf(factor)))
            : (henka_vec3){0.0f, 0.0f, 0.0f};
        if (current == NULL || side == NULL || !modeling_finite_vec3(position))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        result = henka_authoring_mesh_set_vertex_position(
            candidate, vertices[index].id, position);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS && out_report != NULL)
    {
        out_report->changed = true;
        out_report->created_vertices = after.vertices > before.vertices
            ? after.vertices - before.vertices : 0U;
        out_report->removed_vertices = before.vertices > after.vertices
            ? before.vertices - after.vertices : 0U;
        out_report->created_edges = after.edges > before.edges
            ? after.edges - before.edges : 0U;
        out_report->removed_edges = before.edges > after.edges
            ? before.edges - after.edges : 0U;
        out_report->created_faces = after.faces > before.faces
            ? after.faces - before.faces : 0U;
        out_report->removed_faces = before.faces > after.faces
            ? before.faces - after.faces : 0U;
        out_report->primary_edge_id = sorted_edges[0];
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(vertices);
    henka_free(raw_vertices);
    henka_free(sorted_edges);
    return result;
}

henka_result henka_authoring_mesh_slide_edge_loops(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float factor,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_edge_id* component_edges = NULL;
    bool* consumed = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    size_t bytes;
    size_t seed;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        !isfinite(factor) || factor <= -1.0f || factor >= 1.0f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges ||
        !henka_checked_size_multiply(edge_count, sizeof(*component_edges), &bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    component_edges = (henka_authoring_edge_id*)henka_malloc(bytes);
    consumed = (bool*)henka_calloc(edge_count, sizeof(*consumed));
    if (component_edges == NULL || consumed == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (seed = 0U; seed < edge_count; ++seed)
    {
        size_t component_count = 0U;
        bool expanded = true;
        size_t index;

        if (consumed[seed])
        {
            continue;
        }
        if (henka_authoring_mesh_get_edge(mesh, edge_ids[seed]) == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        consumed[seed] = true;
        component_edges[component_count++] = edge_ids[seed];
        while (expanded)
        {
            expanded = false;
            for (index = 0U; index < edge_count; ++index)
            {
                const henka_authoring_edge* candidate_edge;
                size_t component_index;

                if (consumed[index])
                {
                    continue;
                }
                candidate_edge = henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
                if (candidate_edge == NULL)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                for (component_index = 0U;
                     component_index < component_count;
                     ++component_index)
                {
                    const henka_authoring_edge* component_edge =
                        henka_authoring_mesh_get_edge(
                            mesh, component_edges[component_index]);
                    if (component_edge != NULL &&
                        (candidate_edge->vertices[0] == component_edge->vertices[0] ||
                         candidate_edge->vertices[0] == component_edge->vertices[1] ||
                         candidate_edge->vertices[1] == component_edge->vertices[0] ||
                         candidate_edge->vertices[1] == component_edge->vertices[1]))
                    {
                        consumed[index] = true;
                        component_edges[component_count++] = edge_ids[index];
                        expanded = true;
                        break;
                    }
                }
            }
        }
        if (component_count == 0U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (candidate == NULL)
        {
            before = henka_authoring_mesh_get_counts(mesh);
            result = henka_authoring_mesh_clone(mesh, &candidate);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        {
            henka_authoring_modeling_report component_report = {0};
            result = henka_authoring_mesh_slide_edge_loop(
                candidate, component_edges, component_count, factor,
                &component_report);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            if (out_report != NULL &&
                out_report->primary_edge_id == HENKA_AUTHORING_INVALID_ID)
            {
                out_report->primary_edge_id = component_report.primary_edge_id;
            }
        }
    }
    if (candidate == NULL || !henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->changed = true;
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(consumed);
    henka_free(component_edges);
    return result;
}

static bool modeling_bevel_selected_edge_contains(
    const henka_authoring_vertex_id* selected_edge_endpoints,
    size_t selected_edge_count,
    henka_authoring_vertex_id first_vertex_id,
    henka_authoring_vertex_id second_vertex_id)
{
    size_t index;
    if (selected_edge_endpoints == NULL || selected_edge_count == 0U)
    {
        return false;
    }
    for (index = 0U; index < selected_edge_count; ++index)
    {
        const henka_authoring_vertex_id selected_first =
            selected_edge_endpoints[index * 2U];
        const henka_authoring_vertex_id selected_second =
            selected_edge_endpoints[index * 2U + 1U];
        if ((selected_first == first_vertex_id && selected_second == second_vertex_id) ||
            (selected_first == second_vertex_id && selected_second == first_vertex_id))
        {
            return true;
        }
    }
    return false;
}

static bool modeling_bevel_processed_face_contains(
    const henka_authoring_face_id* processed_face_ids,
    size_t processed_face_count,
    henka_authoring_face_id face_id)
{
    size_t index;
    if (processed_face_ids == NULL || processed_face_count == 0U)
    {
        return false;
    }
    for (index = 0U; index < processed_face_count; ++index)
    {
        if (processed_face_ids[index] == face_id)
        {
            return true;
        }
    }
    return false;
}

static henka_result modeling_bevel_interior_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    float width,
    const henka_authoring_vertex_id* selected_edge_endpoints,
    size_t selected_edge_count,
    const henka_authoring_face_id* processed_face_ids,
    size_t processed_face_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    const henka_authoring_edge* edge;
    const henka_authoring_face* faces[2];
    henka_authoring_face_loop_update updates[2] = {{0}};
    henka_authoring_vertex_id endpoints[2];
    henka_authoring_vertex_id cut_vertices[2][2] = {{
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID}, {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID}};
    henka_vec2 cut_uvs[2][2];
    henka_vec3 cut_positions[2][2];
    henka_authoring_vertex_id updated_vertices[2][4];
    henka_vec2 updated_uvs[2][4];
    henka_authoring_vertex_id bevel_vertices[4];
    henka_vec2 bevel_uvs[4];
    henka_authoring_face_id bevel_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t edge_corners[2] = {SIZE_MAX, SIZE_MAX};
    size_t face_index;
    size_t corner;
    size_t endpoint_index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || !isfinite(width) || width <= 0.0f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (edge == NULL || edge->face_count != 2U || edge->hard ||
        edge->vertices[0] == edge->vertices[1])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    faces[0] = henka_authoring_mesh_get_face(mesh, edge->faces[0]);
    faces[1] = henka_authoring_mesh_get_face(mesh, edge->faces[1]);
    if (faces[0] == NULL || faces[1] == NULL || faces[0]->corner_count != 4U ||
        faces[1]->corner_count != 4U ||
        faces[0]->material_region != faces[1]->material_region ||
        faces[0]->smooth != faces[1]->smooth ||
        !modeling_face_contains_edge(faces[0], edge_id, &edge_corners[0]) ||
        !modeling_face_contains_edge(faces[1], edge_id, &edge_corners[1]))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    endpoints[0] = faces[0]->vertices[edge_corners[0]];
    endpoints[1] = faces[0]->vertices[(edge_corners[0] + 1U) % 4U];
    if (faces[1]->vertices[edge_corners[1]] != endpoints[1] ||
        faces[1]->vertices[(edge_corners[1] + 1U) % 4U] != endpoints[0] ||
        !modeling_uv_near(
            faces[0]->uvs[edge_corners[0]],
            faces[1]->uvs[(edge_corners[1] + 1U) % 4U]) ||
        !modeling_uv_near(
            faces[0]->uvs[(edge_corners[0] + 1U) % 4U],
            faces[1]->uvs[edge_corners[1]]) ||
        modeling_vertex_incident_face_count(mesh, endpoints[0]) != 2U ||
        modeling_vertex_incident_face_count(mesh, endpoints[1]) != 2U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (face_index = 0U; face_index < 2U; ++face_index)
    {
        for (corner = 0U; corner < 4U; ++corner)
        {
            const henka_authoring_edge* adjacent = henka_authoring_mesh_get_edge(
                mesh, faces[face_index]->edges[corner]);
            const bool adjacent_is_selected = adjacent != NULL &&
                modeling_bevel_selected_edge_contains(
                    selected_edge_endpoints, selected_edge_count,
                    adjacent->vertices[0], adjacent->vertices[1]);
            const bool adjacent_is_processed = adjacent != NULL &&
                ((adjacent->face_count > 0U && modeling_bevel_processed_face_contains(
                    processed_face_ids, processed_face_count, adjacent->faces[0])) ||
                 (adjacent->face_count > 1U && modeling_bevel_processed_face_contains(
                    processed_face_ids, processed_face_count, adjacent->faces[1])));
            if (adjacent == NULL || (corner != edge_corners[face_index] &&
                (adjacent->face_count != 1U || adjacent->faces[0] != faces[face_index]->id) &&
                !adjacent_is_selected && !adjacent_is_processed))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    for (face_index = 0U; face_index < 2U; ++face_index)
    {
        for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
        {
            const size_t endpoint_corner = endpoint_index == 0U
                ? (face_index == 0U ? edge_corners[0] : (edge_corners[1] + 1U) % 4U)
                : (face_index == 0U ? (edge_corners[0] + 1U) % 4U : edge_corners[1]);
            const bool edge_start = endpoint_corner == edge_corners[face_index];
            const size_t neighbor_corner = edge_start
                ? (endpoint_corner + 3U) % 4U
                : (endpoint_corner + 1U) % 4U;
            const henka_authoring_vertex* endpoint = henka_authoring_mesh_get_vertex(
                mesh, endpoints[endpoint_index]);
            const henka_authoring_vertex* neighbor = henka_authoring_mesh_get_vertex(
                mesh, faces[face_index]->vertices[neighbor_corner]);
            const henka_vec3 delta = endpoint != NULL && neighbor != NULL
                ? henka_vec3_subtract(neighbor->position, endpoint->position)
                : (henka_vec3){0.0f, 0.0f, 0.0f};
            const float length = henka_vec3_length(delta);
            if (endpoint == NULL || neighbor == NULL || !isfinite(length) ||
                length <= 1.0e-7f || !(width < length - 1.0e-5f))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            cut_positions[face_index][endpoint_index] = henka_vec3_add(
                endpoint->position, henka_vec3_scale(delta, width / length));
            cut_uvs[face_index][endpoint_index] = (henka_vec2){
                faces[face_index]->uvs[endpoint_corner].x +
                    (faces[face_index]->uvs[neighbor_corner].x -
                        faces[face_index]->uvs[endpoint_corner].x) * (width / length),
                faces[face_index]->uvs[endpoint_corner].y +
                    (faces[face_index]->uvs[neighbor_corner].y -
                        faces[face_index]->uvs[endpoint_corner].y) * (width / length)};
            if (!isfinite(cut_positions[face_index][endpoint_index].x) ||
                !isfinite(cut_positions[face_index][endpoint_index].y) ||
                !isfinite(cut_positions[face_index][endpoint_index].z) ||
                !isfinite(cut_uvs[face_index][endpoint_index].x) ||
                !isfinite(cut_uvs[face_index][endpoint_index].y))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
        if (desc.max_vertices < before.vertices || desc.max_faces < before.faces ||
            desc.max_vertices - before.vertices < 4U || desc.max_faces == before.faces)
        {
            return HENKA_ERROR_LIMIT;
        }
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (face_index = 0U; face_index < 2U; ++face_index)
    {
        for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
        {
            const henka_authoring_vertex* endpoint = henka_authoring_mesh_get_vertex(
                mesh, endpoints[endpoint_index]);
            result = henka_authoring_mesh_add_vertex(
                candidate, cut_positions[face_index][endpoint_index],
                cut_uvs[face_index][endpoint_index], endpoint->material_region,
                &cut_vertices[face_index][endpoint_index]);
            if (result != HENKA_SUCCESS) goto cleanup;
        }
        memcpy(updated_vertices[face_index], faces[face_index]->vertices,
            4U * sizeof(*updated_vertices[face_index]));
        memcpy(updated_uvs[face_index], faces[face_index]->uvs,
            4U * sizeof(*updated_uvs[face_index]));
        for (corner = 0U; corner < 4U; ++corner)
        {
            if (updated_vertices[face_index][corner] == endpoints[0])
            {
                updated_vertices[face_index][corner] = cut_vertices[face_index][0];
                updated_uvs[face_index][corner] = cut_uvs[face_index][0];
            }
            else if (updated_vertices[face_index][corner] == endpoints[1])
            {
                updated_vertices[face_index][corner] = cut_vertices[face_index][1];
                updated_uvs[face_index][corner] = cut_uvs[face_index][1];
            }
        }
        updates[face_index].face_id = faces[face_index]->id;
        updates[face_index].vertices = updated_vertices[face_index];
        updates[face_index].uvs = updated_uvs[face_index];
        updates[face_index].corner_count = 4U;
        updates[face_index].material_region = faces[face_index]->material_region;
        updates[face_index].smooth = faces[face_index]->smooth;
    }
    result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, updates, 2U);
    if (result != HENKA_SUCCESS) goto cleanup;
    bevel_vertices[0] = cut_vertices[0][0];
    bevel_vertices[1] = cut_vertices[0][1];
    bevel_vertices[2] = cut_vertices[1][1];
    bevel_vertices[3] = cut_vertices[1][0];
    bevel_uvs[0] = cut_uvs[0][0];
    bevel_uvs[1] = cut_uvs[0][1];
    bevel_uvs[2] = cut_uvs[1][1];
    bevel_uvs[3] = cut_uvs[1][0];
    result = henka_authoring_mesh_add_face(
        candidate, bevel_vertices, 4U, faces[0]->material_region,
        faces[0]->smooth, &bevel_face_id);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (corner = 0U; corner < 4U; ++corner)
    {
        result = henka_authoring_mesh_set_face_corner_uv(
            candidate, bevel_face_id, corner, bevel_uvs[corner]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
    {
        result = henka_authoring_mesh_remove_vertex(candidate, endpoints[endpoint_index]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_face_id = bevel_face_id;
            out_report->primary_edge_id = modeling_find_edge_between_vertices(
                mesh, cut_vertices[0][0], cut_vertices[0][1]);
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_bevel_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    float width,
    henka_authoring_modeling_report* out_report)
{
    return henka_authoring_mesh_bevel_edges(mesh, &edge_id, 1U, width, out_report);
}

typedef struct modeling_boundary_bevel_cut
{
    henka_authoring_edge_id edge_id;
    henka_authoring_vertex_id start_vertex;
    henka_authoring_vertex_id end_vertex;
    henka_authoring_vertex_id cut_start;
    henka_authoring_vertex_id cut_end;
    size_t start_corner;
    size_t end_corner;
    henka_vec3 cut_start_position;
    henka_vec3 cut_end_position;
    henka_vec2 cut_start_uv;
    henka_vec2 cut_end_uv;
    uint32_t start_material_region;
    uint32_t end_material_region;
} modeling_boundary_bevel_cut;

typedef struct modeling_boundary_bevel_selection
{
    henka_authoring_edge_id edge_id;
    size_t input_index;
} modeling_boundary_bevel_selection;

static int modeling_boundary_bevel_selection_compare(
    const void* first_value,
    const void* second_value)
{
    const modeling_boundary_bevel_selection* first =
        (const modeling_boundary_bevel_selection*)first_value;
    const modeling_boundary_bevel_selection* second =
        (const modeling_boundary_bevel_selection*)second_value;
    if (first->edge_id < second->edge_id) return -1;
    if (first->edge_id > second->edge_id) return 1;
    if (first->input_index < second->input_index) return -1;
    if (first->input_index > second->input_index) return 1;
    return 0;
}

static bool modeling_boundary_bevel_selection_find(
    const modeling_boundary_bevel_selection* selections,
    size_t selection_count,
    henka_authoring_edge_id edge_id,
    size_t* out_input_index)
{
    size_t low = 0U;
    size_t high = selection_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2U;
        if (selections[middle].edge_id < edge_id)
        {
            low = middle + 1U;
        }
        else
        {
            high = middle;
        }
    }
    if (low >= selection_count || selections[low].edge_id != edge_id)
    {
        return false;
    }
    if (out_input_index != NULL)
    {
        *out_input_index = selections[low].input_index;
    }
    return true;
}

static henka_result modeling_bevel_boundary_edges_in_place(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_face_id source_face_id,
    float width,
    henka_authoring_face_id* out_face_id,
    henka_authoring_edge_id* out_edge_id)
{
    modeling_boundary_bevel_cut* cuts = NULL;
    modeling_boundary_bevel_selection* selections = NULL;
    henka_authoring_vertex_id* source_vertices = NULL;
    henka_authoring_edge_id* source_edges = NULL;
    henka_vec2* source_uvs = NULL;
    henka_authoring_vertex_id* updated_vertices = NULL;
    henka_vec2* updated_uvs = NULL;
    size_t* incoming = NULL;
    size_t* outgoing = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    const henka_authoring_face* source_face;
    size_t source_corner_count;
    size_t updated_count = 0U;
    size_t cap_face_count = 0U;
    size_t required_vertices = 0U;
    size_t required_edges = 0U;
    size_t required_faces = 0U;
    size_t cut_bytes = 0U;
    size_t selection_bytes = 0U;
    size_t source_vertex_bytes = 0U;
    size_t source_edge_bytes = 0U;
    size_t source_uv_bytes = 0U;
    size_t corner_map_bytes = 0U;
    size_t updated_vertex_bytes = 0U;
    size_t updated_uv_bytes = 0U;
    size_t found_count = 0U;
    size_t index;
    size_t corner;
    uint32_t source_material_region;
    bool source_smooth;
    henka_authoring_face_id first_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id first_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_face_id != NULL) *out_face_id = HENKA_AUTHORING_INVALID_ID;
    if (out_edge_id != NULL) *out_edge_id = HENKA_AUTHORING_INVALID_ID;
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        !isfinite(width) || width <= 0.0f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    source_face = henka_authoring_mesh_get_face(mesh, source_face_id);
    if (source_face == NULL || !source_face->active ||
        source_face->corner_count < 3U ||
        source_face->corner_count > desc.max_face_corners ||
        edge_count > source_face->corner_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_corner_count = source_face->corner_count;

    if (!henka_checked_size_multiply(edge_count, sizeof(*cuts), &cut_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*selections), &selection_bytes) ||
        !henka_checked_size_multiply(
            source_corner_count, sizeof(*source_vertices), &source_vertex_bytes) ||
        !henka_checked_size_multiply(
            source_corner_count, sizeof(*source_edges), &source_edge_bytes) ||
        !henka_checked_size_multiply(
            source_corner_count, sizeof(*source_uvs), &source_uv_bytes) ||
        !henka_checked_size_multiply(
            source_corner_count, sizeof(*incoming), &corner_map_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }

    cuts = (modeling_boundary_bevel_cut*)henka_malloc(cut_bytes);
    selections = (modeling_boundary_bevel_selection*)henka_malloc(selection_bytes);
    source_vertices = (henka_authoring_vertex_id*)henka_malloc(source_vertex_bytes);
    source_edges = (henka_authoring_edge_id*)henka_malloc(source_edge_bytes);
    source_uvs = (henka_vec2*)henka_malloc(source_uv_bytes);
    incoming = (size_t*)henka_malloc(corner_map_bytes);
    outgoing = (size_t*)henka_malloc(corner_map_bytes);
    if (cuts == NULL || selections == NULL || source_vertices == NULL ||
        source_edges == NULL || source_uvs == NULL ||
        incoming == NULL || outgoing == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    source_material_region = source_face->material_region;
    source_smooth = source_face->smooth;
    memcpy(source_vertices, source_face->vertices, source_vertex_bytes);
    memcpy(source_edges, source_face->edges, source_edge_bytes);
    memcpy(source_uvs, source_face->uvs, source_uv_bytes);
    for (corner = 0U; corner < source_corner_count; ++corner)
    {
        incoming[corner] = SIZE_MAX;
        outgoing[corner] = SIZE_MAX;
    }

    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        if (edge == NULL || edge->face_count != 1U ||
            edge->faces[0] != source_face_id ||
            edge->vertices[0] == edge->vertices[1])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        selections[index].edge_id = edge->id;
        selections[index].input_index = index;
        cuts[index].edge_id = edge->id;
        cuts[index].cut_start = HENKA_AUTHORING_INVALID_ID;
        cuts[index].cut_end = HENKA_AUTHORING_INVALID_ID;
        cuts[index].start_corner = SIZE_MAX;
        cuts[index].end_corner = SIZE_MAX;
    }

    qsort(selections, edge_count, sizeof(*selections),
        modeling_boundary_bevel_selection_compare);
    for (index = 1U; index < edge_count; ++index)
    {
        if (selections[index - 1U].edge_id == selections[index].edge_id)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    for (corner = 0U; corner < source_corner_count; ++corner)
    {
        size_t input_index = SIZE_MAX;
        if (modeling_boundary_bevel_selection_find(
                selections, edge_count, source_edges[corner], &input_index))
        {
            modeling_boundary_bevel_cut* cut = &cuts[input_index];
            const size_t start_corner = corner;
            const size_t end_corner = (corner + 1U) % source_corner_count;
            const size_t previous_corner =
                (start_corner + source_corner_count - 1U) % source_corner_count;
            const size_t next_corner = (end_corner + 1U) % source_corner_count;
            const henka_authoring_vertex* start_vertex =
                henka_authoring_mesh_get_vertex(mesh, source_vertices[start_corner]);
            const henka_authoring_vertex* end_vertex =
                henka_authoring_mesh_get_vertex(mesh, source_vertices[end_corner]);
            const henka_authoring_vertex* previous_vertex =
                henka_authoring_mesh_get_vertex(mesh, source_vertices[previous_corner]);
            const henka_authoring_vertex* next_vertex =
                henka_authoring_mesh_get_vertex(mesh, source_vertices[next_corner]);
            const float start_length = start_vertex != NULL && previous_vertex != NULL
                ? henka_vec3_length(henka_vec3_subtract(
                    previous_vertex->position, start_vertex->position)) : 0.0f;
            const float end_length = end_vertex != NULL && next_vertex != NULL
                ? henka_vec3_length(henka_vec3_subtract(
                    next_vertex->position, end_vertex->position)) : 0.0f;
            float start_factor;
            float end_factor;

            if (outgoing[start_corner] != SIZE_MAX ||
                incoming[end_corner] != SIZE_MAX ||
                start_vertex == NULL || end_vertex == NULL ||
                previous_vertex == NULL || next_vertex == NULL ||
                !isfinite(start_length) || !isfinite(end_length) ||
                start_length <= 1.0e-7f || end_length <= 1.0e-7f ||
                !(width < start_length - 1.0e-5f) ||
                !(width < end_length - 1.0e-5f))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }

            start_factor = width / start_length;
            end_factor = width / end_length;
            cut->start_vertex = source_vertices[start_corner];
            cut->end_vertex = source_vertices[end_corner];
            cut->start_corner = start_corner;
            cut->end_corner = end_corner;
            cut->start_material_region = start_vertex->material_region;
            cut->end_material_region = end_vertex->material_region;
            cut->cut_start_position = henka_vec3_add(
                start_vertex->position,
                henka_vec3_scale(
                    henka_vec3_subtract(
                        previous_vertex->position, start_vertex->position),
                    start_factor));
            cut->cut_end_position = henka_vec3_add(
                end_vertex->position,
                henka_vec3_scale(
                    henka_vec3_subtract(next_vertex->position, end_vertex->position),
                    end_factor));
            cut->cut_start_uv = (henka_vec2){
                source_uvs[start_corner].x +
                    (source_uvs[previous_corner].x - source_uvs[start_corner].x) *
                        start_factor,
                source_uvs[start_corner].y +
                    (source_uvs[previous_corner].y - source_uvs[start_corner].y) *
                        start_factor};
            cut->cut_end_uv = (henka_vec2){
                source_uvs[end_corner].x +
                    (source_uvs[next_corner].x - source_uvs[end_corner].x) *
                        end_factor,
                source_uvs[end_corner].y +
                    (source_uvs[next_corner].y - source_uvs[end_corner].y) *
                        end_factor};
            if (!modeling_finite_vec3(cut->cut_start_position) ||
                !modeling_finite_vec3(cut->cut_end_position) ||
                !isfinite(cut->cut_start_uv.x) || !isfinite(cut->cut_start_uv.y) ||
                !isfinite(cut->cut_end_uv.x) || !isfinite(cut->cut_end_uv.y))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            outgoing[start_corner] = input_index;
            incoming[end_corner] = input_index;
            ++found_count;
        }
    }
    if (found_count != edge_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    for (corner = 0U; corner < source_corner_count; ++corner)
    {
        size_t added = 0U;
        if (incoming[corner] != SIZE_MAX) ++added;
        if (outgoing[corner] != SIZE_MAX) ++added;
        if (incoming[corner] == SIZE_MAX && outgoing[corner] == SIZE_MAX) ++added;
        if (updated_count > SIZE_MAX - added)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        updated_count += added;
        if (incoming[corner] != SIZE_MAX && outgoing[corner] != SIZE_MAX)
        {
            ++cap_face_count;
        }
    }
    if (updated_count < 3U || updated_count > desc.max_face_corners ||
        !henka_checked_size_multiply(
            updated_count, sizeof(*updated_vertices), &updated_vertex_bytes) ||
        !henka_checked_size_multiply(
            updated_count, sizeof(*updated_uvs), &updated_uv_bytes) ||
        !henka_checked_size_multiply(edge_count, 2U, &required_vertices) ||
        !henka_checked_size_multiply(edge_count, 3U, &required_edges) ||
        !henka_checked_size_add(edge_count, cap_face_count, &required_faces))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }

    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices > desc.max_vertices || before.edges > desc.max_edges ||
        before.faces > desc.max_faces ||
        required_vertices > desc.max_vertices - before.vertices ||
        required_edges > desc.max_edges - before.edges ||
        required_faces > desc.max_faces - before.faces)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }

    updated_vertices = (henka_authoring_vertex_id*)henka_malloc(updated_vertex_bytes);
    updated_uvs = (henka_vec2*)henka_malloc(updated_uv_bytes);
    if (updated_vertices == NULL || updated_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    for (index = 0U; index < edge_count; ++index)
    {
        result = henka_authoring_mesh_add_vertex(
            mesh, cuts[index].cut_start_position, cuts[index].cut_start_uv,
            cuts[index].start_material_region, &cuts[index].cut_start);
        if (result != HENKA_SUCCESS) goto cleanup;
        result = henka_authoring_mesh_add_vertex(
            mesh, cuts[index].cut_end_position, cuts[index].cut_end_uv,
            cuts[index].end_material_region, &cuts[index].cut_end);
        if (result != HENKA_SUCCESS) goto cleanup;
    }

    {
        size_t write = 0U;
        for (corner = 0U; corner < source_corner_count; ++corner)
        {
            if (incoming[corner] != SIZE_MAX)
            {
                updated_vertices[write] = cuts[incoming[corner]].cut_end;
                updated_uvs[write++] = cuts[incoming[corner]].cut_end_uv;
            }
            if (outgoing[corner] != SIZE_MAX)
            {
                updated_vertices[write] = cuts[outgoing[corner]].cut_start;
                updated_uvs[write++] = cuts[outgoing[corner]].cut_start_uv;
            }
            if (incoming[corner] == SIZE_MAX && outgoing[corner] == SIZE_MAX)
            {
                updated_vertices[write] = source_vertices[corner];
                updated_uvs[write++] = source_uvs[corner];
            }
        }
        if (write != updated_count)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    {
        henka_authoring_face_loop_update update = {0};
        update.face_id = source_face_id;
        update.vertices = updated_vertices;
        update.uvs = updated_uvs;
        update.corner_count = updated_count;
        update.material_region = source_material_region;
        update.smooth = source_smooth;
        result = henka_authoring_mesh_apply_face_loop_updates_internal(mesh, &update, 1U);
        if (result != HENKA_SUCCESS) goto cleanup;
    }

    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_vertex_id vertices[4] = {
            cuts[index].start_vertex, cuts[index].end_vertex,
            cuts[index].cut_end, cuts[index].cut_start};
        const henka_vec2 uvs[4] = {
            source_uvs[cuts[index].start_corner],
            source_uvs[cuts[index].end_corner],
            cuts[index].cut_end_uv,
            cuts[index].cut_start_uv};
        henka_authoring_face_id bevel_face_id = HENKA_AUTHORING_INVALID_ID;
        size_t uv_corner;
        result = henka_authoring_mesh_add_face(
            mesh, vertices, 4U, source_material_region, source_smooth, &bevel_face_id);
        if (result != HENKA_SUCCESS) goto cleanup;
        for (uv_corner = 0U; uv_corner < 4U; ++uv_corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                mesh, bevel_face_id, uv_corner, uvs[uv_corner]);
            if (result != HENKA_SUCCESS) goto cleanup;
        }
        if (index == 0U)
        {
            first_face_id = bevel_face_id;
            first_edge_id = modeling_find_edge_between_vertices(
                mesh, cuts[index].cut_start, cuts[index].cut_end);
        }
    }

    for (corner = 0U; corner < source_corner_count; ++corner)
    {
        const size_t incoming_index = incoming[corner];
        const size_t outgoing_index = outgoing[corner];
        if (incoming_index != SIZE_MAX && outgoing_index != SIZE_MAX)
        {
            const henka_authoring_vertex_id vertices[3] = {
                source_vertices[corner], cuts[outgoing_index].cut_start,
                cuts[incoming_index].cut_end};
            const henka_vec2 uvs[3] = {
                source_uvs[corner], cuts[outgoing_index].cut_start_uv,
                cuts[incoming_index].cut_end_uv};
            henka_authoring_face_id cap_face_id = HENKA_AUTHORING_INVALID_ID;
            size_t uv_corner;
            result = henka_authoring_mesh_add_face(
                mesh, vertices, 3U, source_material_region, source_smooth, &cap_face_id);
            if (result != HENKA_SUCCESS) goto cleanup;
            for (uv_corner = 0U; uv_corner < 3U; ++uv_corner)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    mesh, cap_face_id, uv_corner, uvs[uv_corner]);
                if (result != HENKA_SUCCESS) goto cleanup;
            }
        }
    }

    if (!henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    if (out_face_id != NULL) *out_face_id = first_face_id;
    if (out_edge_id != NULL) *out_edge_id = first_edge_id;
    result = HENKA_SUCCESS;

cleanup:
    henka_free(updated_uvs);
    henka_free(updated_vertices);
    henka_free(outgoing);
    henka_free(incoming);
    henka_free(source_uvs);
    henka_free(source_edges);
    henka_free(source_vertices);
    henka_free(selections);
    henka_free(cuts);
    return result;
}

typedef struct modeling_branch_bevel_incidence
{
    henka_authoring_face_id face_id;
    size_t corner;
    bool starts_at_branch;
    henka_authoring_vertex_id center_cut_id;
    henka_authoring_vertex_id outer_cut_id;
    henka_vec3 center_cut_position;
    henka_vec3 outer_cut_position;
    henka_vec2 center_cut_uv;
    henka_vec2 outer_cut_uv;
} modeling_branch_bevel_incidence;

typedef struct modeling_branch_bevel_edge
{
    henka_authoring_edge_id edge_id;
    henka_authoring_vertex_id outer_vertex_id;
    modeling_branch_bevel_incidence incidences[2];
} modeling_branch_bevel_edge;

typedef struct modeling_branch_bevel_face
{
    henka_authoring_face_id face_id;
    size_t branch_corner;
    size_t outgoing_edge_index;
    size_t incoming_edge_index;
} modeling_branch_bevel_face;

static int modeling_branch_bevel_find_edge_index(
    const modeling_branch_bevel_edge* edges,
    size_t edge_count,
    henka_authoring_edge_id edge_id)
{
    size_t index;
    for (index = 0U; index < edge_count; ++index)
    {
        if (edges[index].edge_id == edge_id) return (int)index;
    }
    return -1;
}

static int modeling_branch_bevel_find_face_index(
    const modeling_branch_bevel_face* faces,
    size_t face_count,
    henka_authoring_face_id face_id)
{
    size_t index;
    for (index = 0U; index < face_count; ++index)
    {
        if (faces[index].face_id == face_id) return (int)index;
    }
    return -1;
}

static int modeling_branch_bevel_find_incidence(
    const modeling_branch_bevel_edge* edge,
    henka_authoring_face_id face_id)
{
    if (edge->incidences[0].face_id == face_id) return 0;
    if (edge->incidences[1].face_id == face_id) return 1;
    return -1;
}

static bool modeling_bevel_is_branching_interior_candidate(
    const henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_vertex_id* out_branch_vertex_id)
{
    const henka_authoring_edge* edges[3] = {NULL, NULL, NULL};
    henka_authoring_vertex_id branch_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id outer_vertex_ids[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id face_ids[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    size_t face_count = 0U;
    size_t edge_index;
    size_t other_index;

    if (out_branch_vertex_id != NULL)
    {
        *out_branch_vertex_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || edge_ids == NULL || edge_count != 3U)
    {
        return false;
    }
    for (edge_index = 0U; edge_index < 3U; ++edge_index)
    {
        edges[edge_index] = henka_authoring_mesh_get_edge(mesh, edge_ids[edge_index]);
        if (edges[edge_index] == NULL || edges[edge_index]->face_count != 2U ||
            edges[edge_index]->hard ||
            edges[edge_index]->vertices[0] == edges[edge_index]->vertices[1])
        {
            return false;
        }
    }
    for (edge_index = 0U; edge_index < 2U; ++edge_index)
    {
        const henka_authoring_vertex_id candidate = edges[0]->vertices[edge_index];
        if ((candidate == edges[1]->vertices[0] || candidate == edges[1]->vertices[1]) &&
            (candidate == edges[2]->vertices[0] || candidate == edges[2]->vertices[1]))
        {
            if (branch_vertex_id != HENKA_AUTHORING_INVALID_ID &&
                branch_vertex_id != candidate)
            {
                return false;
            }
            branch_vertex_id = candidate;
        }
    }
    if (branch_vertex_id == HENKA_AUTHORING_INVALID_ID ||
        modeling_vertex_incident_face_count(mesh, branch_vertex_id) != 3U)
    {
        return false;
    }
    for (edge_index = 0U; edge_index < 3U; ++edge_index)
    {
        outer_vertex_ids[edge_index] = edges[edge_index]->vertices[0] == branch_vertex_id
            ? edges[edge_index]->vertices[1] : edges[edge_index]->vertices[0];
        if (outer_vertex_ids[edge_index] == branch_vertex_id ||
            modeling_vertex_incident_face_count(mesh, outer_vertex_ids[edge_index]) != 2U)
        {
            return false;
        }
        for (other_index = 0U; other_index < edge_index; ++other_index)
        {
            if (outer_vertex_ids[other_index] == outer_vertex_ids[edge_index])
            {
                return false;
            }
        }
        for (other_index = 0U; other_index < 2U; ++other_index)
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                mesh, edges[edge_index]->faces[other_index]);
            size_t face_slot;
            bool seen = false;
            if (face == NULL || face->corner_count != 4U)
            {
                return false;
            }
            for (face_slot = 0U; face_slot < face_count; ++face_slot)
            {
                if (face_ids[face_slot] == face->id) seen = true;
            }
            if (!seen)
            {
                if (face_count >= 3U) return false;
                face_ids[face_count++] = face->id;
            }
        }
    }
    if (face_count != 3U)
    {
        return false;
    }
    for (edge_index = 0U; edge_index < 3U; ++edge_index)
    {
        for (other_index = 0U; other_index < edge_index; ++other_index)
        {
            const henka_authoring_edge* first = edges[edge_index];
            const henka_authoring_edge* second = edges[other_index];
            const size_t shared_face_count =
                (size_t)(first->faces[0] == second->faces[0]) +
                (size_t)(first->faces[0] == second->faces[1]) +
                (size_t)(first->faces[1] == second->faces[0]) +
                (size_t)(first->faces[1] == second->faces[1]);
            if (shared_face_count != 1U)
            {
                return false;
            }
        }
    }
    if (out_branch_vertex_id != NULL)
    {
        *out_branch_vertex_id = branch_vertex_id;
    }
    return true;
}

static henka_result modeling_bevel_branching_interior_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float width,
    henka_authoring_modeling_report* out_report)
{
    modeling_branch_bevel_edge edges[3] = {{0}};
    modeling_branch_bevel_face faces[3] = {{0}};
    henka_authoring_face_loop_update updates[3] = {{0}};
    henka_authoring_vertex_id update_vertices[3][5];
    henka_vec2 update_uvs[3][5];
    henka_authoring_vertex_id cap_vertices[6] = {HENKA_AUTHORING_INVALID_ID};
    henka_vec2 cap_uvs[6] = {{0.0f, 0.0f}};
    henka_authoring_vertex_id branch_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id outer_vertex_ids[3] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID,
        HENKA_AUTHORING_INVALID_ID};
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_vertex* branch_vertex;
    size_t face_count = 0U;
    size_t edge_index;
    size_t face_index;
    size_t corner;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count != 3U ||
        !isfinite(width) || width <= 0.0f ||
        !henka_authoring_mesh_validate(mesh) ||
        !modeling_bevel_is_branching_interior_candidate(
            mesh, edge_ids, edge_count, &branch_vertex_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    branch_vertex = henka_authoring_mesh_get_vertex(mesh, branch_vertex_id);
    if (branch_vertex == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    {
        const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
        if (desc.max_vertices < before.vertices || desc.max_faces < before.faces ||
            desc.max_edges < before.edges ||
            desc.max_vertices - before.vertices < 12U ||
            desc.max_faces - before.faces < 4U ||
            desc.max_edges - before.edges < 12U)
        {
            return HENKA_ERROR_LIMIT;
        }
    }
    for (edge_index = 0U; edge_index < 3U; ++edge_index)
    {
        const henka_authoring_edge* source_edge = henka_authoring_mesh_get_edge(
            mesh, edge_ids[edge_index]);
        if (source_edge == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        edges[edge_index].edge_id = source_edge->id;
        edges[edge_index].outer_vertex_id = source_edge->vertices[0] == branch_vertex_id
            ? source_edge->vertices[1] : source_edge->vertices[0];
        outer_vertex_ids[edge_index] = edges[edge_index].outer_vertex_id;
        for (face_index = 0U; face_index < 2U; ++face_index)
        {
            modeling_branch_bevel_incidence* incidence =
                &edges[edge_index].incidences[face_index];
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                mesh, source_edge->faces[face_index]);
            const henka_authoring_vertex* outer_vertex = henka_authoring_mesh_get_vertex(
                mesh, edges[edge_index].outer_vertex_id);
            size_t next_corner;
            if (face == NULL || outer_vertex == NULL ||
                !modeling_face_contains_edge(face, source_edge->id, &incidence->corner))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            next_corner = (incidence->corner + 1U) % face->corner_count;
            incidence->face_id = face->id;
            incidence->starts_at_branch = face->vertices[incidence->corner] == branch_vertex_id;
            if (!incidence->starts_at_branch &&
                face->vertices[next_corner] != branch_vertex_id)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            {
                const size_t center_corner = incidence->starts_at_branch
                    ? incidence->corner : next_corner;
                const size_t outer_corner = incidence->starts_at_branch
                    ? next_corner : incidence->corner;
                const size_t center_neighbor_corner = incidence->starts_at_branch
                    ? (center_corner + face->corner_count - 1U) % face->corner_count
                    : (center_corner + 1U) % face->corner_count;
                const size_t outer_neighbor_corner = incidence->starts_at_branch
                    ? (outer_corner + 1U) % face->corner_count
                    : (outer_corner + face->corner_count - 1U) % face->corner_count;
                const henka_authoring_vertex* center = henka_authoring_mesh_get_vertex(
                    mesh, face->vertices[center_corner]);
                const henka_authoring_vertex* outer = henka_authoring_mesh_get_vertex(
                    mesh, face->vertices[outer_corner]);
                const henka_authoring_vertex* center_neighbor = henka_authoring_mesh_get_vertex(
                    mesh, face->vertices[center_neighbor_corner]);
                const henka_authoring_vertex* outer_neighbor = henka_authoring_mesh_get_vertex(
                    mesh, face->vertices[outer_neighbor_corner]);
                const henka_vec3 center_delta = center_neighbor != NULL && center != NULL
                    ? henka_vec3_subtract(center_neighbor->position, center->position)
                    : (henka_vec3){0.0f, 0.0f, 0.0f};
                const henka_vec3 outer_delta = outer_neighbor != NULL && outer != NULL
                    ? henka_vec3_subtract(outer_neighbor->position, outer->position)
                    : (henka_vec3){0.0f, 0.0f, 0.0f};
                const float center_length = henka_vec3_length(center_delta);
                const float outer_length = henka_vec3_length(outer_delta);
                const float center_ratio = center_length > 1.0e-7f
                    ? width / center_length : 0.0f;
                const float outer_ratio = outer_length > 1.0e-7f
                    ? width / outer_length : 0.0f;
                if (center == NULL || outer == NULL || center_neighbor == NULL ||
                    outer_neighbor == NULL || !isfinite(center_length) ||
                    !isfinite(outer_length) || center_length <= 1.0e-7f ||
                    outer_length <= 1.0e-7f || !(width < center_length - 1.0e-5f) ||
                    !(width < outer_length - 1.0e-5f))
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                incidence->center_cut_position = henka_vec3_add(
                    center->position, henka_vec3_scale(center_delta, center_ratio));
                incidence->outer_cut_position = henka_vec3_add(
                    outer->position, henka_vec3_scale(outer_delta, outer_ratio));
                incidence->center_cut_uv = (henka_vec2){
                    face->uvs[center_corner].x +
                        (face->uvs[center_neighbor_corner].x - face->uvs[center_corner].x) * center_ratio,
                    face->uvs[center_corner].y +
                        (face->uvs[center_neighbor_corner].y - face->uvs[center_corner].y) * center_ratio};
                incidence->outer_cut_uv = (henka_vec2){
                    face->uvs[outer_corner].x +
                        (face->uvs[outer_neighbor_corner].x - face->uvs[outer_corner].x) * outer_ratio,
                    face->uvs[outer_corner].y +
                        (face->uvs[outer_neighbor_corner].y - face->uvs[outer_corner].y) * outer_ratio};
                if (!modeling_finite_vec3(center->position) ||
                    !modeling_finite_vec3(outer->position) ||
                    !modeling_finite_scalar(incidence->center_cut_uv.x) ||
                    !modeling_finite_scalar(incidence->center_cut_uv.y) ||
                    !modeling_finite_scalar(incidence->outer_cut_uv.x) ||
                    !modeling_finite_scalar(incidence->outer_cut_uv.y))
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
            }
            {
                size_t prior;
                bool seen = false;
                for (prior = 0U; prior < face_count; ++prior)
                {
                    if (faces[prior].face_id == face->id) seen = true;
                }
                if (!seen)
                {
                    if (face_count >= 3U)
                    {
                        result = HENKA_ERROR_INVALID_ARGUMENT;
                        goto cleanup;
                    }
                    faces[face_count++].face_id = face->id;
                }
            }
        }
        {
            const henka_authoring_face* first_face = henka_authoring_mesh_get_face(
                mesh, source_edge->faces[0]);
            const henka_authoring_face* second_face = henka_authoring_mesh_get_face(
                mesh, source_edge->faces[1]);
            size_t first_corner;
            size_t second_corner;
            if (first_face == NULL || second_face == NULL ||
                first_face->material_region != second_face->material_region ||
                first_face->smooth != second_face->smooth ||
                !modeling_face_contains_edge(first_face, source_edge->id, &first_corner) ||
                !modeling_face_contains_edge(second_face, source_edge->id, &second_corner) ||
                first_face->vertices[first_corner] !=
                    second_face->vertices[(second_corner + 1U) % second_face->corner_count] ||
                first_face->vertices[(first_corner + 1U) % first_face->corner_count] !=
                    second_face->vertices[second_corner] ||
                !modeling_uv_near(
                    first_face->uvs[first_corner],
                    second_face->uvs[(second_corner + 1U) % second_face->corner_count]) ||
                !modeling_uv_near(
                    first_face->uvs[(first_corner + 1U) % first_face->corner_count],
                    second_face->uvs[second_corner]))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
        }
    }
    if (face_count != 3U)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (face_index = 0U; face_index < face_count; ++face_index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, faces[face_index].face_id);
        const int outgoing_edge_index = face != NULL &&
            modeling_face_contains_vertex(face, branch_vertex_id, &faces[face_index].branch_corner)
            ? modeling_branch_bevel_find_edge_index(
                edges, edge_count, face->edges[faces[face_index].branch_corner]) : -1;
        const int incoming_edge_index = face != NULL
            ? modeling_branch_bevel_find_edge_index(
                edges, edge_count,
                face->edges[(faces[face_index].branch_corner + face->corner_count - 1U) %
                    face->corner_count]) : -1;
        if (face == NULL || outgoing_edge_index < 0 || incoming_edge_index < 0 ||
            outgoing_edge_index == incoming_edge_index)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        faces[face_index].outgoing_edge_index = (size_t)outgoing_edge_index;
        faces[face_index].incoming_edge_index = (size_t)incoming_edge_index;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (edge_index = 0U; edge_index < edge_count; ++edge_index)
    {
        const henka_authoring_vertex* outer = henka_authoring_mesh_get_vertex(
            mesh, edges[edge_index].outer_vertex_id);
        if (outer == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (face_index = 0U; face_index < 2U; ++face_index)
        {
            modeling_branch_bevel_incidence* incidence =
                &edges[edge_index].incidences[face_index];
            result = henka_authoring_mesh_add_vertex(
                candidate,
                incidence->center_cut_position,
                incidence->center_cut_uv, branch_vertex->material_region,
                &incidence->center_cut_id);
            if (result != HENKA_SUCCESS) goto cleanup;
            result = henka_authoring_mesh_add_vertex(
                candidate,
                incidence->outer_cut_position,
                incidence->outer_cut_uv, outer->material_region,
                &incidence->outer_cut_id);
            if (result != HENKA_SUCCESS) goto cleanup;
        }
    }
    for (face_index = 0U; face_index < face_count; ++face_index)
    {
        const henka_authoring_face* source = henka_authoring_mesh_get_face(
            mesh, faces[face_index].face_id);
        const size_t branch_corner = faces[face_index].branch_corner;
        const modeling_branch_bevel_edge* outgoing =
            &edges[faces[face_index].outgoing_edge_index];
        const modeling_branch_bevel_edge* incoming =
            &edges[faces[face_index].incoming_edge_index];
        const int outgoing_incidence = source != NULL
            ? modeling_branch_bevel_find_incidence(outgoing, source->id) : -1;
        const int incoming_incidence = source != NULL
            ? modeling_branch_bevel_find_incidence(incoming, source->id) : -1;
        size_t write = 0U;
        size_t step;
        if (source == NULL || outgoing_incidence < 0 || incoming_incidence < 0)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        update_vertices[face_index][write] =
            outgoing->incidences[outgoing_incidence].center_cut_id;
        update_uvs[face_index][write++] =
            outgoing->incidences[outgoing_incidence].center_cut_uv;
        for (step = 1U; step < source->corner_count; ++step)
        {
            const size_t source_corner = (branch_corner + step) % source->corner_count;
            int source_edge_index = -1;
            int source_incidence;
            size_t selected_index;
            for (selected_index = 0U; selected_index < edge_count; ++selected_index)
            {
                if (edges[selected_index].outer_vertex_id == source->vertices[source_corner])
                {
                    source_edge_index = (int)selected_index;
                    break;
                }
            }
            if (source_edge_index >= 0)
            {
                source_incidence = modeling_branch_bevel_find_incidence(
                    &edges[source_edge_index], source->id);
                if (source_incidence < 0)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                update_vertices[face_index][write] =
                    edges[source_edge_index].incidences[source_incidence].outer_cut_id;
                update_uvs[face_index][write++] =
                    edges[source_edge_index].incidences[source_incidence].outer_cut_uv;
            }
            else
            {
                update_vertices[face_index][write] = source->vertices[source_corner];
                update_uvs[face_index][write++] = source->uvs[source_corner];
            }
        }
        update_vertices[face_index][write] =
            incoming->incidences[incoming_incidence].center_cut_id;
        update_uvs[face_index][write++] =
            incoming->incidences[incoming_incidence].center_cut_uv;
        updates[face_index].face_id = source->id;
        updates[face_index].vertices = update_vertices[face_index];
        updates[face_index].uvs = update_uvs[face_index];
        updates[face_index].corner_count = write;
        updates[face_index].material_region = source->material_region;
        updates[face_index].smooth = source->smooth;
    }
    result = henka_authoring_mesh_apply_face_loop_updates_internal(
        candidate, updates, face_count);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (edge_index = 0U; edge_index < edge_count; ++edge_index)
    {
        const modeling_branch_bevel_edge* edge = &edges[edge_index];
        const modeling_branch_bevel_incidence* first = &edge->incidences[0];
        const modeling_branch_bevel_incidence* second = &edge->incidences[1];
        const henka_authoring_face* first_face = henka_authoring_mesh_get_face(
            mesh, first->face_id);
        const henka_authoring_vertex_id bevel_vertices[4] = {
            first->starts_at_branch ? first->center_cut_id : first->outer_cut_id,
            first->starts_at_branch ? first->outer_cut_id : first->center_cut_id,
            second->starts_at_branch ? second->outer_cut_id : second->center_cut_id,
            second->starts_at_branch ? second->center_cut_id : second->outer_cut_id};
        const henka_vec2 bevel_uvs[4] = {
            first->starts_at_branch ? first->center_cut_uv : first->outer_cut_uv,
            first->starts_at_branch ? first->outer_cut_uv : first->center_cut_uv,
            second->starts_at_branch ? second->outer_cut_uv : second->center_cut_uv,
            second->starts_at_branch ? second->center_cut_uv : second->outer_cut_uv};
        henka_authoring_face_id bevel_face_id = HENKA_AUTHORING_INVALID_ID;
        if (first_face == NULL || henka_authoring_mesh_add_face(
                candidate, bevel_vertices, 4U, first_face->material_region,
                first_face->smooth, &bevel_face_id) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (corner = 0U; corner < 4U; ++corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, bevel_face_id, corner, bevel_uvs[corner]);
            if (result != HENKA_SUCCESS) goto cleanup;
        }
    }
    {
        size_t current_face_index = 0U;
        size_t cap_count = 0U;
        for (face_index = 0U; face_index < face_count; ++face_index)
        {
            const modeling_branch_bevel_face* face = &faces[current_face_index];
            const modeling_branch_bevel_edge* outgoing =
                &edges[face->outgoing_edge_index];
            const modeling_branch_bevel_edge* incoming =
                &edges[face->incoming_edge_index];
            const int outgoing_incidence = modeling_branch_bevel_find_incidence(
                outgoing, face->face_id);
            const int incoming_incidence = modeling_branch_bevel_find_incidence(
                incoming, face->face_id);
            int next_face_index = -1;
            size_t incidence_index;
            if (outgoing_incidence < 0 || incoming_incidence < 0 || cap_count + 2U > 6U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            cap_vertices[cap_count] = incoming->incidences[incoming_incidence].center_cut_id;
            cap_uvs[cap_count++] = incoming->incidences[incoming_incidence].center_cut_uv;
            cap_vertices[cap_count] = outgoing->incidences[outgoing_incidence].center_cut_id;
            cap_uvs[cap_count++] = outgoing->incidences[outgoing_incidence].center_cut_uv;
            for (incidence_index = 0U; incidence_index < 2U; ++incidence_index)
            {
                if (outgoing->incidences[incidence_index].face_id != face->face_id)
                {
                    next_face_index = modeling_branch_bevel_find_face_index(
                        faces, face_count, outgoing->incidences[incidence_index].face_id);
                    break;
                }
            }
            if (next_face_index < 0)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            current_face_index = (size_t)next_face_index;
        }
        {
            const henka_authoring_face* source = henka_authoring_mesh_get_face(
                mesh, faces[0].face_id);
            henka_authoring_face_id cap_face_id = HENKA_AUTHORING_INVALID_ID;
            if (source == NULL || henka_authoring_mesh_add_face(
                    candidate, cap_vertices, cap_count, source->material_region,
                    source->smooth, &cap_face_id) != HENKA_SUCCESS)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            for (corner = 0U; corner < cap_count; ++corner)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, cap_face_id, corner, cap_uvs[corner]);
                if (result != HENKA_SUCCESS) goto cleanup;
            }
        }
    }
    for (edge_index = 0U; edge_index < edge_count; ++edge_index)
    {
        result = henka_authoring_mesh_remove_vertex(candidate, outer_vertex_ids[edge_index]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    result = henka_authoring_mesh_remove_vertex(candidate, branch_vertex_id);
    if (result != HENKA_SUCCESS) goto cleanup;
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        modeling_report_count_delta(&before, &after, out_report);
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_bevel_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float width,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_edge_id* sorted_edges = NULL;
    henka_authoring_vertex_id* edge_endpoints = NULL;
    henka_authoring_face_id* processed_face_ids = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    henka_authoring_modeling_report first_report = {0};
    size_t edge_bytes;
    size_t endpoint_bytes;
    size_t processed_face_bytes;
    size_t required_vertices;
    size_t required_edges;
    size_t index;
    size_t other_index;
    henka_authoring_face_id common_face_id = HENKA_AUTHORING_INVALID_ID;
    bool all_same_face = true;
    bool all_boundary = true;
    bool all_interior = true;
    henka_authoring_vertex_id branch_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        !isfinite(width) || width <= 0.0f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges ||
        !henka_checked_size_multiply(edge_count, sizeof(*sorted_edges), &edge_bytes) ||
        !henka_checked_size_multiply(edge_count, 2U, &required_vertices) ||
        !henka_checked_size_multiply(edge_count, 3U, &required_edges) ||
        !henka_checked_size_multiply(
            required_vertices, sizeof(*edge_endpoints), &endpoint_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*processed_face_ids), &processed_face_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices < before.vertices || desc.max_faces < before.faces ||
        desc.max_vertices - before.vertices < required_vertices ||
        desc.max_edges < before.edges ||
        desc.max_edges - before.edges < required_edges ||
        desc.max_faces - before.faces < edge_count)
    {
        return HENKA_ERROR_LIMIT;
    }
    sorted_edges = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    edge_endpoints = (henka_authoring_vertex_id*)henka_malloc(endpoint_bytes);
    processed_face_ids = (henka_authoring_face_id*)henka_malloc(processed_face_bytes);
    if (sorted_edges == NULL || edge_endpoints == NULL || processed_face_ids == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    memcpy(sorted_edges, edge_ids, edge_bytes);
    qsort(sorted_edges, edge_count, sizeof(*sorted_edges), modeling_vertex_id_compare);
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, sorted_edges[index]);
        if (edge == NULL || (edge->face_count != 1U && edge->face_count != 2U) ||
            edge->vertices[0] == edge->vertices[1] ||
            henka_authoring_mesh_get_vertex(mesh, edge->vertices[0]) == NULL ||
            henka_authoring_mesh_get_vertex(mesh, edge->vertices[1]) == NULL ||
            (index > 0U && sorted_edges[index - 1U] == sorted_edges[index]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        edge_endpoints[index * 2U] = edge->vertices[0];
        edge_endpoints[index * 2U + 1U] = edge->vertices[1];
        if (edge->face_count == 1U)
        {
            all_interior = false;
            if (modeling_vertex_incident_face_count(mesh, edge->vertices[0]) != 1U ||
                modeling_vertex_incident_face_count(mesh, edge->vertices[1]) != 1U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            if (index == 0U)
            {
                common_face_id = edge->faces[0];
            }
            else if (edge->faces[0] != common_face_id)
            {
                all_same_face = false;
            }
        }
        else
        {
            all_boundary = false;
            if (edge->hard)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
        }
    }
    if (!all_boundary && !all_interior)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    if (all_interior)
    {
        if (modeling_bevel_is_branching_interior_candidate(
                mesh, sorted_edges, edge_count, &branch_vertex_id))
        {
            result = modeling_bevel_branching_interior_edges(
                mesh, sorted_edges, edge_count, width, out_report);
            goto cleanup;
        }
    }
    if (all_interior)
    {
        for (index = 0U; index < edge_count; ++index)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                mesh, sorted_edges[index]);
            for (other_index = 0U; other_index < index; ++other_index)
            {
                const henka_authoring_edge* other = henka_authoring_mesh_get_edge(
                    mesh, sorted_edges[other_index]);
                const size_t shared_face_count = edge != NULL && other != NULL
                    ? (size_t)(edge->faces[0] == other->faces[0]) +
                        (size_t)(edge->faces[0] == other->faces[1]) +
                        (size_t)(edge->faces[1] == other->faces[0]) +
                        (size_t)(edge->faces[1] == other->faces[1])
                    : SIZE_MAX;
                if (edge == NULL || other == NULL || shared_face_count > 1U ||
                    edge->vertices[0] == other->vertices[0] ||
                    edge->vertices[0] == other->vertices[1] ||
                    edge->vertices[1] == other->vertices[0] ||
                    edge->vertices[1] == other->vertices[1])
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
            }
        }
    }
    else if (!all_same_face)
    {
        for (index = 0U; index < edge_count; ++index)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                mesh, sorted_edges[index]);
            for (other_index = 0U; other_index < index; ++other_index)
            {
                const henka_authoring_edge* other = henka_authoring_mesh_get_edge(
                    mesh, sorted_edges[other_index]);
                if (edge == NULL || other == NULL || edge->faces[0] == other->faces[0] ||
                    edge->vertices[0] == other->vertices[0] ||
                    edge->vertices[0] == other->vertices[1] ||
                    edge->vertices[1] == other->vertices[0] ||
                    edge->vertices[1] == other->vertices[1])
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
            }
        }
    }
    if (all_interior)
    {
        if (required_vertices > SIZE_MAX - 2U ||
            desc.max_vertices < before.vertices ||
            desc.max_vertices - before.vertices < required_vertices + 2U)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        required_vertices += 2U;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (all_interior)
    {
        size_t processed_face_count = 0U;
        for (index = 0U; index < edge_count; ++index)
        {
            henka_authoring_modeling_report step_report = {0};
            const henka_authoring_edge_id current_edge_id =
                modeling_find_edge_between_vertices(
                    candidate, edge_endpoints[index * 2U], edge_endpoints[index * 2U + 1U]);
            if (current_edge_id == HENKA_AUTHORING_INVALID_ID)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            result = modeling_bevel_interior_edge(
                candidate, current_edge_id, width,
                edge_endpoints, edge_count, processed_face_ids,
                processed_face_count, &step_report);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            if (index == 0U)
            {
                first_report = step_report;
            }
            if (step_report.primary_face_id != HENKA_AUTHORING_INVALID_ID &&
                processed_face_count < edge_count)
            {
                processed_face_ids[processed_face_count++] = step_report.primary_face_id;
            }
        }
    }
    else if (all_same_face)
    {
        henka_authoring_face_id step_face_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_edge_id step_edge_id = HENKA_AUTHORING_INVALID_ID;
        result = modeling_bevel_boundary_edges_in_place(
            candidate, sorted_edges, edge_count, common_face_id, width,
            &step_face_id, &step_edge_id);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        first_report.primary_face_id = step_face_id;
        first_report.primary_edge_id = step_edge_id;
    }
    else
    {
        for (index = 0U; index < edge_count; ++index)
        {
            henka_authoring_face_id step_face_id = HENKA_AUTHORING_INVALID_ID;
            henka_authoring_edge_id step_edge_id = HENKA_AUTHORING_INVALID_ID;
            const henka_authoring_edge* current_edge;
            const henka_authoring_edge_id current_edge_id =
                modeling_find_edge_between_vertices(
                    candidate, edge_endpoints[index * 2U], edge_endpoints[index * 2U + 1U]);
            if (current_edge_id == HENKA_AUTHORING_INVALID_ID)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            current_edge = henka_authoring_mesh_get_edge(candidate, current_edge_id);
            if (current_edge == NULL || current_edge->face_count != 1U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            result = modeling_bevel_boundary_edges_in_place(
                candidate, &current_edge_id, 1U, current_edge->faces[0], width,
                &step_face_id, &step_edge_id);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            if (index == 0U)
            {
                first_report.primary_face_id = step_face_id;
                first_report.primary_edge_id = step_edge_id;
            }
        }
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_vertex_id = first_report.primary_vertex_id;
            out_report->primary_edge_id = first_report.primary_edge_id;
            out_report->primary_face_id = first_report.primary_face_id;
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(processed_face_ids);
    henka_free(edge_endpoints);
    henka_free(sorted_edges);
    return result;
}

typedef struct modeling_bevel_cut
{
    henka_authoring_edge_id edge_id;
    henka_authoring_vertex_id endpoint;
    henka_authoring_vertex_id other_endpoint;
    henka_authoring_vertex_id vertex_id;
    henka_vec3 position;
    henka_vec2 uv_sum;
    size_t uv_samples;
    float factor;
} modeling_bevel_cut;

typedef struct modeling_bevel_face_work
{
    henka_authoring_face_loop_update update;
    henka_authoring_vertex_id* vertices;
    henka_vec2* uvs;
} modeling_bevel_face_work;

typedef struct modeling_bevel_cap
{
    henka_authoring_vertex_id* vertices;
    henka_vec2* uvs;
    size_t count;
    uint32_t material_region;
    henka_authoring_face_id face_id;
} modeling_bevel_cap;

static bool modeling_bevel_selected_contains(
    const henka_authoring_vertex_id* selected,
    size_t selected_count,
    henka_authoring_vertex_id vertex_id)
{
    size_t low = 0U;
    size_t high = selected_count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2U;
        if (selected[middle] == vertex_id) return true;
        if (selected[middle] < vertex_id) low = middle + 1U;
        else high = middle;
    }
    return false;
}

static modeling_bevel_cut* modeling_bevel_find_cut(
    modeling_bevel_cut* cuts,
    size_t cut_count,
    henka_authoring_edge_id edge_id,
    henka_authoring_vertex_id endpoint)
{
    size_t index;
    for (index = 0U; index < cut_count; ++index)
    {
        if (cuts[index].edge_id == edge_id && cuts[index].endpoint == endpoint)
        {
            return &cuts[index];
        }
    }
    return NULL;
}

static bool modeling_bevel_append_neighbor(
    henka_authoring_vertex_id* neighbors,
    size_t* neighbor_count,
    size_t neighbor_capacity,
    henka_authoring_vertex_id vertex_id)
{
    size_t index;
    if (neighbors == NULL || neighbor_count == NULL || *neighbor_count >= neighbor_capacity)
    {
        return false;
    }
    for (index = 0U; index < *neighbor_count; ++index)
    {
        if (neighbors[index] == vertex_id) return true;
    }
    neighbors[(*neighbor_count)++] = vertex_id;
    return true;
}

static henka_result modeling_bevel_build_link_order(
    const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id vertex_id,
    modeling_bevel_cut* cuts,
    size_t cut_count,
    henka_authoring_vertex_id* out_cut_vertices,
    size_t cut_capacity,
    size_t* out_cut_count,
    bool* out_boundary,
    uint32_t* out_material_region)
{
    const henka_authoring_mesh_desc desc = henka_authoring_mesh_get_desc(mesh);
    henka_authoring_vertex_id* neighbors = NULL;
    henka_authoring_vertex_id* link_first = NULL;
    henka_authoring_vertex_id* link_second = NULL;
    size_t* degrees = NULL;
    size_t neighbor_count = 0U;
    size_t link_count = 0U;
    size_t incident_count = 0U;
    size_t face_slot;
    size_t index;
    size_t degree_one_count = 0U;
    size_t start = SIZE_MAX;
    size_t current;
    size_t previous = SIZE_MAX;
    bool boundary;
    bool material_initialized = false;
    bool material_mixed = false;
    uint32_t material_region = 0U;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_cut_count != NULL) *out_cut_count = 0U;
    if (out_boundary != NULL) *out_boundary = false;
    if (out_material_region != NULL) *out_material_region = 0U;
    if (mesh == NULL || out_cut_vertices == NULL || out_cut_count == NULL ||
        out_boundary == NULL || out_material_region == NULL || cut_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    neighbors = henka_calloc(desc.max_edges, sizeof(*neighbors));
    link_first = henka_calloc(desc.max_faces, sizeof(*link_first));
    link_second = henka_calloc(desc.max_faces, sizeof(*link_second));
    degrees = henka_calloc(desc.max_edges, sizeof(*degrees));
    if (neighbors == NULL || link_first == NULL || link_second == NULL || degrees == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face = henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_face(mesh, face_id)
            : NULL;
        size_t corner;
        if (face == NULL || !modeling_face_contains_vertex(face, vertex_id, &corner)) continue;
        ++incident_count;
        if (!material_initialized)
        {
            material_region = face->material_region;
            material_initialized = true;
        }
        else if (material_region != face->material_region) material_mixed = true;
        if (!modeling_bevel_append_neighbor(
                neighbors, &neighbor_count, desc.max_edges,
                face->vertices[(corner + face->corner_count - 1U) % face->corner_count]) ||
            !modeling_bevel_append_neighbor(
                neighbors, &neighbor_count, desc.max_edges,
                face->vertices[(corner + 1U) % face->corner_count]) ||
            link_count >= desc.max_faces)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        link_first[link_count] = face->vertices[(corner + face->corner_count - 1U) % face->corner_count];
        link_second[link_count] = face->vertices[(corner + 1U) % face->corner_count];
        ++link_count;
    }
    if (incident_count == 0U || neighbor_count < 2U || link_count != incident_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (index = 0U; index < link_count; ++index)
    {
        size_t neighbor_index;
        bool first_found = false;
        bool second_found = false;
        for (neighbor_index = 0U; neighbor_index < neighbor_count; ++neighbor_index)
        {
            if (neighbors[neighbor_index] == link_first[index])
            {
                if (first_found) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
                ++degrees[neighbor_index];
                first_found = true;
            }
            if (neighbors[neighbor_index] == link_second[index])
            {
                if (second_found || link_second[index] == link_first[index])
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                ++degrees[neighbor_index];
                second_found = true;
            }
        }
        if (!first_found || !second_found) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
    }
    for (index = 0U; index < neighbor_count; ++index)
    {
        if (degrees[index] > 2U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (degrees[index] == 1U)
        {
            ++degree_one_count;
            if (start == SIZE_MAX || neighbors[index] < neighbors[start]) start = index;
        }
        else if (degrees[index] != 2U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    boundary = degree_one_count == 2U;
    if (degree_one_count != 0U && !boundary)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    if (!boundary && material_mixed)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    if (!boundary)
    {
        start = SIZE_MAX;
        for (index = 0U; index < neighbor_count; ++index)
        {
            if (start == SIZE_MAX || neighbors[index] < neighbors[start]) start = index;
        }
    }
    current = start;
    while (*out_cut_count < neighbor_count)
    {
        size_t link_index;
        size_t next = SIZE_MAX;
        modeling_bevel_cut* cut;
        if (current == SIZE_MAX || current == previous)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        cut = NULL;
        for (index = 0U; index < cut_count; ++index)
        {
            if (cuts[index].endpoint == vertex_id && cuts[index].other_endpoint == neighbors[current])
            {
                cut = &cuts[index];
                break;
            }
        }
        if (cut == NULL || *out_cut_count >= cut_capacity)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        out_cut_vertices[(*out_cut_count)++] = cut->vertex_id;
        for (link_index = 0U; link_index < link_count; ++link_index)
        {
            size_t candidate = SIZE_MAX;
            if (neighbors[current] == link_first[link_index])
            {
                for (index = 0U; index < neighbor_count; ++index)
                    if (neighbors[index] == link_second[link_index]) candidate = index;
            }
            else if (neighbors[current] == link_second[link_index])
            {
                for (index = 0U; index < neighbor_count; ++index)
                    if (neighbors[index] == link_first[link_index]) candidate = index;
            }
            if (candidate != SIZE_MAX && candidate != previous)
            {
                if (next == SIZE_MAX || candidate < next) next = candidate;
            }
        }
        if (*out_cut_count == neighbor_count)
        {
            if (boundary)
            {
                if (next != SIZE_MAX) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
            }
            else if (next != start)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            break;
        }
        if (next == SIZE_MAX || next == start)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        previous = current;
        current = next;
    }
    *out_boundary = boundary;
    *out_material_region = material_region;
    result = HENKA_SUCCESS;

cleanup:
    henka_free(neighbors);
    henka_free(link_first);
    henka_free(link_second);
    henka_free(degrees);
    if (result != HENKA_SUCCESS && out_cut_count != NULL) *out_cut_count = 0U;
    return result;
}

static henka_result modeling_bevel_cap_uvs(
    const henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertices,
    size_t count,
    henka_vec2* out_uvs)
{
    henka_vec3 normal = {0.0f, 0.0f, 0.0f};
    float minimum_u = 0.0f;
    float maximum_u = 0.0f;
    float minimum_v = 0.0f;
    float maximum_v = 0.0f;
    size_t index;
    int axis;
    if (mesh == NULL || vertices == NULL || out_uvs == NULL || count < 3U) return HENKA_ERROR_INVALID_ARGUMENT;
    for (index = 0U; index < count; ++index)
    {
        const henka_authoring_vertex* first = henka_authoring_mesh_get_vertex(mesh, vertices[index]);
        const henka_authoring_vertex* second = henka_authoring_mesh_get_vertex(mesh, vertices[(index + 1U) % count]);
        if (first == NULL || second == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
        normal.x += (first->position.y - second->position.y) * (first->position.z + second->position.z);
        normal.y += (first->position.z - second->position.z) * (first->position.x + second->position.x);
        normal.z += (first->position.x - second->position.x) * (first->position.y + second->position.y);
    }
    if (!modeling_finite_vec3(normal) || henka_vec3_length(normal) <= 1.0e-7f) return HENKA_ERROR_INVALID_ARGUMENT;
    axis = fabsf(normal.x) >= fabsf(normal.y) && fabsf(normal.x) >= fabsf(normal.z) ? 0 :
        fabsf(normal.y) >= fabsf(normal.z) ? 1 : 2;
    for (index = 0U; index < count; ++index)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, vertices[index]);
        float u;
        float v;
        if (axis == 0) { u = vertex->position.y; v = vertex->position.z; }
        else if (axis == 1) { u = vertex->position.x; v = vertex->position.z; }
        else { u = vertex->position.x; v = vertex->position.y; }
        if (index == 0U) { minimum_u = maximum_u = u; minimum_v = maximum_v = v; }
        else { minimum_u = fminf(minimum_u, u); maximum_u = fmaxf(maximum_u, u); minimum_v = fminf(minimum_v, v); maximum_v = fmaxf(maximum_v, v); }
    }
    if (maximum_u - minimum_u <= 1.0e-7f || maximum_v - minimum_v <= 1.0e-7f) return HENKA_ERROR_INVALID_ARGUMENT;
    for (index = 0U; index < count; ++index)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, vertices[index]);
        float u;
        float v;
        if (axis == 0) { u = vertex->position.y; v = vertex->position.z; }
        else if (axis == 1) { u = vertex->position.x; v = vertex->position.z; }
        else { u = vertex->position.x; v = vertex->position.y; }
        out_uvs[index] = (henka_vec2){(u - minimum_u) / (maximum_u - minimum_u), (v - minimum_v) / (maximum_v - minimum_v)};
    }
    return HENKA_SUCCESS;
}

static bool modeling_bevel_loop_convex(
    const henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertices,
    size_t count)
{
    henka_vec3 normal = {0.0f, 0.0f, 0.0f};
    float sign = 0.0f;
    size_t index;
    int axis;
    if (mesh == NULL || vertices == NULL || count < 3U) return false;
    for (index = 0U; index < count; ++index)
    {
        const henka_authoring_vertex* first = henka_authoring_mesh_get_vertex(mesh, vertices[index]);
        const henka_authoring_vertex* second = henka_authoring_mesh_get_vertex(mesh, vertices[(index + 1U) % count]);
        if (first == NULL || second == NULL) return false;
        normal.x += (first->position.y - second->position.y) * (first->position.z + second->position.z);
        normal.y += (first->position.z - second->position.z) * (first->position.x + second->position.x);
        normal.z += (first->position.x - second->position.x) * (first->position.y + second->position.y);
    }
    if (henka_vec3_length(normal) <= 1.0e-7f) return false;
    axis = fabsf(normal.x) >= fabsf(normal.y) && fabsf(normal.x) >= fabsf(normal.z) ? 0 :
        fabsf(normal.y) >= fabsf(normal.z) ? 1 : 2;
    for (index = 0U; index < count; ++index)
    {
        const henka_authoring_vertex* a = henka_authoring_mesh_get_vertex(mesh, vertices[index]);
        const henka_authoring_vertex* b = henka_authoring_mesh_get_vertex(mesh, vertices[(index + 1U) % count]);
        const henka_authoring_vertex* c = henka_authoring_mesh_get_vertex(mesh, vertices[(index + 2U) % count]);
        float cross;
        if (axis == 0) cross = (b->position.y - a->position.y) * (c->position.z - b->position.z) - (b->position.z - a->position.z) * (c->position.y - b->position.y);
        else if (axis == 1) cross = (b->position.x - a->position.x) * (c->position.z - b->position.z) - (b->position.z - a->position.z) * (c->position.x - b->position.x);
        else cross = (b->position.x - a->position.x) * (c->position.y - b->position.y) - (b->position.y - a->position.y) * (c->position.x - b->position.x);
        if (fabsf(cross) <= 1.0e-7f) return false;
        if (sign == 0.0f) sign = cross > 0.0f ? 1.0f : -1.0f;
        else if (cross * sign <= 0.0f) return false;
    }
    return true;
}

static void modeling_destroy_bevel_works(
    modeling_bevel_face_work* works,
    size_t work_capacity,
    modeling_bevel_cap* caps,
    size_t cap_count)
{
    size_t index;
    if (works != NULL)
    {
        for (index = 0U; index < work_capacity; ++index)
        {
            henka_free(works[index].vertices);
            henka_free(works[index].uvs);
        }
    }
    if (caps != NULL)
    {
        for (index = 0U; index < cap_count; ++index)
        {
            henka_free(caps[index].vertices);
            henka_free(caps[index].uvs);
        }
    }
    henka_free(works);
    henka_free(caps);
}

henka_result henka_authoring_mesh_bevel_vertices(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    float width,
    henka_authoring_vertex_id* out_result_vertices,
    size_t result_vertex_capacity,
    size_t* out_result_vertex_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_vertex_id* selected = NULL;
    henka_authoring_mesh* candidate = NULL;
    modeling_bevel_cut* cuts = NULL;
    modeling_bevel_face_work* works = NULL;
    modeling_bevel_cap* caps = NULL;
    henka_authoring_face_loop_update* updates = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc = {0};
    size_t cut_capacity;
    size_t cut_count = 0U;
    size_t update_count = 0U;
    size_t index;
    size_t edge_slot;
    size_t edge_id;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_result_vertex_count != NULL) *out_result_vertex_count = 0U;
    modeling_report_reset(out_report);
    if (mesh == NULL || vertex_ids == NULL || vertex_count == 0U || !isfinite(width) || width <= 0.0f ||
        out_result_vertex_count == NULL ||
        !modeling_sorted_unique_vertex_ids(mesh, vertex_ids, vertex_count, &selected))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (vertex_count > desc.max_vertices || desc.max_edges > (SIZE_MAX - 1U) / 2U)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    cut_capacity = desc.max_edges * 2U;
    cuts = henka_calloc(cut_capacity, sizeof(*cuts));
    works = henka_calloc(desc.max_faces, sizeof(*works));
    caps = henka_calloc(vertex_count, sizeof(*caps));
    updates = henka_calloc(desc.max_faces, sizeof(*updates));
    if (cuts == NULL || works == NULL || caps == NULL || updates == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;

    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        henka_authoring_edge_id edge_handle;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge_id_at(mesh, edge_slot, &edge_handle) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_edge(mesh, edge_handle)
            : NULL;
        size_t endpoint_index;
        if (edge == NULL) continue;
        for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
        {
            const henka_authoring_vertex_id endpoint = edge->vertices[endpoint_index];
            const henka_authoring_vertex_id other = edge->vertices[1U - endpoint_index];
            const henka_authoring_vertex* endpoint_vertex;
            const henka_authoring_vertex* other_vertex;
            henka_vec3 delta;
            float length;
            float factor;
            henka_authoring_vertex_id new_id;
            if (!modeling_bevel_selected_contains(selected, vertex_count, endpoint)) continue;
            endpoint_vertex = henka_authoring_mesh_get_vertex(mesh, endpoint);
            other_vertex = henka_authoring_mesh_get_vertex(mesh, other);
            if (endpoint_vertex == NULL || other_vertex == NULL) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
            delta = henka_vec3_subtract(other_vertex->position, endpoint_vertex->position);
            length = henka_vec3_length(delta);
            if (!isfinite(length) || length <= 1.0e-7f) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
            factor = width / length;
            if (modeling_bevel_selected_contains(selected, vertex_count, other))
            {
                if (!(2.0f * width < length - 1.0e-5f)) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
            }
            else if (!(width < length - 1.0e-5f)) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
            if (cut_count >= cut_capacity) { result = HENKA_ERROR_LIMIT; goto cleanup; }
            result = henka_authoring_mesh_add_vertex(
                candidate, henka_vec3_add(endpoint_vertex->position, henka_vec3_scale(delta, factor)),
                endpoint_vertex->uv, endpoint_vertex->material_region, &new_id);
            if (result != HENKA_SUCCESS) goto cleanup;
            cuts[cut_count++] = (modeling_bevel_cut){
                edge_handle, endpoint, other, new_id,
                henka_vec3_add(endpoint_vertex->position, henka_vec3_scale(delta, factor)),
                {0.0f, 0.0f}, 0U, factor};
        }
    }
    if (cut_count == 0U) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
    for (index = 0U; index < vertex_count; ++index)
    {
        size_t cut_vertices = 0U;
        bool boundary = false;
        uint32_t material_region = 0U;
        caps[index].vertices = henka_malloc(desc.max_edges * sizeof(*caps[index].vertices));
        caps[index].uvs = henka_malloc(desc.max_edges * sizeof(*caps[index].uvs));
        if (caps[index].vertices == NULL || caps[index].uvs == NULL) { result = HENKA_ERROR_OUT_OF_MEMORY; goto cleanup; }
        result = modeling_bevel_build_link_order(
            mesh, selected[index], cuts, cut_count, caps[index].vertices, desc.max_edges,
            &cut_vertices, &boundary, &material_region);
        if (result != HENKA_SUCCESS) goto cleanup;
        caps[index].count = cut_vertices;
        caps[index].material_region = material_region;
        if (!boundary)
        {
            if (cut_vertices < 3U || !modeling_bevel_loop_convex(candidate, caps[index].vertices, cut_vertices) ||
                modeling_bevel_cap_uvs(candidate, caps[index].vertices, cut_vertices, caps[index].uvs) != HENKA_SUCCESS)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
        }
    }
    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        henka_authoring_edge_id edge_handle;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge_id_at(mesh, edge_slot, &edge_handle) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_edge(mesh, edge_handle)
            : NULL;
        if (edge != NULL && edge->hard)
        {
            size_t endpoint_index;
            for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
            {
                if (modeling_bevel_selected_contains(selected, vertex_count, edge->vertices[endpoint_index]))
                {
                    modeling_bevel_cut* cut = modeling_bevel_find_cut(
                        cuts, cut_count, edge->id, edge->vertices[endpoint_index]);
                    if (cut == NULL) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
                }
            }
        }
    }
    for (index = 0U; index < desc.max_faces; ++index)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face = henka_authoring_mesh_get_face_id_at(mesh, index, &face_id) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_face(mesh, face_id)
            : NULL;
        size_t corner;
        size_t write = 0U;
        bool modified = false;
        if (face == NULL) continue;
        for (corner = 0U; corner < face->corner_count; ++corner)
            if (modeling_bevel_selected_contains(selected, vertex_count, face->vertices[corner])) modified = true;
        if (!modified) continue;
        if (face->corner_count > SIZE_MAX / 2U || face->corner_count * 2U > desc.max_face_corners)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        works[index].vertices = henka_malloc(face->corner_count * 2U * sizeof(*works[index].vertices));
        works[index].uvs = henka_malloc(face->corner_count * 2U * sizeof(*works[index].uvs));
        if (works[index].vertices == NULL || works[index].uvs == NULL) { result = HENKA_ERROR_OUT_OF_MEMORY; goto cleanup; }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex_id source_id = face->vertices[corner];
            if (!modeling_bevel_selected_contains(selected, vertex_count, source_id))
            {
                works[index].vertices[write] = source_id;
                works[index].uvs[write++] = face->uvs[corner];
                continue;
            }
            {
                const size_t previous_corner = (corner + face->corner_count - 1U) % face->corner_count;
                const size_t next_corner = (corner + 1U) % face->corner_count;
                const henka_authoring_edge_id edge_ids[2] = {face->edges[previous_corner], face->edges[corner]};
                const size_t neighbor_corners[2] = {previous_corner, next_corner};
                size_t cut_index;
                for (cut_index = 0U; cut_index < 2U; ++cut_index)
                {
                    modeling_bevel_cut* cut = modeling_bevel_find_cut(cuts, cut_count, edge_ids[cut_index], source_id);
                    henka_vec2 source_uv = face->uvs[corner];
                    henka_vec2 neighbor_uv = face->uvs[neighbor_corners[cut_index]];
                    if (cut == NULL || write >= face->corner_count * 2U) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
                    works[index].vertices[write] = cut->vertex_id;
                    works[index].uvs[write] = (henka_vec2){
                        source_uv.x + (neighbor_uv.x - source_uv.x) * cut->factor,
                        source_uv.y + (neighbor_uv.y - source_uv.y) * cut->factor};
                    cut->uv_sum.x += works[index].uvs[write].x;
                    cut->uv_sum.y += works[index].uvs[write].y;
                    ++cut->uv_samples;
                    ++write;
                }
            }
        }
        if (write < 3U || write > desc.max_face_corners) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
        works[index].update.face_id = face->id;
        works[index].update.vertices = works[index].vertices;
        works[index].update.uvs = works[index].uvs;
        works[index].update.corner_count = write;
        works[index].update.material_region = face->material_region;
        works[index].update.smooth = face->smooth;
        updates[update_count++] = works[index].update;
    }
    for (index = 0U; index < cut_count; ++index)
    {
        if (cuts[index].uv_samples == 0U) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
        result = henka_authoring_mesh_set_vertex_uv(candidate, cuts[index].vertex_id, (henka_vec2){
            cuts[index].uv_sum.x / (float)cuts[index].uv_samples,
            cuts[index].uv_sum.y / (float)cuts[index].uv_samples});
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        if (caps[index].count < 3U) continue;
        result = henka_authoring_mesh_add_face(
            candidate, caps[index].vertices, caps[index].count,
            caps[index].material_region, false, &caps[index].face_id);
        if (result != HENKA_SUCCESS) goto cleanup;
        for (edge_id = 0U; edge_id < caps[index].count; ++edge_id)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, caps[index].face_id, edge_id, caps[index].uvs[edge_id]);
            if (result != HENKA_SUCCESS) goto cleanup;
        }
    }
    result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, updates, update_count);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (index = 0U; index < update_count; ++index)
    {
        if (!modeling_bevel_loop_convex(candidate, updates[index].vertices, updates[index].corner_count))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        result = henka_authoring_mesh_remove_vertex(candidate, selected[index]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    for (index = 0U; index < cut_count; ++index)
    {
        const henka_authoring_edge* source_edge = henka_authoring_mesh_get_edge(mesh, cuts[index].edge_id);
        if (source_edge != NULL && source_edge->hard)
        {
            henka_authoring_vertex_id target = cuts[index].other_endpoint;
            modeling_bevel_cut* other_cut = modeling_bevel_find_cut(
                cuts, cut_count, cuts[index].edge_id, cuts[index].other_endpoint);
            henka_authoring_edge_id target_edge = HENKA_AUTHORING_INVALID_ID;
            if (other_cut != NULL) target = other_cut->vertex_id;
            if (modeling_find_edge_for_pair(candidate, cuts[index].vertex_id, target, &target_edge) == HENKA_SUCCESS)
            {
                result = henka_authoring_mesh_set_edge_hard(candidate, target_edge, true);
                if (result != HENKA_SUCCESS) goto cleanup;
            }
        }
    }
    if (!henka_authoring_mesh_validate(candidate) || henka_authoring_mesh_get_counts(candidate).faces == 0U ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    if (result_vertex_capacity < cut_count || (cut_count > 0U && out_result_vertices == NULL))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    for (index = 0U; index < cut_count; ++index) out_result_vertices[index] = cuts[index].vertex_id;
    if (cut_count > 1U) qsort(out_result_vertices, cut_count, sizeof(*out_result_vertices), modeling_vertex_id_compare);
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_result_vertex_count = cut_count;
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_vertex_id = cut_count > 0U ? out_result_vertices[0] : HENKA_AUTHORING_INVALID_ID;
            out_report->created_faces = after.faces > before.faces ? after.faces - before.faces : 0U;
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    modeling_destroy_bevel_works(works, desc.max_faces, caps, vertex_count);
    henka_free(updates);
    henka_free(cuts);
    henka_free(selected);
    return result;
}

static henka_vec3 modeling_face_normal(
    const henka_authoring_mesh* mesh,
    const henka_authoring_face* face)
{
    double n[3];
    if (!henka_authoring_mesh_face_normal_area_internal(mesh, face, n))
        return (henka_vec3){0.0f, 0.0f, 0.0f};
    return (henka_vec3){(float)n[0], (float)n[1], (float)n[2]};
}

static bool modeling_face_is_valid(const henka_authoring_mesh* mesh, henka_authoring_face_id face_id)
{
    const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_id);
    return face != NULL && face->corner_count >= 3U;
}

henka_result henka_authoring_mesh_flip_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    henka_authoring_edge_id* out_new_edge_id,
    henka_authoring_modeling_report* out_report)
{
    const henka_authoring_edge* source_edge;
    const henka_authoring_face* first_face;
    const henka_authoring_face* second_face;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_loop_update updates[2] = {{0}, {0}};
    henka_authoring_vertex_id first_triangle[3];
    henka_authoring_vertex_id second_triangle[3];
    henka_vec2 first_uvs[3];
    henka_vec2 second_uvs[3];
    henka_authoring_vertex_id first_edge_start = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id first_edge_end = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id first_opposite = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id second_opposite = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id first_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id second_face_id = HENKA_AUTHORING_INVALID_ID;
    size_t first_edge_corner = SIZE_MAX;
    size_t second_edge_corner = SIZE_MAX;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_vec3 source_normal;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    size_t corner;

    if (out_new_edge_id != NULL) *out_new_edge_id = HENKA_AUTHORING_INVALID_ID;
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_edge_id == NULL ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (source_edge == NULL || source_edge->face_count != 2U ||
        source_edge->hard || source_edge->seam ||
        source_edge->faces[0] == HENKA_AUTHORING_INVALID_ID ||
        source_edge->faces[1] == HENKA_AUTHORING_INVALID_ID ||
        source_edge->faces[0] == source_edge->faces[1])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    first_face_id = source_edge->faces[0];
    second_face_id = source_edge->faces[1];
    first_face = henka_authoring_mesh_get_face(mesh, first_face_id);
    second_face = henka_authoring_mesh_get_face(mesh, second_face_id);
    if (first_face == NULL || second_face == NULL ||
        first_face->corner_count != 3U || second_face->corner_count != 3U ||
        first_face->material_region != second_face->material_region ||
        first_face->smooth != second_face->smooth)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (corner = 0U; corner < 3U; ++corner)
    {
        const henka_authoring_vertex_id first = first_face->vertices[corner];
        const henka_authoring_vertex_id second = first_face->vertices[(corner + 1U) % 3U];
        if ((first == source_edge->vertices[0] && second == source_edge->vertices[1]) ||
            (first == source_edge->vertices[1] && second == source_edge->vertices[0]))
        {
            first_edge_corner = corner;
            first_edge_start = first;
            first_edge_end = second;
            first_opposite = first_face->vertices[(corner + 2U) % 3U];
            break;
        }
    }
    if (first_edge_corner == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (corner = 0U; corner < 3U; ++corner)
    {
        const henka_authoring_vertex_id first = second_face->vertices[corner];
        const henka_authoring_vertex_id second = second_face->vertices[(corner + 1U) % 3U];
        if (first == first_edge_end && second == first_edge_start)
        {
            second_edge_corner = corner;
            second_opposite = second_face->vertices[(corner + 2U) % 3U];
            break;
        }
    }
    if (second_edge_corner == SIZE_MAX ||
        !modeling_uv_near(
            first_face->uvs[first_edge_corner],
            second_face->uvs[(second_edge_corner + 1U) % 3U]) ||
        !modeling_uv_near(
            first_face->uvs[(first_edge_corner + 1U) % 3U],
            second_face->uvs[second_edge_corner]) ||
        first_opposite == second_opposite ||
        first_opposite == first_edge_start || first_opposite == first_edge_end ||
        second_opposite == first_edge_start || second_opposite == first_edge_end ||
        modeling_find_edge_between_vertices(mesh, first_opposite, second_opposite) !=
            HENKA_AUTHORING_INVALID_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    first_triangle[0] = first_opposite;
    first_triangle[1] = first_edge_start;
    first_triangle[2] = second_opposite;
    first_uvs[0] = first_face->uvs[(first_edge_corner + 2U) % 3U];
    first_uvs[1] = first_face->uvs[first_edge_corner];
    first_uvs[2] = second_face->uvs[(second_edge_corner + 2U) % 3U];
    second_triangle[0] = first_opposite;
    second_triangle[1] = second_opposite;
    second_triangle[2] = first_edge_end;
    second_uvs[0] = first_face->uvs[(first_edge_corner + 2U) % 3U];
    second_uvs[1] = second_face->uvs[(second_edge_corner + 2U) % 3U];
    second_uvs[2] = first_face->uvs[(first_edge_corner + 1U) % 3U];
    source_normal = modeling_face_normal(mesh, first_face);
    if (!modeling_finite_vec3(source_normal) || henka_vec3_length(source_normal) <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (corner = 0U; corner < 2U; ++corner)
    {
        henka_authoring_vertex_id* triangle = corner == 0U ? first_triangle : second_triangle;
        henka_vec2* uvs = corner == 0U ? first_uvs : second_uvs;
        const henka_authoring_vertex* first_vertex = henka_authoring_mesh_get_vertex(mesh, triangle[0]);
        const henka_authoring_vertex* second_vertex = henka_authoring_mesh_get_vertex(mesh, triangle[1]);
        const henka_authoring_vertex* third_vertex = henka_authoring_mesh_get_vertex(mesh, triangle[2]);
        const henka_vec3 normal = first_vertex != NULL && second_vertex != NULL && third_vertex != NULL
            ? henka_vec3_cross(
                  henka_vec3_subtract(second_vertex->position, first_vertex->position),
                  henka_vec3_subtract(third_vertex->position, first_vertex->position))
            : (henka_vec3){0.0f, 0.0f, 0.0f};
        const float normal_length = henka_vec3_length(normal);
        const float alignment = henka_vec3_dot(normal, source_normal);
        if (first_vertex == NULL || second_vertex == NULL || third_vertex == NULL ||
            !modeling_finite_vec3(normal) || !isfinite(normal_length) ||
            normal_length <= 1.0e-7f || !isfinite(alignment) || fabsf(alignment) <= 1.0e-7f)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (alignment < 0.0f)
        {
            const henka_authoring_vertex_id swapped_vertex = triangle[1];
            const henka_vec2 swapped_uv = uvs[1];
            triangle[1] = triangle[2];
            triangle[2] = swapped_vertex;
            uvs[1] = uvs[2];
            uvs[2] = swapped_uv;
        }
    }

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    updates[0].face_id = first_face_id;
    updates[0].vertices = first_triangle;
    updates[0].uvs = first_uvs;
    updates[0].corner_count = 3U;
    updates[0].material_region = first_face->material_region;
    updates[0].smooth = first_face->smooth;
    updates[1].face_id = second_face_id;
    updates[1].vertices = second_triangle;
    updates[1].uvs = second_uvs;
    updates[1].corner_count = 3U;
    updates[1].material_region = second_face->material_region;
    updates[1].smooth = second_face->smooth;
    result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, updates, 2U);
    if (result != HENKA_SUCCESS || !henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = result == HENKA_SUCCESS ? HENKA_ERROR_INVALID_ARGUMENT : result;
        goto cleanup;
    }
    new_edge_id = modeling_find_edge_between_vertices(candidate, first_opposite, second_opposite);
    if (new_edge_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_edge(candidate, new_edge_id) == NULL ||
        henka_authoring_mesh_get_edge(candidate, new_edge_id)->face_count != 2U)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_new_edge_id = new_edge_id;
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL) out_report->primary_edge_id = new_edge_id;
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_flip_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id)
{
    return henka_authoring_mesh_flip_faces(mesh, &face_id, 1U, NULL);
}

henka_result henka_authoring_mesh_flip_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    size_t other_index;
    henka_result result;

    modeling_report_reset(out_report);
    if (mesh == NULL || face_ids == NULL || face_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (face_count > henka_authoring_mesh_get_desc(mesh).max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < face_count; ++index)
    {
        if (!modeling_face_is_valid(mesh, face_ids[index]))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            if (face_ids[other_index] == face_ids[index])
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < face_count; ++index)
    {
        result = henka_authoring_mesh_reverse_face_winding_internal(
            candidate, face_ids[index]);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL) out_report->primary_face_id = face_ids[0];
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

static henka_result modeling_add_offset_face(
    henka_authoring_mesh* mesh,
    const henka_authoring_face* source,
    henka_vec3 offset,
    henka_authoring_face_id* out_face_id)
{
    henka_authoring_vertex_id* vertices = NULL;
    size_t vertex_bytes;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    size_t corner;
    if (out_face_id != NULL)
    {
        *out_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || source == NULL || out_face_id == NULL ||
        source->corner_count < 3U ||
        source->corner_count > henka_authoring_mesh_get_desc(mesh).max_face_corners)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(
            source->corner_count, sizeof(*vertices), &vertex_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    vertices = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    if (vertices == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (corner = 0U; corner < source->corner_count; ++corner)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, source->vertices[corner]);
        if (vertex == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        result = henka_authoring_mesh_add_vertex(
            mesh, henka_vec3_add(vertex->position, offset), vertex->uv,
            vertex->material_region, &vertices[corner]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    result = henka_authoring_mesh_add_face(
        mesh, vertices, source->corner_count, source->material_region, source->smooth, out_face_id);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (corner = 0U; corner < source->corner_count; ++corner)
    {
        result = henka_authoring_mesh_set_face_corner_uv(
            mesh, *out_face_id, corner, source->uvs[corner]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
cleanup:
    henka_free(vertices);
    return result;
}

henka_result henka_authoring_mesh_create_plane(
    const henka_authoring_mesh_desc* desc,
    float width,
    float depth,
    henka_authoring_mesh** out_mesh)
{
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[4];
    henka_authoring_vertex_id face[] = {1U, 2U, 3U, 4U};
    henka_authoring_face_id face_id = HENKA_AUTHORING_INVALID_ID;
    size_t index;
    henka_result result;
    if (out_mesh != NULL)
    {
        *out_mesh = NULL;
    }
    if (out_mesh == NULL || !modeling_finite_scalar(width) || !modeling_finite_scalar(depth) ||
        width <= 0.0f || depth <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_create(desc, &mesh);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    {
        const float half_width = width * 0.5f;
        const float half_depth = depth * 0.5f;
        const henka_vec3 positions[4] = {
            {-half_width, 0.0f, -half_depth}, {half_width, 0.0f, -half_depth},
            {half_width, 0.0f, half_depth}, {-half_width, 0.0f, half_depth}};
        const henka_vec2 uvs[4] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
        for (index = 0U; index < 4U; ++index)
        {
            result = henka_authoring_mesh_add_vertex(mesh, positions[index], uvs[index], 0U, &vertices[index]);
            if (result != HENKA_SUCCESS)
            {
                henka_authoring_mesh_destroy(mesh);
                return result;
            }
        }
    }
    result = henka_authoring_mesh_add_face(mesh, face, 4U, 0U, true, &face_id);
    if (result == HENKA_SUCCESS)
    {
        /* Match the +Y front of the runtime plane and authoring grid,
         * preserving the canonical vertex, edge, and per-corner UV identities. */
        result = henka_authoring_mesh_reverse_face_winding_internal(mesh, face_id);
    }
    if (result != HENKA_SUCCESS || !henka_authoring_mesh_validate(mesh))
    {
        henka_authoring_mesh_destroy(mesh);
        return result == HENKA_SUCCESS ? HENKA_ERROR_UNKNOWN : result;
    }
    *out_mesh = mesh;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_create_box(
    const henka_authoring_mesh_desc* desc,
    float width,
    float height,
    float depth,
    henka_authoring_mesh** out_mesh)
{
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id vertices[8];
    const henka_authoring_vertex_id faces[6][4] = {
        {5U, 6U, 7U, 8U}, {4U, 3U, 2U, 1U}, {2U, 3U, 7U, 6U},
        {1U, 5U, 8U, 4U}, {4U, 8U, 7U, 3U}, {1U, 2U, 6U, 5U}};
    size_t index;
    size_t face_index;
    henka_result result;
    if (out_mesh != NULL)
    {
        *out_mesh = NULL;
    }
    if (out_mesh == NULL || !modeling_finite_scalar(width) || !modeling_finite_scalar(height) ||
        !modeling_finite_scalar(depth) || width <= 0.0f || height <= 0.0f || depth <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_create(desc, &mesh);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    {
        const float x = width * 0.5f;
        const float y = height * 0.5f;
        const float z = depth * 0.5f;
        const henka_vec3 positions[8] = {
            {-x, -y, -z}, {x, -y, -z}, {x, y, -z}, {-x, y, -z},
            {-x, -y, z}, {x, -y, z}, {x, y, z}, {-x, y, z}};
        for (index = 0U; index < 8U; ++index)
        {
            result = henka_authoring_mesh_add_vertex(mesh, positions[index],
                (henka_vec2){(positions[index].x / width) + 0.5f,
                    (positions[index].z / depth) + 0.5f}, 0U, &vertices[index]);
            if (result != HENKA_SUCCESS)
            {
                henka_authoring_mesh_destroy(mesh);
                return result;
            }
        }
    }
    for (face_index = 0U; face_index < 6U; ++face_index)
    {
        henka_authoring_vertex_id face_vertices[4];
        henka_authoring_face_id face_id;
        for (index = 0U; index < 4U; ++index)
        {
            face_vertices[index] = vertices[faces[face_index][index] - 1U];
        }
        result = henka_authoring_mesh_add_face(mesh, face_vertices, 4U, 0U, false, &face_id);
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(mesh);
            return result;
        }
    }
    *out_mesh = mesh;
    return HENKA_SUCCESS;
}

static bool modeling_primitive_segments_are_valid(size_t segments)
{
    return segments >= 3U;
}

static henka_result modeling_finish_primitive_constructor(
    henka_authoring_mesh* mesh,
    henka_authoring_mesh** out_mesh)
{
    if (mesh == NULL || out_mesh == NULL)
    {
        henka_authoring_mesh_destroy(mesh);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        henka_authoring_mesh_destroy(mesh);
        return HENKA_ERROR_UNKNOWN;
    }
    *out_mesh = mesh;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_create_cylinder(
    const henka_authoring_mesh_desc* desc,
    float radius,
    float height,
    size_t segments,
    henka_authoring_mesh** out_mesh)
{
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id* lower = NULL;
    henka_authoring_vertex_id* upper = NULL;
    henka_authoring_vertex_id* cap = NULL;
    henka_authoring_mesh_desc actual_desc;
    const float half_height = height * 0.5f;
    size_t id_bytes = 0U;
    size_t required_vertices = 0U;
    size_t required_edges = 0U;
    size_t required_faces = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_mesh != NULL)
    {
        *out_mesh = NULL;
    }
    if (out_mesh == NULL || !modeling_finite_scalar(radius) ||
        !modeling_finite_scalar(height) || radius <= 0.0f || height <= 0.0f ||
        !modeling_primitive_segments_are_valid(segments))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_authoring_mesh_create(desc, &mesh);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    actual_desc = henka_authoring_mesh_get_desc(mesh);
    if (!henka_checked_size_multiply(segments, sizeof(*lower), &id_bytes) ||
        !henka_checked_size_multiply(segments, 2U, &required_vertices) ||
        !henka_checked_size_multiply(segments, 3U, &required_edges) ||
        !henka_checked_size_add(segments, 2U, &required_faces) ||
        segments > actual_desc.max_face_corners ||
        required_vertices > actual_desc.max_vertices ||
        required_edges > actual_desc.max_edges ||
        required_faces > actual_desc.max_faces)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }

    lower = (henka_authoring_vertex_id*)henka_malloc(id_bytes);
    upper = (henka_authoring_vertex_id*)henka_malloc(id_bytes);
    cap = (henka_authoring_vertex_id*)henka_malloc(id_bytes);
    if (lower == NULL || upper == NULL || cap == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    for (index = 0U; index < segments; ++index)
    {
        const float fraction = (float)index / (float)segments;
        const float angle = 2.0f * HENKA_PI * fraction;
        const float x = radius * cosf(angle);
        const float z = radius * sinf(angle);
        result = henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){x, -half_height, z},
            (henka_vec2){fraction, 0.0f}, 0U, &lower[index]);
        if (result != HENKA_SUCCESS) goto cleanup;
        result = henka_authoring_mesh_add_vertex(
            mesh, (henka_vec3){x, half_height, z},
            (henka_vec2){fraction, 1.0f}, 0U, &upper[index]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }

    for (index = 0U; index < segments; ++index)
    {
        const size_t next = (index + 1U) % segments;
        const henka_authoring_vertex_id side[4] = {
            lower[index], upper[index], upper[next], lower[next]};
        result = henka_authoring_mesh_add_face(
            mesh, side, 4U, 0U, true, &(henka_authoring_face_id){0U});
        if (result != HENKA_SUCCESS) goto cleanup;
        cap[index] = lower[index];
    }
    result = henka_authoring_mesh_add_face(
        mesh, cap, segments, 0U, false, &(henka_authoring_face_id){0U});
    if (result != HENKA_SUCCESS) goto cleanup;
    for (index = 0U; index < segments; ++index)
    {
        cap[index] = upper[segments - 1U - index];
    }
    result = henka_authoring_mesh_add_face(
        mesh, cap, segments, 0U, false, &(henka_authoring_face_id){0U});
    if (result != HENKA_SUCCESS) goto cleanup;

    henka_free(cap);
    henka_free(upper);
    henka_free(lower);
    cap = NULL;
    upper = NULL;
    lower = NULL;
    return modeling_finish_primitive_constructor(mesh, out_mesh);

cleanup:
    henka_free(cap);
    henka_free(upper);
    henka_free(lower);
    henka_authoring_mesh_destroy(mesh);
    return result;
}

henka_result henka_authoring_mesh_create_cone(
    const henka_authoring_mesh_desc* desc,
    float radius,
    float height,
    size_t segments,
    henka_authoring_mesh** out_mesh)
{
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id* base = NULL;
    henka_authoring_vertex_id apex = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_desc actual_desc;
    const float half_height = height * 0.5f;
    size_t id_bytes = 0U;
    size_t required_vertices = 0U;
    size_t required_edges = 0U;
    size_t required_faces = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_mesh != NULL)
    {
        *out_mesh = NULL;
    }
    if (out_mesh == NULL || !modeling_finite_scalar(radius) ||
        !modeling_finite_scalar(height) || radius <= 0.0f || height <= 0.0f ||
        !modeling_primitive_segments_are_valid(segments))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_authoring_mesh_create(desc, &mesh);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    actual_desc = henka_authoring_mesh_get_desc(mesh);
    if (!henka_checked_size_multiply(segments, sizeof(*base), &id_bytes) ||
        !henka_checked_size_add(segments, 1U, &required_vertices) ||
        !henka_checked_size_multiply(segments, 2U, &required_edges) ||
        !henka_checked_size_add(segments, 1U, &required_faces) ||
        segments > actual_desc.max_face_corners ||
        required_vertices > actual_desc.max_vertices ||
        required_edges > actual_desc.max_edges ||
        required_faces > actual_desc.max_faces)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }

    base = (henka_authoring_vertex_id*)henka_malloc(id_bytes);
    if (base == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    for (index = 0U; index < segments; ++index)
    {
        const float fraction = (float)index / (float)segments;
        const float angle = 2.0f * HENKA_PI * fraction;
        result = henka_authoring_mesh_add_vertex(
            mesh,
            (henka_vec3){
                radius * cosf(angle), -half_height, radius * sinf(angle)},
            (henka_vec2){fraction, 0.0f}, 0U, &base[index]);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    result = henka_authoring_mesh_add_vertex(
        mesh, (henka_vec3){0.0f, half_height, 0.0f},
        (henka_vec2){0.5f, 1.0f}, 0U, &apex);
    if (result != HENKA_SUCCESS) goto cleanup;

    for (index = 0U; index < segments; ++index)
    {
        const size_t next = (index + 1U) % segments;
        const henka_authoring_vertex_id side[3] = {
            base[index], apex, base[next]};
        result = henka_authoring_mesh_add_face(
            mesh, side, 3U, 0U, true, &(henka_authoring_face_id){0U});
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    result = henka_authoring_mesh_add_face(
        mesh, base, segments, 0U, false, &(henka_authoring_face_id){0U});
    if (result != HENKA_SUCCESS) goto cleanup;

    henka_free(base);
    base = NULL;
    return modeling_finish_primitive_constructor(mesh, out_mesh);

cleanup:
    henka_free(base);
    henka_authoring_mesh_destroy(mesh);
    return result;
}

henka_result henka_authoring_mesh_create_uv_sphere(
    const henka_authoring_mesh_desc* desc,
    float radius,
    size_t longitude_segments,
    size_t latitude_segments,
    henka_authoring_mesh** out_mesh)
{
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id* previous = NULL;
    henka_authoring_vertex_id* current = NULL;
    henka_authoring_vertex_id top = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id bottom = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_mesh_desc actual_desc;
    size_t ring_bytes = 0U;
    size_t ring_count = 0U;
    size_t required_vertices = 0U;
    size_t required_edges = 0U;
    size_t required_faces = 0U;
    size_t twice_latitude = 0U;
    size_t edge_factor = 0U;
    size_t latitude;
    size_t longitude;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_mesh != NULL)
    {
        *out_mesh = NULL;
    }
    if (out_mesh == NULL || !modeling_finite_scalar(radius) || radius <= 0.0f ||
        !modeling_primitive_segments_are_valid(longitude_segments) ||
        !modeling_primitive_segments_are_valid(latitude_segments))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_authoring_mesh_create(desc, &mesh);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    actual_desc = henka_authoring_mesh_get_desc(mesh);
    ring_count = latitude_segments - 1U;
    if (!henka_checked_size_multiply(
            longitude_segments, sizeof(*previous), &ring_bytes) ||
        !henka_checked_size_multiply(
            ring_count, longitude_segments, &required_vertices) ||
        !henka_checked_size_add(required_vertices, 2U, &required_vertices) ||
        !henka_checked_size_multiply(
            latitude_segments, longitude_segments, &required_faces) ||
        !henka_checked_size_multiply(latitude_segments, 2U, &twice_latitude) ||
        twice_latitude == 0U ||
        !henka_checked_size_multiply(
            twice_latitude - 1U, longitude_segments, &required_edges) ||
        actual_desc.max_face_corners < 4U ||
        required_vertices > actual_desc.max_vertices ||
        required_edges > actual_desc.max_edges ||
        required_faces > actual_desc.max_faces)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    edge_factor = twice_latitude - 1U;
    (void)edge_factor;

    previous = (henka_authoring_vertex_id*)henka_malloc(ring_bytes);
    current = (henka_authoring_vertex_id*)henka_malloc(ring_bytes);
    if (previous == NULL || current == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    result = henka_authoring_mesh_add_vertex(
        mesh, (henka_vec3){0.0f, radius, 0.0f},
        (henka_vec2){0.5f, 0.0f}, 0U, &top);
    if (result != HENKA_SUCCESS) goto cleanup;

    for (latitude = 1U; latitude < latitude_segments; ++latitude)
    {
        const float vertical_fraction =
            (float)latitude / (float)latitude_segments;
        const float polar = HENKA_PI * vertical_fraction;
        const float ring_radius = radius * sinf(polar);
        const float y = radius * cosf(polar);
        henka_authoring_vertex_id* swap;

        for (longitude = 0U; longitude < longitude_segments; ++longitude)
        {
            const float horizontal_fraction =
                (float)longitude / (float)longitude_segments;
            const float angle = 2.0f * HENKA_PI * horizontal_fraction;
            result = henka_authoring_mesh_add_vertex(
                mesh,
                (henka_vec3){
                    ring_radius * cosf(angle), y, ring_radius * sinf(angle)},
                (henka_vec2){horizontal_fraction, vertical_fraction},
                0U, &current[longitude]);
            if (result != HENKA_SUCCESS) goto cleanup;
        }

        if (latitude == 1U)
        {
            for (longitude = 0U; longitude < longitude_segments; ++longitude)
            {
                const size_t next = (longitude + 1U) % longitude_segments;
                const henka_authoring_vertex_id face[3] = {
                    top, current[next], current[longitude]};
                result = henka_authoring_mesh_add_face(
                    mesh, face, 3U, 0U, true,
                    &(henka_authoring_face_id){0U});
                if (result != HENKA_SUCCESS) goto cleanup;
            }
        }
        else
        {
            for (longitude = 0U; longitude < longitude_segments; ++longitude)
            {
                const size_t next = (longitude + 1U) % longitude_segments;
                const henka_authoring_vertex_id face[4] = {
                    previous[longitude], previous[next],
                    current[next], current[longitude]};
                result = henka_authoring_mesh_add_face(
                    mesh, face, 4U, 0U, true,
                    &(henka_authoring_face_id){0U});
                if (result != HENKA_SUCCESS) goto cleanup;
            }
        }

        swap = previous;
        previous = current;
        current = swap;
    }

    result = henka_authoring_mesh_add_vertex(
        mesh, (henka_vec3){0.0f, -radius, 0.0f},
        (henka_vec2){0.5f, 1.0f}, 0U, &bottom);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (longitude = 0U; longitude < longitude_segments; ++longitude)
    {
        const size_t next = (longitude + 1U) % longitude_segments;
        const henka_authoring_vertex_id face[3] = {
            previous[longitude], previous[next], bottom};
        result = henka_authoring_mesh_add_face(
            mesh, face, 3U, 0U, true, &(henka_authoring_face_id){0U});
        if (result != HENKA_SUCCESS) goto cleanup;
    }

    henka_free(current);
    henka_free(previous);
    current = NULL;
    previous = NULL;
    return modeling_finish_primitive_constructor(mesh, out_mesh);

cleanup:
    henka_free(current);
    henka_free(previous);
    henka_authoring_mesh_destroy(mesh);
    return result;
}

static bool modeling_quad_sphere_counts(
    size_t subdivisions,
    size_t* out_vertices,
    size_t* out_edges,
    size_t* out_faces)
{
    size_t square;
    size_t vertices;
    size_t edges;
    size_t faces;

    if (subdivisions == 0U || out_vertices == NULL || out_edges == NULL ||
        out_faces == NULL ||
        !henka_checked_size_multiply(subdivisions, subdivisions, &square) ||
        !henka_checked_size_multiply(square, 6U, &faces) ||
        !henka_checked_size_add(faces, 2U, &vertices) ||
        !henka_checked_size_multiply(square, 12U, &edges))
    {
        return false;
    }

    *out_vertices = vertices;
    *out_edges = edges;
    *out_faces = faces;
    return true;
}

static bool modeling_quad_sphere_surface_index(
    size_t subdivisions,
    size_t x,
    size_t y,
    size_t z,
    size_t* out_index)
{
    size_t side;
    size_t plane_stride;
    size_t vertex_count;
    size_t edge_count;
    size_t face_count;
    size_t index;
    size_t offset;
    size_t ring_stride;
    size_t perimeter_offset;
    size_t y_offset;

    if (out_index == NULL || subdivisions == 0U || x > subdivisions ||
        y > subdivisions || z > subdivisions ||
        (x > 0U && x < subdivisions && y > 0U && y < subdivisions &&
         z > 0U && z < subdivisions))
    {
        return false;
    }
    if (!modeling_quad_sphere_counts(
            subdivisions, &vertex_count, &edge_count, &face_count) ||
        !henka_checked_size_add(subdivisions, 1U, &side) ||
        !henka_checked_size_multiply(side, side, &plane_stride))
    {
        return false;
    }

    if (z == 0U)
    {
        if (!henka_checked_size_multiply(y, side, &index) ||
            !henka_checked_size_add(index, x, &index))
        {
            return false;
        }
    }
    else if (z == subdivisions)
    {
        if (!henka_checked_size_multiply(y, side, &offset) ||
            !henka_checked_size_add(offset, x, &offset) ||
            !henka_checked_size_add(plane_stride, offset, &index))
        {
            return false;
        }
    }
    else
    {
        if (!henka_checked_size_multiply(4U, subdivisions, &ring_stride) ||
            !henka_checked_size_multiply(z - 1U, ring_stride, &offset) ||
            !henka_checked_size_multiply(2U, plane_stride, &index) ||
            !henka_checked_size_add(index, offset, &index))
        {
            return false;
        }
        if (y == 0U)
        {
            offset = x;
        }
        else if (y == subdivisions)
        {
            if (!henka_checked_size_add(side, x, &offset))
            {
                return false;
            }
        }
        else
        {
            if (!henka_checked_size_multiply(2U, side, &perimeter_offset) ||
                !henka_checked_size_multiply(2U, y - 1U, &y_offset) ||
                !henka_checked_size_add(
                    perimeter_offset, y_offset, &offset) ||
                (x != 0U && !henka_checked_size_add(offset, 1U, &offset)))
            {
                return false;
            }
        }
        if (!henka_checked_size_add(index, offset, &index))
        {
            return false;
        }
    }

    if (index >= vertex_count)
    {
        return false;
    }
    *out_index = index;
    return true;
}

static henka_result modeling_quad_sphere_add_vertex(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id* vertex_ids,
    size_t subdivisions,
    float radius,
    size_t x,
    size_t y,
    size_t z)
{
    const float scale = 2.0f / (float)subdivisions;
    const henka_vec3 direction = {
        -1.0f + scale * (float)x,
        -1.0f + scale * (float)y,
        -1.0f + scale * (float)z};
    const float direction_length = henka_vec3_length(direction);
    const float radial_scale = radius / direction_length;
    const henka_vec3 position = {
        direction.x * radial_scale,
        direction.y * radial_scale,
        direction.z * radial_scale};
    const float unit_y = fmaxf(-1.0f, fminf(1.0f, position.y / radius));
    const henka_vec2 uv = {
        atan2f(position.z, position.x) / (2.0f * HENKA_PI) + 0.5f,
        acosf(unit_y) / HENKA_PI};
    size_t vertex_index;

    if (!modeling_quad_sphere_surface_index(
            subdivisions, x, y, z, &vertex_index))
    {
        return HENKA_ERROR_UNKNOWN;
    }
    return henka_authoring_mesh_add_vertex(
        mesh, position, uv, 0U, &vertex_ids[vertex_index]);
}

static henka_result modeling_quad_sphere_add_face(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t subdivisions,
    size_t face_index,
    size_t u,
    size_t v)
{
    size_t coordinates[4][3];
    henka_authoring_vertex_id vertices[4];
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    const float u0 = (float)u / (float)subdivisions;
    const float u1 = (float)(u + 1U) / (float)subdivisions;
    const float v0 = (float)v / (float)subdivisions;
    const float v1 = (float)(v + 1U) / (float)subdivisions;
    const float local_u[4] = {u0, u1, u1, u0};
    const float local_v[4] = {v0, v0, v1, v1};
    const size_t atlas_column = face_index % 3U;
    const size_t atlas_row = face_index / 3U;
    size_t corner;
    henka_result result;

    switch (face_index)
    {
        case 0U:
            memcpy(coordinates, (size_t[4][3]){
                {subdivisions, u, v},
                {subdivisions, u + 1U, v},
                {subdivisions, u + 1U, v + 1U},
                {subdivisions, u, v + 1U}}, sizeof(coordinates));
            break;
        case 1U:
            memcpy(coordinates, (size_t[4][3]){
                {0U, v, u},
                {0U, v, u + 1U},
                {0U, v + 1U, u + 1U},
                {0U, v + 1U, u}}, sizeof(coordinates));
            break;
        case 2U:
            memcpy(coordinates, (size_t[4][3]){
                {v, subdivisions, u},
                {v, subdivisions, u + 1U},
                {v + 1U, subdivisions, u + 1U},
                {v + 1U, subdivisions, u}}, sizeof(coordinates));
            break;
        case 3U:
            memcpy(coordinates, (size_t[4][3]){
                {u, 0U, v},
                {u + 1U, 0U, v},
                {u + 1U, 0U, v + 1U},
                {u, 0U, v + 1U}}, sizeof(coordinates));
            break;
        case 4U:
            memcpy(coordinates, (size_t[4][3]){
                {u, v, subdivisions},
                {u + 1U, v, subdivisions},
                {u + 1U, v + 1U, subdivisions},
                {u, v + 1U, subdivisions}}, sizeof(coordinates));
            break;
        case 5U:
            memcpy(coordinates, (size_t[4][3]){
                {v, u, 0U},
                {v, u + 1U, 0U},
                {v + 1U, u + 1U, 0U},
                {v + 1U, u, 0U}}, sizeof(coordinates));
            break;
        default:
            return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (corner = 0U; corner < 4U; ++corner)
    {
        size_t vertex_index;
        if (!modeling_quad_sphere_surface_index(
                subdivisions,
                coordinates[corner][0],
                coordinates[corner][1],
                coordinates[corner][2],
                &vertex_index) ||
            vertex_ids[vertex_index] == HENKA_AUTHORING_INVALID_ID)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        vertices[corner] = vertex_ids[vertex_index];
    }

    result = henka_authoring_mesh_add_face(
        mesh, vertices, 4U, 0U, true, &new_face_id);
    for (corner = 0U; result == HENKA_SUCCESS && corner < 4U; ++corner)
    {
        const henka_vec2 uv = {
            ((float)atlas_column + local_u[corner]) / 3.0f,
            ((float)atlas_row + local_v[corner]) / 2.0f};
        result = henka_authoring_mesh_set_face_corner_uv(
            mesh, new_face_id, corner, uv);
    }
    return result;
}

henka_result henka_authoring_mesh_create_quad_sphere(
    const henka_authoring_mesh_desc* desc,
    float radius,
    size_t subdivisions,
    henka_authoring_mesh** out_mesh)
{
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id* vertex_ids = NULL;
    size_t vertex_count;
    size_t edge_count;
    size_t face_count;
    size_t vertex_bytes;
    size_t x;
    size_t y;
    size_t z;
    size_t u;
    size_t v;
    size_t face_index;
    henka_result result;

    if (out_mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_mesh = NULL;
    if (desc == NULL || !modeling_finite_scalar(radius) || radius <= 0.0f ||
        subdivisions == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!modeling_quad_sphere_counts(
            subdivisions, &vertex_count, &edge_count, &face_count) ||
        vertex_count > desc->max_vertices || edge_count > desc->max_edges ||
        face_count > desc->max_faces || desc->max_face_corners < 4U ||
        !henka_checked_size_multiply(
            vertex_count, sizeof(*vertex_ids), &vertex_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }

    result = henka_authoring_mesh_create(desc, &mesh);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    vertex_ids = henka_malloc(vertex_bytes);
    if (vertex_ids == NULL)
    {
        henka_authoring_mesh_destroy(mesh);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memset(vertex_ids, 0xff, vertex_bytes);

    for (y = 0U; result == HENKA_SUCCESS && y <= subdivisions; ++y)
    {
        for (x = 0U; result == HENKA_SUCCESS && x <= subdivisions; ++x)
        {
            result = modeling_quad_sphere_add_vertex(
                mesh, vertex_ids, subdivisions, radius, x, y, 0U);
            if (result == HENKA_SUCCESS)
            {
                result = modeling_quad_sphere_add_vertex(
                    mesh, vertex_ids, subdivisions, radius, x, y, subdivisions);
            }
        }
    }
    for (z = 1U; result == HENKA_SUCCESS && z < subdivisions; ++z)
    {
        for (x = 0U; result == HENKA_SUCCESS && x <= subdivisions; ++x)
        {
            result = modeling_quad_sphere_add_vertex(
                mesh, vertex_ids, subdivisions, radius, x, 0U, z);
            if (result == HENKA_SUCCESS)
            {
                result = modeling_quad_sphere_add_vertex(
                    mesh, vertex_ids, subdivisions, radius, x, subdivisions, z);
            }
        }
        for (y = 1U; result == HENKA_SUCCESS && y < subdivisions; ++y)
        {
            result = modeling_quad_sphere_add_vertex(
                mesh, vertex_ids, subdivisions, radius, 0U, y, z);
            if (result == HENKA_SUCCESS)
            {
                result = modeling_quad_sphere_add_vertex(
                    mesh, vertex_ids, subdivisions, radius, subdivisions, y, z);
            }
        }
    }

    for (face_index = 0U; result == HENKA_SUCCESS && face_index < 6U;
         ++face_index)
    {
        for (v = 0U; result == HENKA_SUCCESS && v < subdivisions; ++v)
        {
            for (u = 0U; result == HENKA_SUCCESS && u < subdivisions; ++u)
            {
                result = modeling_quad_sphere_add_face(
                    mesh, vertex_ids, subdivisions, face_index, u, v);
            }
        }
    }

    henka_free(vertex_ids);
    if (result != HENKA_SUCCESS)
    {
        henka_authoring_mesh_destroy(mesh);
        return result;
    }
    return modeling_finish_primitive_constructor(mesh, out_mesh);
}

henka_result henka_authoring_mesh_duplicate_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_vec3 offset,
    henka_authoring_face_id* out_face_id)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;
    if (out_face_id != NULL)
    {
        *out_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_face_id == NULL || !modeling_finite_vec3(offset) ||
        !modeling_face_is_valid(mesh, face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = modeling_add_offset_face(candidate,
            henka_authoring_mesh_get_face(candidate, face_id), offset, &new_face_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_face_id = new_face_id;
    }
    return result;
}

/* Map a generated wall strip from its authoritative source face edge.
 * Retain the source edge's UV direction and texel density, extending in the
 * perpendicular chart direction by the actual extrusion distance. A source
 * edge with no chart length cannot supply a scale; give only that new wall
 * an independent metre-space chart rather than modifying source/cap UVs. */
henka_result henka_authoring_mesh_wall_uvs_internal(const henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id ids[4],henka_vec2 first_uv,henka_vec2 second_uv,
    henka_vec2 out[4])
{
    const henka_authoring_vertex* v[4];
    for(size_t i=0U;i<4U;++i)
    {
        v[i]=henka_authoring_mesh_get_vertex(mesh,ids[i]);
        if(!v[i] || !modeling_finite_vec3(v[i]->position)) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    const henka_vec3 a=v[0]->position,b=v[1]->position,c=v[2]->position,d=v[3]->position;
    const double ex=(double)b.x-a.x,ey=(double)b.y-a.y,ez=(double)b.z-a.z;
    const double width=hypot(hypot(ex,ey),ez);
    if(!isfinite(width)||width<=0.0) return HENKA_ERROR_INVALID_ARGUMENT;
    const double nx=ex/width,ny=ey/width,nz=ez/width;
    const double ax=(double)d.x-a.x,ay=(double)d.y-a.y,az=(double)d.z-a.z;
    const double bx=(double)c.x-b.x,by=(double)c.y-b.y,bz=(double)c.z-b.z;
    /* Resolve skewed extrusion into longitudinal and perpendicular physical
     * displacement rather than treating the whole slanted edge as height. */
    const double along0=nx*ax+ny*ay+nz*az,along1=nx*bx+ny*by+nz*bz;
    const double h0=hypot(hypot(ny*az-nz*ay,nz*ax-nx*az),nx*ay-ny*ax);
    const double h1=hypot(hypot(ny*bz-nz*by,nz*bx-nx*bz),nx*by-ny*bx);
    if(!isfinite(h0)||!isfinite(h1)||h0<=0.0||h1<=0.0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    double x0=first_uv.x,y0=first_uv.y,x1=second_uv.x,y1=second_uv.y;
    double du=x1-x0,dv=y1-y0;
    if(du==0.0&&dv==0.0)
    {
        x0=0.0;y0=0.0;x1=width;y1=0.0;du=width;dv=0.0;
    }
    const double xu=du/width,yv=dv/width;
    const double x[4]={x0,x1,x1+xu*along1-yv*h1,x0+xu*along0-yv*h0};
    const double y[4]={y0,y1,y1+yv*along1+xu*h1,y0+yv*along0+xu*h0};
    henka_vec2 uv[4];
    for(size_t i=0U;i<4U;++i)
    {
        if(!isfinite(x[i])||!isfinite(y[i])||fabs(x[i])>FLT_MAX||fabs(y[i])>FLT_MAX)
            return HENKA_ERROR_LIMIT;
        uv[i]=(henka_vec2){(float)x[i],(float)y[i]};
    }
    /* A mathematically positive chart can still collapse when represented
     * as binary32. Reject that candidate rather than publishing zero area. */
    const double u=(double)uv[1].x-uv[0].x,w=(double)uv[1].y-uv[0].y;
    const double area0=u*((double)uv[3].y-uv[0].y)-w*((double)uv[3].x-uv[0].x);
    const double area1=u*((double)uv[2].y-uv[1].y)-w*((double)uv[2].x-uv[1].x);
    if(!(area0>0.0)||!(area1>0.0))return HENKA_ERROR_LIMIT;
    memcpy(out,uv,sizeof(uv));
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_extrude_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    float distance,
    henka_authoring_face_id* out_face_id)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id* original = NULL;
    henka_authoring_vertex_id* duplicated = NULL;
    henka_vec2* source_uvs = NULL;
    const henka_authoring_face* source;
    henka_vec3 offset;
    size_t corner_count = 0U;
    size_t vertex_bytes = 0U;
    size_t uv_bytes = 0U;
    uint32_t material_region;
    bool smooth;
    bool replace_source;
    size_t corner;
    henka_result result;
    if (out_face_id != NULL)
    {
        *out_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_face_id == NULL || !modeling_finite_scalar(distance) ||
        !modeling_face_is_valid(mesh, face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source = henka_authoring_mesh_get_face(mesh, face_id);
    if (source->corner_count > henka_authoring_mesh_get_desc(mesh).max_face_corners ||
        !henka_checked_size_multiply(
            source->corner_count, sizeof(*original), &vertex_bytes) ||
        !henka_checked_size_multiply(
            source->corner_count, sizeof(*source_uvs), &uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    original = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    duplicated = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    source_uvs = (henka_vec2*)henka_malloc(uv_bytes);
    if (original == NULL || duplicated == NULL || source_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (corner = 0U; corner < source->corner_count; ++corner)
    {
        original[corner] = source->vertices[corner];
        source_uvs[corner] = source->uvs[corner];
    }
    corner_count = source->corner_count;
    material_region = source->material_region;
    smooth = source->smooth;
    replace_source = false;
    for (corner = 0U; corner < corner_count; ++corner)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, source->edges[corner]);
        if (edge != NULL && edge->face_count > 1U)
        {
            replace_source = true;
            break;
        }
    }
    const henka_vec3 normal = modeling_face_normal(mesh, source);
    if (henka_vec3_length(normal) == 0.0f)
    { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
    offset = henka_vec3_scale(normal, distance);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    result = replace_source ? henka_authoring_mesh_remove_face(candidate, face_id) : HENKA_SUCCESS;
    {
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (corner = 0U; corner < corner_count; ++corner)
        {
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(candidate, original[corner]);
            result = henka_authoring_mesh_add_vertex(candidate,
                henka_vec3_add(vertex->position, offset), vertex->uv, vertex->material_region, &duplicated[corner]);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        for (corner = 0U; corner < corner_count; ++corner)
        {
            henka_authoring_vertex_id side[4] = {
                original[corner], original[(corner + 1U) % corner_count],
                duplicated[(corner + 1U) % corner_count], duplicated[corner]};
            henka_vec2 side_uvs[4];
            result=henka_authoring_mesh_wall_uvs_internal(candidate,side,source_uvs[corner],
                source_uvs[(corner+1U)%corner_count],side_uvs);
            if (result!=HENKA_SUCCESS) goto cleanup;
            result = henka_authoring_mesh_add_face(candidate, side, 4U, material_region, false, &new_face_id);
            for(size_t k=0U;result==HENKA_SUCCESS&&k<4U;++k)
                result=henka_authoring_mesh_set_face_corner_uv(candidate,new_face_id,k,side_uvs[k]);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        result = henka_authoring_mesh_add_face(candidate, duplicated, corner_count,
            material_region, smooth, &new_face_id);
        for (corner = 0U; result == HENKA_SUCCESS && corner < corner_count; ++corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, new_face_id, corner, source_uvs[corner]);
        }
    }
cleanup:
    henka_free(source_uvs);
    henka_free(duplicated);
    henka_free(original);
    if (result == HENKA_SUCCESS)
    {
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_face_id = new_face_id;
    }
    return result;
}

typedef struct modeling_face_region_face
{
    henka_authoring_face_id face_id;
    henka_authoring_face_id cap_id;
    size_t selection_index;
    size_t corner_count;
    henka_authoring_vertex_id* vertices;
    henka_authoring_vertex_id* duplicate_vertices;
    henka_vec2* uvs;
    uint32_t material_region;
    bool smooth;
} modeling_face_region_face;

typedef struct modeling_face_region_vertex
{
    henka_authoring_vertex_id original_id;
    henka_authoring_vertex_id duplicate_id;
} modeling_face_region_vertex;

typedef struct modeling_face_region_boundary
{
    size_t face_index;
    size_t corner;
    henka_authoring_edge_id edge_id;
    henka_authoring_vertex_id first_vertex;
    henka_authoring_vertex_id second_vertex;
    henka_vec2 first_uv;
    henka_vec2 second_uv;
    uint32_t material_region;
    bool hard;
    bool seam;
} modeling_face_region_boundary;

static bool modeling_face_region_contains(
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_face_id face_id)
{
    size_t index;
    for (index = 0U; index < face_count; ++index)
    {
        if (face_ids[index] == face_id) return true;
    }
    return false;
}

static size_t modeling_face_region_vertex_index(
    const modeling_face_region_vertex* vertices,
    size_t vertex_count,
    henka_authoring_vertex_id vertex_id)
{
    size_t index;
    for (index = 0U; index < vertex_count; ++index)
    {
        if (vertices[index].original_id == vertex_id) return index;
    }
    return SIZE_MAX;
}

static bool modeling_face_region_has_boundary_edge(
    const modeling_face_region_boundary* boundaries,
    size_t boundary_count,
    henka_authoring_edge_id edge_id)
{
    size_t index;
    for (index = 0U; index < boundary_count; ++index)
    {
        if (boundaries[index].edge_id == edge_id) return true;
    }
    return false;
}

static henka_result modeling_extrude_face_region(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    float distance,
    henka_authoring_face_id* out_cap_ids,
    size_t cap_capacity,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh_desc desc = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_face_id* sorted_face_ids = NULL;
    modeling_face_region_face* faces = NULL;
    modeling_face_region_vertex* vertices = NULL;
    henka_authoring_vertex_id* face_vertex_ids = NULL;
    henka_authoring_vertex_id* face_duplicate_ids = NULL;
    henka_vec2* face_uvs = NULL;
    modeling_face_region_boundary* boundaries = NULL;
    henka_authoring_face_loop_update* updates = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_vec3 normal_sum = {0.0f, 0.0f, 0.0f};
    henka_vec3 offset;
    size_t face_corner_capacity;
    size_t selected_corner_count = 0U;
    size_t face_corner_offset = 0U;
    size_t face_ids_bytes;
    size_t faces_bytes;
    size_t vertices_bytes;
    size_t face_vertex_ids_bytes;
    size_t face_duplicate_ids_bytes;
    size_t face_uvs_bytes;
    size_t boundaries_bytes;
    size_t updates_bytes;
    size_t face_index;
    size_t vertex_count = 0U;
    size_t boundary_count = 0U;
    henka_authoring_face_id primary_face_id = HENKA_AUTHORING_INVALID_ID;
    bool touches_unselected_surface = false;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || face_ids == NULL || face_count == 0U ||
        !modeling_finite_scalar(distance) || distance == 0.0f ||
        !henka_authoring_mesh_validate(mesh) || !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (out_cap_ids != NULL && cap_capacity < face_count)
        return HENKA_ERROR_LIMIT;
    desc = henka_authoring_mesh_get_desc(mesh);
    if (face_count > desc.max_faces || desc.max_face_corners == 0U)
    {
        return HENKA_ERROR_LIMIT;
    }
    face_corner_capacity = desc.max_face_corners;
    if (!henka_checked_size_multiply(face_count, sizeof(*sorted_face_ids), &face_ids_bytes) ||
        !henka_checked_size_multiply(face_count, sizeof(*faces), &faces_bytes) ||
        !henka_checked_size_multiply(face_count, sizeof(*updates), &updates_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    sorted_face_ids = henka_malloc(face_ids_bytes);
    if (sorted_face_ids == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    memcpy(sorted_face_ids, face_ids, face_count * sizeof(*sorted_face_ids));
    qsort(sorted_face_ids, face_count, sizeof(*sorted_face_ids), modeling_vertex_id_compare);
    for (face_index = 0U; face_index < face_count; ++face_index)
    {
        const henka_authoring_face* source = henka_authoring_mesh_get_face(
            mesh, sorted_face_ids[face_index]);
        if (source == NULL || source->corner_count < 3U ||
            source->corner_count > face_corner_capacity ||
            (face_index > 0U && sorted_face_ids[face_index] == sorted_face_ids[face_index - 1U]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (source->corner_count > SIZE_MAX - selected_corner_count)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        selected_corner_count += source->corner_count;
    }
    if (!henka_checked_size_multiply(selected_corner_count, sizeof(*vertices), &vertices_bytes) ||
        !henka_checked_size_multiply(
            selected_corner_count, sizeof(*face_vertex_ids), &face_vertex_ids_bytes) ||
        !henka_checked_size_multiply(
            selected_corner_count, sizeof(*face_duplicate_ids), &face_duplicate_ids_bytes) ||
        !henka_checked_size_multiply(selected_corner_count, sizeof(*face_uvs), &face_uvs_bytes) ||
        !henka_checked_size_multiply(selected_corner_count, sizeof(*boundaries), &boundaries_bytes))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    faces = henka_malloc(faces_bytes);
    vertices = henka_malloc(vertices_bytes);
    face_vertex_ids = henka_malloc(face_vertex_ids_bytes);
    face_duplicate_ids = henka_malloc(face_duplicate_ids_bytes);
    face_uvs = henka_malloc(face_uvs_bytes);
    boundaries = henka_malloc(boundaries_bytes);
    updates = henka_malloc(updates_bytes);
    if (faces == NULL || vertices == NULL || face_vertex_ids == NULL ||
        face_duplicate_ids == NULL || face_uvs == NULL || boundaries == NULL || updates == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    memset(faces, 0, faces_bytes);
    memset(vertices, 0, vertices_bytes);
    memset(boundaries, 0, boundaries_bytes);
    memset(updates, 0, updates_bytes);
    if (out_cap_ids != NULL)
    {
        for (face_index = 0U; face_index < face_count; ++face_index)
        {
            const henka_authoring_face_id* sorted_id = bsearch(
                &face_ids[face_index], sorted_face_ids, face_count,
                sizeof(*sorted_face_ids), modeling_vertex_id_compare);
            if (sorted_id == NULL) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
            faces[(size_t)(sorted_id - sorted_face_ids)].selection_index = face_index;
        }
    }
    for (face_index = 0U; face_index < face_count; ++face_index)
    {
        const henka_authoring_face* source = henka_authoring_mesh_get_face(
            mesh, sorted_face_ids[face_index]);
        size_t corner;
        if (source == NULL || source->corner_count < 3U ||
            source->corner_count > face_corner_capacity)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        faces[face_index].face_id = source->id;
        faces[face_index].corner_count = source->corner_count;
        faces[face_index].vertices = &face_vertex_ids[face_corner_offset];
        faces[face_index].duplicate_vertices = &face_duplicate_ids[face_corner_offset];
        faces[face_index].uvs = &face_uvs[face_corner_offset];
        faces[face_index].material_region = source->material_region;
        faces[face_index].smooth = source->smooth;
        for (corner = 0U; corner < source->corner_count; ++corner)
        {
            const henka_authoring_vertex_id vertex_id = source->vertices[corner];
            const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, vertex_id);
            size_t vertex_index = modeling_face_region_vertex_index(vertices, vertex_count, vertex_id);
            if (vertex == NULL || !modeling_finite_vec3(vertex->position) ||
                !modeling_finite_scalar(source->uvs[corner].x) ||
                !modeling_finite_scalar(source->uvs[corner].y))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            faces[face_index].vertices[corner] = vertex_id;
            faces[face_index].uvs[corner] = source->uvs[corner];
            if (vertex_index == SIZE_MAX)
            {
                vertices[vertex_count].original_id = vertex_id;
                vertices[vertex_count].duplicate_id = HENKA_AUTHORING_INVALID_ID;
                ++vertex_count;
            }
        }
        face_corner_offset += source->corner_count;
        normal_sum = henka_vec3_add(normal_sum, modeling_face_normal(mesh, source));
    }
    if (!modeling_finite_vec3(normal_sum) || henka_vec3_length(normal_sum) <= 1.0e-7f)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    offset = henka_vec3_scale(henka_vec3_normalize(normal_sum), distance);
    if (!modeling_finite_vec3(offset))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (face_index = 0U; face_index < face_count; ++face_index)
    {
        const henka_authoring_face* source = henka_authoring_mesh_get_face(mesh, faces[face_index].face_id);
        size_t corner;
        for (corner = 0U; corner < source->corner_count; ++corner)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, source->edges[corner]);
            size_t incident;
            bool selected_neighbor = false;
            bool unselected_neighbor = false;
            if (edge == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            for (incident = 0U; incident < edge->face_count; ++incident)
            {
                const henka_authoring_face_id incident_face = edge->faces[incident];
                if (incident_face == source->id) continue;
                if (modeling_face_region_contains(sorted_face_ids, face_count, incident_face))
                {
                    selected_neighbor = true;
                }
                else
                {
                    unselected_neighbor = true;
                }
            }
            if (unselected_neighbor) touches_unselected_surface = true;
            if (selected_neighbor || modeling_face_region_has_boundary_edge(
                    boundaries, boundary_count, edge->id))
            {
                continue;
            }
            boundaries[boundary_count].face_index = face_index;
            boundaries[boundary_count].corner = corner;
            boundaries[boundary_count].edge_id = edge->id;
            boundaries[boundary_count].first_vertex = source->vertices[corner];
            boundaries[boundary_count].second_vertex = source->vertices[(corner + 1U) % source->corner_count];
            boundaries[boundary_count].first_uv = source->uvs[corner];
            boundaries[boundary_count].second_uv = source->uvs[(corner + 1U) % source->corner_count];
            boundaries[boundary_count].material_region = source->material_region;
            boundaries[boundary_count].hard = edge->hard;
            boundaries[boundary_count].seam = edge->seam;
            ++boundary_count;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices - before.vertices < vertex_count ||
        desc.max_faces - before.faces < boundary_count + (touches_unselected_surface ? 0U : face_count))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    for (face_index = 0U; face_index < vertex_count; ++face_index)
    {
        const henka_authoring_vertex* source = henka_authoring_mesh_get_vertex(
            candidate, vertices[face_index].original_id);
        if (source == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        result = henka_authoring_mesh_add_vertex(
            candidate, henka_vec3_add(source->position, offset), source->uv,
            source->material_region, &vertices[face_index].duplicate_id);
        if (result != HENKA_SUCCESS) goto cleanup;
    }
    if (touches_unselected_surface)
    {
        for (face_index = 0U; face_index < face_count; ++face_index)
        {
            size_t corner;
            faces[face_index].cap_id = faces[face_index].face_id;
            updates[face_index].face_id = faces[face_index].face_id;
            updates[face_index].vertices = faces[face_index].duplicate_vertices;
            updates[face_index].uvs = faces[face_index].uvs;
            updates[face_index].corner_count = faces[face_index].corner_count;
            updates[face_index].material_region = faces[face_index].material_region;
            updates[face_index].smooth = faces[face_index].smooth;
            for (corner = 0U; corner < faces[face_index].corner_count; ++corner)
            {
                const size_t vertex_index = modeling_face_region_vertex_index(
                    vertices, vertex_count, faces[face_index].vertices[corner]);
                if (vertex_index == SIZE_MAX)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                faces[face_index].duplicate_vertices[corner] = vertices[vertex_index].duplicate_id;
            }
        }
        result = henka_authoring_mesh_apply_face_loop_updates_internal(
            candidate, updates, face_count);
        if (result != HENKA_SUCCESS) goto cleanup;
        primary_face_id = faces[0].face_id;
    }
    else
    {
        for (face_index = 0U; face_index < face_count; ++face_index)
        {
            size_t corner;
            henka_authoring_face_id cap_face_id = HENKA_AUTHORING_INVALID_ID;
            for (corner = 0U; corner < faces[face_index].corner_count; ++corner)
            {
                const size_t vertex_index = modeling_face_region_vertex_index(
                    vertices, vertex_count, faces[face_index].vertices[corner]);
                if (vertex_index == SIZE_MAX)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                faces[face_index].duplicate_vertices[corner] = vertices[vertex_index].duplicate_id;
            }
            result = henka_authoring_mesh_add_face(
                candidate, faces[face_index].duplicate_vertices, faces[face_index].corner_count,
                faces[face_index].material_region, faces[face_index].smooth, &cap_face_id);
            if (result != HENKA_SUCCESS) goto cleanup;
            for (corner = 0U; corner < faces[face_index].corner_count; ++corner)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, cap_face_id, corner, faces[face_index].uvs[corner]);
                if (result != HENKA_SUCCESS) goto cleanup;
            }
            faces[face_index].cap_id = cap_face_id;
            if (primary_face_id == HENKA_AUTHORING_INVALID_ID) primary_face_id = cap_face_id;
        }
    }
    for (face_index = 0U; face_index < boundary_count; ++face_index)
    {
        const modeling_face_region_boundary* boundary = &boundaries[face_index];
        const size_t first_index = modeling_face_region_vertex_index(
            vertices, vertex_count, boundary->first_vertex);
        const size_t second_index = modeling_face_region_vertex_index(
            vertices, vertex_count, boundary->second_vertex);
        if (first_index==SIZE_MAX || second_index==SIZE_MAX)
        {
            result=HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        const henka_authoring_vertex_id side_vertices[4] = {
            boundary->first_vertex, boundary->second_vertex,
            vertices[second_index].duplicate_id, vertices[first_index].duplicate_id};
        henka_vec2 side_uvs[4];
        henka_authoring_face_id side_face_id = HENKA_AUTHORING_INVALID_ID;
        result=henka_authoring_mesh_wall_uvs_internal(candidate,side_vertices,boundary->first_uv,boundary->second_uv,side_uvs);
        if (result!=HENKA_SUCCESS) goto cleanup;
        result = henka_authoring_mesh_add_face(
            candidate, side_vertices, 4U, boundary->material_region, false, &side_face_id);
        if (result != HENKA_SUCCESS) goto cleanup;
        for (size_t corner = 0U; corner < 4U; ++corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, side_face_id, corner, side_uvs[corner]);
            if (result != HENKA_SUCCESS) goto cleanup;
        }
        {
            const henka_authoring_vertex_id edge_vertices[4][2] = {
                {side_vertices[0], side_vertices[1]},
                {side_vertices[1], side_vertices[2]},
                {side_vertices[2], side_vertices[3]},
                {side_vertices[3], side_vertices[0]}};
            size_t edge_index;
            for (edge_index = 0U; edge_index < 4U; ++edge_index)
            {
                const henka_authoring_edge_id edge_id = modeling_find_edge_between_vertices(
                    candidate, edge_vertices[edge_index][0], edge_vertices[edge_index][1]);
                if (edge_id == HENKA_AUTHORING_INVALID_ID ||
                    henka_authoring_mesh_set_edge_hard(candidate, edge_id, boundary->hard) != HENKA_SUCCESS ||
                    henka_authoring_mesh_set_edge_seam(candidate, edge_id, boundary->seam) != HENKA_SUCCESS)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
            }
        }
        if (primary_face_id == HENKA_AUTHORING_INVALID_ID) primary_face_id = side_face_id;
    }
    if (!henka_authoring_mesh_validate(candidate) || !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = modeling_commit(mesh, candidate);
    candidate = NULL;
    if (result == HENKA_SUCCESS)
    {
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL) out_report->primary_face_id = primary_face_id;
        if (out_cap_ids != NULL)
        {
            for (face_index = 0U; face_index < face_count; ++face_index)
                out_cap_ids[faces[face_index].selection_index] = faces[face_index].cap_id;
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(updates);
    henka_free(boundaries);
    henka_free(face_uvs);
    henka_free(face_duplicate_ids);
    henka_free(face_vertex_ids);
    henka_free(vertices);
    henka_free(faces);
    henka_free(sorted_face_ids);
    return result;
}

henka_result henka_authoring_mesh_extrude_face_region(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    return modeling_extrude_face_region(mesh, face_ids, face_count,
        distance, NULL, 0U, out_report);
}

henka_result henka_authoring_mesh_extrude_face_region_with_caps(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    float distance,
    henka_authoring_face_id* out_cap_ids,
    size_t cap_capacity,
    henka_authoring_modeling_report* out_report)
{
    if (out_cap_ids == NULL)
    {
        modeling_report_reset(out_report);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return modeling_extrude_face_region(mesh, face_ids, face_count,
        distance, out_cap_ids, cap_capacity, out_report);
}

typedef struct modeling_vertex_fan_face
{
    henka_authoring_face_id face_id;
    size_t selected_corner;
    size_t corner_count;
} modeling_vertex_fan_face;

static int modeling_vertex_fan_face_compare(const void* left_pointer, const void* right_pointer)
{
    const modeling_vertex_fan_face* left = (const modeling_vertex_fan_face*)left_pointer;
    const modeling_vertex_fan_face* right = (const modeling_vertex_fan_face*)right_pointer;
    return left->face_id < right->face_id ? -1 : left->face_id > right->face_id ? 1 : 0;
}

static size_t modeling_vertex_fan_face_index(
    const modeling_vertex_fan_face* faces,
    size_t face_count,
    henka_authoring_face_id face_id)
{
    size_t first = 0U;
    size_t last = face_count;
    while (first < last)
    {
        const size_t middle = first + (last - first) / 2U;
        if (faces[middle].face_id < face_id)
        {
            first = middle + 1U;
        }
        else if (faces[middle].face_id > face_id)
        {
            last = middle;
        }
        else
        {
            return middle;
        }
    }
    return SIZE_MAX;
}

henka_result henka_authoring_mesh_extrude_vertex(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id vertex_id,
    float distance,
    henka_authoring_vertex_id* out_new_vertex_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    modeling_vertex_fan_face* fan_faces = NULL;
    henka_authoring_vertex_id* fan_vertices = NULL;
    henka_authoring_vertex_id* side_vertices = NULL;
    henka_authoring_vertex_id* cap = NULL;
    henka_vec2* fan_uvs = NULL;
    bool* fan_edge_hard = NULL;
    bool* visited = NULL;
    size_t* pending = NULL;
    henka_authoring_mesh_desc desc = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_vertex* source_vertex;
    henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id cap_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id side_face_id = HENKA_AUTHORING_INVALID_ID;
    size_t boundary_face_indices[2] = {0U, 0U};
    size_t boundary_face_positions[2] = {0U, 0U};
    henka_vec3 fan_normal = {0.0f, 0.0f, 0.0f};
    henka_vec3 offset = {0.0f, 0.0f, 0.0f};
    size_t incident_face_count = 0U;
    size_t boundary_count = 0U;
    size_t side_vertex_count = 0U;
    size_t side_capacity = 0U;
    size_t cap_bytes = 0U;
    size_t required_faces = 0U;
    size_t required_edges = 0U;
    size_t edge_count;
    size_t face_slot;
    size_t index;
    size_t corner;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_new_vertex_id != NULL)
    {
        *out_new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    }
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_vertex_id == NULL || !modeling_finite_scalar(distance))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_authoring_mesh_validate(mesh) || !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    source_vertex = henka_authoring_mesh_get_vertex(mesh, vertex_id);
    if (source_vertex == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    edge_count = henka_authoring_mesh_get_vertex_edge_count(mesh, vertex_id);
    if (edge_count < 2U || edge_count > desc.max_faces + 1U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        henka_authoring_edge_id edge_id;
        const henka_authoring_edge* edge;
        if (henka_authoring_mesh_get_vertex_edge_at(
                mesh, vertex_id, index, &edge_id) != HENKA_SUCCESS ||
            (edge = henka_authoring_mesh_get_edge(mesh, edge_id)) == NULL ||
            edge->face_count == 0U || edge->face_count > 2U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (edge->face_count == 1U) ++boundary_count;
    }
    if (boundary_count != 2U && boundary_count != 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    fan_faces = henka_calloc(desc.max_faces, sizeof(*fan_faces));
    if (fan_faces == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face;
        size_t face_corner;
        if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) != HENKA_SUCCESS ||
            (face = henka_authoring_mesh_get_face(mesh, face_id)) == NULL ||
            !modeling_face_contains_vertex(face, vertex_id, &face_corner))
        {
            continue;
        }
        if (incident_face_count >= desc.max_faces || face->corner_count < 3U ||
            face->corner_count > desc.max_face_corners)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        fan_faces[incident_face_count].face_id = face_id;
        fan_faces[incident_face_count].selected_corner = face_corner;
        fan_faces[incident_face_count].corner_count = face->corner_count;
        ++incident_face_count;
    }
    if (incident_face_count == 0U ||
        (boundary_count == 2U && edge_count != incident_face_count + 1U) ||
        (boundary_count == 0U && edge_count != incident_face_count))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    qsort(fan_faces, incident_face_count, sizeof(*fan_faces), modeling_vertex_fan_face_compare);
    visited = henka_calloc(incident_face_count, sizeof(*visited));
    {
        size_t pending_bytes;
        if (!henka_checked_size_multiply(incident_face_count, sizeof(*pending), &pending_bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        pending = henka_malloc(pending_bytes);
    }
    if (visited == NULL || pending == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    pending[0] = 0U;
    visited[0] = true;
    {
        size_t pending_count = 1U;
        size_t pending_index = 0U;
        size_t visited_count = 1U;
        while (pending_index < pending_count)
        {
            const size_t fan_index = pending[pending_index++];
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                mesh, fan_faces[fan_index].face_id);
            size_t selected_corner;
            size_t radial_corners[2];
            size_t radial_index;
            if (face == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            selected_corner = fan_faces[fan_index].selected_corner;
            radial_corners[0] =
                (selected_corner + face->corner_count - 1U) % face->corner_count;
            radial_corners[1] = selected_corner;
            for (radial_index = 0U; radial_index < 2U; ++radial_index)
            {
                const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                    mesh, face->edges[radial_corners[radial_index]]);
                henka_authoring_face_id other_face_id;
                size_t other_index;
                if (edge == NULL || edge->face_count == 1U) continue;
                if (edge->face_count != 2U ||
                    (edge->faces[0] != face->id && edge->faces[1] != face->id))
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                other_face_id = edge->faces[0] == face->id ? edge->faces[1] : edge->faces[0];
                other_index = modeling_vertex_fan_face_index(
                    fan_faces, incident_face_count, other_face_id);
                if (other_index == SIZE_MAX)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                if (!visited[other_index])
                {
                    if (pending_count >= incident_face_count)
                    {
                        result = HENKA_ERROR_INVALID_ARGUMENT;
                        goto cleanup;
                    }
                    visited[other_index] = true;
                    pending[pending_count++] = other_index;
                    ++visited_count;
                }
            }
        }
        if (visited_count != incident_face_count)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    {
        size_t value_count;
        size_t bytes;
        if (!henka_checked_size_multiply(
                incident_face_count, desc.max_face_corners, &value_count) ||
            !henka_checked_size_multiply(value_count, sizeof(*fan_vertices), &bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        fan_vertices = henka_calloc(value_count, sizeof(*fan_vertices));
        fan_uvs = henka_calloc(value_count, sizeof(*fan_uvs));
        fan_edge_hard = henka_calloc(value_count, sizeof(*fan_edge_hard));
        if (!henka_checked_size_multiply(incident_face_count, 2U, &side_capacity))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        side_vertices = henka_calloc(side_capacity, sizeof(*side_vertices));
        if (fan_vertices == NULL || fan_uvs == NULL || fan_edge_hard == NULL ||
            side_vertices == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto cleanup;
        }
    }
    if (!henka_checked_size_multiply(
            desc.max_face_corners, sizeof(*cap), &cap_bytes))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    cap = (henka_authoring_vertex_id*)henka_malloc(cap_bytes);
    if (cap == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    boundary_count = 0U;
    for (index = 0U; index < incident_face_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, fan_faces[index].face_id);
        const size_t selected_corner = fan_faces[index].selected_corner;
        const size_t previous_corner =
            (selected_corner + face->corner_count - 1U) % face->corner_count;
        const henka_authoring_edge* previous_edge = henka_authoring_mesh_get_edge(
            mesh, face->edges[previous_corner]);
        const henka_authoring_edge* next_edge = henka_authoring_mesh_get_edge(
            mesh, face->edges[selected_corner]);
        henka_vec3 normal;
        if (face == NULL || previous_edge == NULL || next_edge == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        normal = modeling_face_normal(mesh, face);
        if (!modeling_finite_vec3(normal) || henka_vec3_length(normal) <= 1.0e-7f ||
            (index > 0U && henka_vec3_dot(fan_normal, normal) < 0.999f))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        fan_normal = index == 0U ? normal : henka_vec3_add(fan_normal, normal);
        if (previous_edge->face_count == 1U)
        {
            if (boundary_count >= 2U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            boundary_face_indices[boundary_count] = index;
            boundary_face_positions[boundary_count++] = previous_corner;
        }
        if (next_edge->face_count == 1U)
        {
            if (boundary_count >= 2U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            boundary_face_indices[boundary_count] = index;
            boundary_face_positions[boundary_count++] = selected_corner;
        }
        fan_faces[index].corner_count = face->corner_count;
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const size_t value_index = index * desc.max_face_corners + corner;
            fan_vertices[value_index] = face->vertices[corner];
            fan_uvs[value_index] = face->uvs[corner];
            fan_edge_hard[value_index] = henka_authoring_mesh_get_edge(
                mesh, face->edges[corner])->hard;
        }
        if (boundary_count == 0U)
        {
            const size_t radial_corners[2] = {
                previous_corner, (selected_corner + 1U) % face->corner_count};
            size_t radial_index;
            for (radial_index = 0U; radial_index < 2U; ++radial_index)
            {
                const henka_authoring_vertex_id neighbor =
                    face->vertices[radial_corners[radial_index]];
                bool already_present = false;
                size_t side_index;
                for (side_index = 0U; side_index < side_vertex_count; ++side_index)
                {
                    if (side_vertices[side_index] == neighbor)
                    {
                        already_present = true;
                        break;
                    }
                }
                if (!already_present)
                {
                    if (side_vertex_count >= side_capacity)
                    {
                        result = HENKA_ERROR_LIMIT;
                        goto cleanup;
                    }
                    side_vertices[side_vertex_count++] = neighbor;
                }
            }
        }
    }
    if ((boundary_count != 2U && boundary_count != 0U) ||
        (boundary_count == 0U && side_vertex_count < 3U) ||
        henka_vec3_length(fan_normal) <= 1.0e-7f)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    fan_normal = henka_vec3_normalize(fan_normal);
    offset = henka_vec3_scale(fan_normal, distance);
    before = henka_authoring_mesh_get_counts(mesh);
    if (!henka_checked_size_add(
            boundary_count == 0U ? 0U : 2U,
            0U,
            &required_faces) ||
        !henka_checked_size_multiply(
            boundary_count == 0U ? 0U : 1U,
            boundary_count == 0U ? 2U : 2U,
            &required_edges) ||
        !modeling_finite_vec3(offset) || before.vertices >= desc.max_vertices ||
        desc.max_faces < required_faces || before.faces > desc.max_faces - required_faces ||
        desc.max_edges < required_edges || before.edges > desc.max_edges - required_edges)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < incident_face_count; ++index)
    {
        result = henka_authoring_mesh_remove_face(candidate, fan_faces[index].face_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_vertex(
            candidate,
            henka_vec3_add(source_vertex->position, offset),
            source_vertex->uv,
            source_vertex->material_region,
            &new_vertex_id);
    }
    for (index = 0U; result == HENKA_SUCCESS && index < incident_face_count; ++index)
    {
        const size_t base = index * desc.max_face_corners;
        const modeling_vertex_fan_face* fan_face = &fan_faces[index];
        const henka_authoring_face* source_face = henka_authoring_mesh_get_face(
            mesh, fan_face->face_id);
        for (corner = 0U; corner < fan_face->corner_count; ++corner)
        {
            cap[corner] = fan_vertices[base + corner];
        }
        cap[fan_face->selected_corner] = new_vertex_id;
        result = henka_authoring_mesh_add_face(
            candidate, cap, fan_face->corner_count, source_face->material_region,
            source_face->smooth, &side_face_id);
        if (index == 0U) cap_face_id = side_face_id;
        if (result == HENKA_SUCCESS)
        {
            for (corner = 0U; corner < fan_face->corner_count; ++corner)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, side_face_id, corner, fan_uvs[base + corner]);
                if (result != HENKA_SUCCESS) break;
            }
        }
    }
    for (index = 0U; result == HENKA_SUCCESS &&
         index < (boundary_count == 0U ? 0U : 2U); ++index)
    {
        const size_t fan_index = boundary_face_indices[index];
        const size_t base = fan_index * desc.max_face_corners;
        const modeling_vertex_fan_face* fan_face = &fan_faces[fan_index];
        const size_t selected_corner = fan_face->selected_corner;
        const size_t edge_corner = boundary_face_positions[index];
        const size_t next_corner = (selected_corner + 1U) % fan_face->corner_count;
        henka_authoring_vertex_id side[3];
        henka_vec2 side_uvs[3];
        if (edge_corner == selected_corner)
        {
            side[0] = fan_vertices[base + selected_corner];
            side[1] = fan_vertices[base + next_corner];
            side_uvs[0] = fan_uvs[base + selected_corner];
            side_uvs[1] = fan_uvs[base + next_corner];
        }
        else
        {
            side[0] = fan_vertices[base + edge_corner];
            side[1] = fan_vertices[base + selected_corner];
            side_uvs[0] = fan_uvs[base + edge_corner];
            side_uvs[1] = fan_uvs[base + selected_corner];
        }
        side[2] = new_vertex_id;
        side_uvs[2] = fan_uvs[base + selected_corner];
        result = henka_authoring_mesh_add_face(
            candidate, side, 3U, henka_authoring_mesh_get_face(
                mesh, fan_face->face_id)->material_region, false, &side_face_id);
        for (corner = 0U; result == HENKA_SUCCESS && corner < 3U; ++corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, side_face_id, corner, side_uvs[corner]);
        }
    }
    for (index = 0U; result == HENKA_SUCCESS && index < incident_face_count; ++index)
    {
        const size_t base = index * desc.max_face_corners;
        const modeling_vertex_fan_face* fan_face = &fan_faces[index];
        for (corner = 0U; corner < fan_face->corner_count; ++corner)
        {
            const size_t next_corner = (corner + 1U) % fan_face->corner_count;
            const henka_authoring_vertex_id original_first = fan_vertices[base + corner];
            const henka_authoring_vertex_id original_second = fan_vertices[base + next_corner];
            const henka_authoring_vertex_id cap_first = corner == fan_face->selected_corner
                ? new_vertex_id : original_first;
            const henka_authoring_vertex_id cap_second = next_corner == fan_face->selected_corner
                ? new_vertex_id : original_second;
            henka_authoring_edge_id edge_id = modeling_find_edge_between_vertices(
                candidate, original_first, original_second);
            henka_authoring_edge_id cap_edge_id = modeling_find_edge_between_vertices(
                candidate, cap_first, cap_second);
            if (cap_edge_id == HENKA_AUTHORING_INVALID_ID ||
                (edge_id != HENKA_AUTHORING_INVALID_ID &&
                    henka_authoring_mesh_set_edge_hard(candidate, edge_id, fan_edge_hard[base + corner]) != HENKA_SUCCESS) ||
                henka_authoring_mesh_set_edge_hard(candidate, cap_edge_id, fan_edge_hard[base + corner]) != HENKA_SUCCESS)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            *out_new_vertex_id = new_vertex_id;
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = new_vertex_id;
                out_report->primary_face_id = cap_face_id;
            }
        }
    }
cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(pending);
    henka_free(visited);
    henka_free(fan_edge_hard);
    henka_free(fan_uvs);
    henka_free(fan_vertices);
    henka_free(cap);
    henka_free(side_vertices);
    henka_free(fan_faces);
    return result;
}

henka_result henka_authoring_mesh_extrude_boundary_vertices(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report last_report = {0};
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || vertex_ids == NULL || vertex_count == 0U ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f ||
        !henka_authoring_mesh_validate(mesh) || !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (vertex_count > desc.max_vertices || vertex_count > SIZE_MAX / 2U ||
        before.vertices > desc.max_vertices || before.faces > desc.max_faces ||
        before.edges > desc.max_edges ||
        desc.max_vertices - before.vertices < vertex_count ||
        desc.max_faces - before.faces < vertex_count * 2U ||
        desc.max_edges - before.edges < vertex_count * 2U)
    {
        return HENKA_ERROR_LIMIT;
    }

    for (index = 0U; index < vertex_count; ++index)
    {
        const henka_authoring_vertex_id vertex_id = vertex_ids[index];
        const size_t edge_count = henka_authoring_mesh_get_vertex_edge_count(mesh, vertex_id);
        size_t boundary_edge_count = 0U;
        size_t other;
        size_t edge_index;
        if (henka_authoring_mesh_get_vertex(mesh, vertex_id) == NULL || edge_count == 0U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (edge_index = 0U; edge_index < edge_count; ++edge_index)
        {
            henka_authoring_edge_id edge_id;
            const henka_authoring_edge* edge;
            if (henka_authoring_mesh_get_vertex_edge_at(
                    mesh, vertex_id, edge_index, &edge_id) != HENKA_SUCCESS ||
                (edge = henka_authoring_mesh_get_edge(mesh, edge_id)) == NULL)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            if (edge->face_count == 1U)
            {
                ++boundary_edge_count;
            }
        }
        if (boundary_edge_count != 2U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (other = 0U; other < index; ++other)
        {
            const henka_authoring_vertex_id other_id = vertex_ids[other];
            for (edge_index = 0U; edge_index < edge_count; ++edge_index)
            {
                henka_authoring_edge_id edge_id;
                const henka_authoring_edge* edge;
                if (henka_authoring_mesh_get_vertex_edge_at(
                        mesh, vertex_id, edge_index, &edge_id) != HENKA_SUCCESS ||
                    (edge = henka_authoring_mesh_get_edge(mesh, edge_id)) == NULL)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                if (edge->vertices[0] == other_id || edge->vertices[1] == other_id)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
            if (other_id == vertex_id)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
        for (other = 0U; other < index; ++other)
        {
            size_t face_slot;
            for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
            {
                henka_authoring_face_id face_id;
                const henka_authoring_face* face;
                if (henka_authoring_mesh_get_face_id_at(mesh, face_slot, &face_id) != HENKA_SUCCESS)
                {
                    continue;
                }
                face = henka_authoring_mesh_get_face(mesh, face_id);
                if (face == NULL)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                if (modeling_face_contains_vertex(face, vertex_id, NULL) &&
                    modeling_face_contains_vertex(face, vertex_ids[other], NULL))
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
        }
    }

    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < vertex_count; ++index)
    {
        henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
        result = henka_authoring_mesh_extrude_vertex(
            candidate, vertex_ids[index], distance, &new_vertex_id, &last_report);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = last_report.primary_vertex_id;
                out_report->primary_face_id = last_report.primary_face_id;
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_extrude_interior_vertices(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_vertex_id* sorted = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report last_report = {0};
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || vertex_ids == NULL || vertex_count == 0U ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f ||
        !henka_authoring_mesh_validate(mesh) || !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (vertex_count > desc.max_vertices ||
        before.vertices > desc.max_vertices ||
        desc.max_vertices - before.vertices < vertex_count)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!modeling_sorted_unique_vertex_ids(mesh, vertex_ids, vertex_count, &sorted))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        const henka_authoring_vertex_id vertex_id = sorted[index];
        const size_t edge_count = henka_authoring_mesh_get_vertex_edge_count(mesh, vertex_id);
        size_t edge_index;
        if (edge_count < 3U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (edge_index = 0U; edge_index < edge_count; ++edge_index)
        {
            henka_authoring_edge_id edge_id;
            const henka_authoring_edge* edge;
            if (henka_authoring_mesh_get_vertex_edge_at(
                    mesh, vertex_id, edge_index, &edge_id) != HENKA_SUCCESS ||
                (edge = henka_authoring_mesh_get_edge(mesh, edge_id)) == NULL ||
                edge->face_count != 2U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
        }
    }

    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < vertex_count; ++index)
    {
        henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
        result = henka_authoring_mesh_extrude_vertex(
            candidate, sorted[index], distance, &new_vertex_id, &last_report);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = last_report.primary_vertex_id;
                out_report->primary_face_id = last_report.primary_face_id;
            }
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(sorted);
    return result;
}

henka_result henka_authoring_mesh_extrude_loose_vertex(
    henka_authoring_mesh* mesh,
    henka_authoring_vertex_id vertex_id,
    henka_vec3 direction,
    float distance,
    henka_authoring_vertex_id* out_new_vertex_id,
    henka_authoring_edge_id* out_new_edge_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_vertex* source_vertex;
    henka_authoring_vertex_id new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 offset;
    float direction_length;
    henka_result result;

    if (out_new_vertex_id != NULL)
    {
        *out_new_vertex_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_new_edge_id != NULL)
    {
        *out_new_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_vertex_id == NULL || out_new_edge_id == NULL ||
        !modeling_finite_vec3(direction) || !modeling_finite_scalar(distance) ||
        fabsf(distance) <= 1.0e-7f || !henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_vertex = henka_authoring_mesh_get_vertex(mesh, vertex_id);
    if (source_vertex == NULL ||
        henka_authoring_mesh_get_vertex_edge_count(mesh, vertex_id) != 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    direction_length = henka_vec3_length(direction);
    if (!isfinite(direction_length) || direction_length <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    offset = henka_vec3_scale(
        henka_vec3_scale(direction, 1.0f / direction_length), distance);
    if (!modeling_finite_vec3(offset))
    {
        return HENKA_ERROR_LIMIT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices == 0U || desc.max_edges == 0U ||
        before.vertices >= desc.max_vertices || before.edges >= desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_vertex(
            candidate,
            henka_vec3_add(source_vertex->position, offset),
            source_vertex->uv,
            source_vertex->material_region,
            &new_vertex_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_edge(
            candidate, vertex_id, new_vertex_id, false, &new_edge_id);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            *out_new_vertex_id = new_vertex_id;
            *out_new_edge_id = new_edge_id;
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = new_vertex_id;
                out_report->primary_edge_id = new_edge_id;
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_extrude_loose_vertices(
    henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* vertex_ids,
    size_t vertex_count,
    henka_vec3 direction,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_vertex_id last_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id last_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 offset;
    float direction_length;
    size_t index;
    size_t other;
    henka_result result;

    modeling_report_reset(out_report);
    if (mesh == NULL || vertex_ids == NULL || vertex_count == 0U ||
        !modeling_finite_vec3(direction) || !modeling_finite_scalar(distance) ||
        fabsf(distance) <= 1.0e-7f || !henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    direction_length = henka_vec3_length(direction);
    if (!isfinite(direction_length) || direction_length <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    offset = henka_vec3_scale(
        henka_vec3_scale(direction, 1.0f / direction_length), distance);
    if (!modeling_finite_vec3(offset))
    {
        return HENKA_ERROR_LIMIT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (vertex_count > desc.max_vertices ||
        before.vertices > desc.max_vertices || before.edges > desc.max_edges ||
        vertex_count > desc.max_vertices - before.vertices ||
        vertex_count > desc.max_edges - before.edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < vertex_count; ++index)
    {
        if (henka_authoring_mesh_get_vertex(mesh, vertex_ids[index]) == NULL ||
            henka_authoring_mesh_get_vertex_edge_count(mesh, vertex_ids[index]) != 0U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (other = 0U; other < index; ++other)
        {
            if (vertex_ids[other] == vertex_ids[index])
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < vertex_count; ++index)
    {
        result = henka_authoring_mesh_extrude_loose_vertex(
            candidate, vertex_ids[index], direction, distance,
            &last_vertex_id, &last_edge_id, NULL);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = last_vertex_id;
                out_report->primary_edge_id = last_edge_id;
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

static henka_result modeling_extrude_loose_edge_in_place(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    henka_vec3 offset,
    henka_authoring_edge_id* out_new_edge_id,
    henka_authoring_face_id* out_new_face_id)
{
    const henka_authoring_edge* source_edge;
    const henka_authoring_vertex* source_first;
    const henka_authoring_vertex* source_second;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    henka_authoring_vertex_id source_vertices[2];
    henka_vec3 source_positions[2];
    henka_vec2 source_uvs[2];
    uint32_t material_region;
    bool source_hard;
    henka_authoring_vertex_id new_vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id face_vertices[4];
    henka_vec2 face_uvs[4];
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    size_t corner;

    if (out_new_edge_id != NULL)
    {
        *out_new_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_new_face_id != NULL)
    {
        *out_new_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_new_edge_id == NULL || out_new_face_id == NULL ||
        !modeling_finite_vec3(offset) || henka_vec3_length(offset) <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    source_edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (source_edge == NULL || source_edge->face_count != 0U ||
        source_edge->vertices[0] == source_edge->vertices[1])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_first = henka_authoring_mesh_get_vertex(mesh, source_edge->vertices[0]);
    source_second = henka_authoring_mesh_get_vertex(mesh, source_edge->vertices[1]);
    if (source_first == NULL || source_second == NULL ||
        source_first->material_region != source_second->material_region)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    source_vertices[0] = source_edge->vertices[0];
    source_vertices[1] = source_edge->vertices[1];
    source_positions[0] = source_first->position;
    source_positions[1] = source_second->position;
    source_uvs[0] = source_first->uv;
    source_uvs[1] = source_second->uv;
    material_region = source_first->material_region;
    source_hard = source_edge->hard;

    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices < 2U || desc.max_edges < 3U || desc.max_faces == 0U ||
        before.vertices > desc.max_vertices - 2U ||
        before.edges > desc.max_edges - 3U ||
        before.faces >= desc.max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }

    result = henka_authoring_mesh_add_vertex(
        mesh, henka_vec3_add(source_positions[0], offset),
        source_uvs[0], material_region, &new_vertices[0]);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_vertex(
            mesh, henka_vec3_add(source_positions[1], offset),
            source_uvs[1], material_region, &new_vertices[1]);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_edge(
            mesh, new_vertices[0], new_vertices[1], source_hard, &new_edge_id);
    }
    if (result == HENKA_SUCCESS)
    {
        face_vertices[0] = source_vertices[0];
        face_vertices[1] = source_vertices[1];
        face_vertices[2] = new_vertices[1];
        face_vertices[3] = new_vertices[0];
        result=henka_authoring_mesh_wall_uvs_internal(mesh,face_vertices,source_uvs[0],source_uvs[1],face_uvs);
    }
    if(result==HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_face(
            mesh, face_vertices, 4U, material_region, false, &new_face_id);
    }
    for (corner = 0U; result == HENKA_SUCCESS && corner < 4U; ++corner)
    {
        result = henka_authoring_mesh_set_face_corner_uv(
            mesh, new_face_id, corner, face_uvs[corner]);
    }
    if (result == HENKA_SUCCESS)
    {
        *out_new_edge_id = new_edge_id;
        *out_new_face_id = new_face_id;
    }
    return result;
}

henka_result henka_authoring_mesh_extrude_loose_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    henka_vec3 direction,
    float distance,
    henka_authoring_edge_id* out_new_edge_id,
    henka_authoring_face_id* out_new_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 offset;
    float direction_length;
    henka_result result;

    if (out_new_edge_id != NULL)
    {
        *out_new_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_new_face_id != NULL)
    {
        *out_new_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_edge_id == NULL || out_new_face_id == NULL ||
        !modeling_finite_vec3(direction) || !modeling_finite_scalar(distance) ||
        fabsf(distance) <= 1.0e-7f || !henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    direction_length = henka_vec3_length(direction);
    if (!isfinite(direction_length) || direction_length <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    offset = henka_vec3_scale(
        henka_vec3_scale(direction, 1.0f / direction_length), distance);
    if (!modeling_finite_vec3(offset))
    {
        return HENKA_ERROR_LIMIT;
    }

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = modeling_extrude_loose_edge_in_place(
            candidate, edge_id, offset, &new_edge_id, &new_face_id);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            *out_new_edge_id = new_edge_id;
            *out_new_face_id = new_face_id;
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_edge_id = new_edge_id;
                out_report->primary_face_id = new_face_id;
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_extrude_loose_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_vec3 direction,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_edge_id* sorted_edges = NULL;
    henka_authoring_vertex_id* endpoints = NULL;
    henka_authoring_edge_id last_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id last_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 offset;
    float direction_length;
    size_t edge_bytes = 0U;
    size_t endpoint_count = 0U;
    size_t endpoint_bytes = 0U;
    size_t required_vertices = 0U;
    size_t required_edges = 0U;
    size_t required_faces = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        !modeling_finite_vec3(direction) || !modeling_finite_scalar(distance) ||
        fabsf(distance) <= 1.0e-7f || !henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    direction_length = henka_vec3_length(direction);
    if (!isfinite(direction_length) || direction_length <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    offset = henka_vec3_scale(
        henka_vec3_scale(direction, 1.0f / direction_length), distance);
    if (!modeling_finite_vec3(offset))
    {
        return HENKA_ERROR_LIMIT;
    }

    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (edge_count > desc.max_edges ||
        !henka_checked_size_multiply(edge_count, 2U, &endpoint_count) ||
        !henka_checked_size_multiply(edge_count, 2U, &required_vertices) ||
        !henka_checked_size_multiply(edge_count, 3U, &required_edges) ||
        !henka_checked_size_multiply(edge_count, 1U, &required_faces) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*sorted_edges), &edge_bytes) ||
        !henka_checked_size_multiply(
            endpoint_count, sizeof(*endpoints), &endpoint_bytes) ||
        before.vertices > desc.max_vertices || before.edges > desc.max_edges ||
        before.faces > desc.max_faces ||
        required_vertices > desc.max_vertices - before.vertices ||
        required_edges > desc.max_edges - before.edges ||
        required_faces > desc.max_faces - before.faces)
    {
        return HENKA_ERROR_LIMIT;
    }

    sorted_edges = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    endpoints = (henka_authoring_vertex_id*)henka_malloc(endpoint_bytes);
    if (sorted_edges == NULL || endpoints == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    memcpy(sorted_edges, edge_ids, edge_bytes);
    qsort(sorted_edges, edge_count, sizeof(*sorted_edges),
        modeling_vertex_id_compare);

    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        const henka_authoring_vertex* first_vertex;
        const henka_authoring_vertex* second_vertex;
        if (edge == NULL || edge->face_count != 0U ||
            edge->vertices[0] == edge->vertices[1] ||
            (index > 0U && sorted_edges[index - 1U] == sorted_edges[index]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        first_vertex = henka_authoring_mesh_get_vertex(mesh, edge->vertices[0]);
        second_vertex = henka_authoring_mesh_get_vertex(mesh, edge->vertices[1]);
        if (first_vertex == NULL || second_vertex == NULL ||
            first_vertex->material_region != second_vertex->material_region)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        endpoints[index * 2U] = edge->vertices[0];
        endpoints[index * 2U + 1U] = edge->vertices[1];
    }
    qsort(endpoints, endpoint_count, sizeof(*endpoints),
        modeling_vertex_id_compare);
    for (index = 1U; index < endpoint_count; ++index)
    {
        if (endpoints[index - 1U] == endpoints[index])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < edge_count; ++index)
    {
        result = modeling_extrude_loose_edge_in_place(
            candidate, edge_ids[index], offset, &last_edge_id, &last_face_id);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_edge_id = last_edge_id;
                out_report->primary_face_id = last_face_id;
            }
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(endpoints);
    henka_free(sorted_edges);
    return result;
}

henka_result henka_authoring_mesh_split_loose_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    henka_authoring_vertex_id* out_split_vertex_id,
    henka_authoring_edge_id* out_first_edge_id,
    henka_authoring_edge_id* out_second_edge_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_edge* source_edge;
    const henka_authoring_vertex* first_vertex;
    const henka_authoring_vertex* second_vertex;
    henka_authoring_vertex_id split_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id first_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id second_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 midpoint;
    henka_vec2 midpoint_uv;
    henka_result result;

    if (out_split_vertex_id != NULL)
    {
        *out_split_vertex_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_first_edge_id != NULL)
    {
        *out_first_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_second_edge_id != NULL)
    {
        *out_second_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    modeling_report_reset(out_report);
    if (mesh == NULL || out_split_vertex_id == NULL || out_first_edge_id == NULL ||
        out_second_edge_id == NULL || !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (source_edge == NULL || source_edge->face_count != 0U ||
        source_edge->vertices[0] == source_edge->vertices[1])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    first_vertex = henka_authoring_mesh_get_vertex(mesh, source_edge->vertices[0]);
    second_vertex = henka_authoring_mesh_get_vertex(mesh, source_edge->vertices[1]);
    if (first_vertex == NULL || second_vertex == NULL ||
        first_vertex->material_region != second_vertex->material_region)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    midpoint = (henka_vec3){
        first_vertex->position.x * 0.5f + second_vertex->position.x * 0.5f,
        first_vertex->position.y * 0.5f + second_vertex->position.y * 0.5f,
        first_vertex->position.z * 0.5f + second_vertex->position.z * 0.5f};
    midpoint_uv = (henka_vec2){
        first_vertex->uv.x * 0.5f + second_vertex->uv.x * 0.5f,
        first_vertex->uv.y * 0.5f + second_vertex->uv.y * 0.5f};
    if (!modeling_finite_vec3(midpoint) || !isfinite(midpoint_uv.x) ||
        !isfinite(midpoint_uv.y))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices >= desc.max_vertices || before.edges >= desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_remove_edge(candidate, edge_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_vertex(
            candidate, midpoint, midpoint_uv, first_vertex->material_region,
            &split_vertex_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_edge(
            candidate, source_edge->vertices[0], split_vertex_id, source_edge->hard,
            &first_edge_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_add_edge(
            candidate, split_vertex_id, source_edge->vertices[1], source_edge->hard,
            &second_edge_id);
    }
    if (result == HENKA_SUCCESS && source_edge->seam)
    {
        result = henka_authoring_mesh_set_edge_seam(candidate, first_edge_id, true);
    }
    if (result == HENKA_SUCCESS && source_edge->seam)
    {
        result = henka_authoring_mesh_set_edge_seam(candidate, second_edge_id, true);
    }
    if (result == HENKA_SUCCESS && !henka_authoring_mesh_validate(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            *out_split_vertex_id = split_vertex_id;
            *out_first_edge_id = first_edge_id;
            *out_second_edge_id = second_edge_id;
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = split_vertex_id;
                out_report->primary_edge_id = first_edge_id;
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

typedef struct modeling_loose_edge_split_record
{
    henka_authoring_edge_id edge_id;
    henka_authoring_vertex_id vertices[2];
    henka_vec3 midpoint;
    henka_vec2 midpoint_uv;
    uint32_t material_region;
    bool hard;
    bool seam;
} modeling_loose_edge_split_record;

henka_result henka_authoring_mesh_split_loose_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_vertex_id* out_split_vertex_ids,
    henka_authoring_edge_id* out_first_edge_ids,
    henka_authoring_edge_id* out_second_edge_ids,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    modeling_loose_edge_split_record* split_records = NULL;
    henka_authoring_vertex_id* selected_vertices = NULL;
    size_t selected_vertex_count;
    size_t selected_vertex_bytes;
    size_t split_record_bytes;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        out_split_vertex_ids == NULL || out_first_edge_ids == NULL ||
        out_second_edge_ids == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    for (size_t index = 0U; index < edge_count; ++index)
    {
        out_split_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_first_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_second_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(edge_count, 2U, &selected_vertex_count) ||
        !henka_checked_size_multiply(
            selected_vertex_count, sizeof(*selected_vertices), &selected_vertex_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*split_records), &split_record_bytes))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    selected_vertices = henka_malloc(selected_vertex_bytes);
    split_records = henka_malloc(split_record_bytes);
    if (selected_vertices == NULL || split_records == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    result = HENKA_SUCCESS;
    for (size_t index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        const henka_authoring_vertex* first_vertex;
        const henka_authoring_vertex* second_vertex;
        modeling_loose_edge_split_record* record = &split_records[index];
        if (edge == NULL || edge->face_count != 0U ||
            edge->vertices[0] == edge->vertices[1])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        first_vertex = henka_authoring_mesh_get_vertex(mesh, edge->vertices[0]);
        second_vertex = henka_authoring_mesh_get_vertex(mesh, edge->vertices[1]);
        if (first_vertex == NULL || second_vertex == NULL ||
            first_vertex->material_region != second_vertex->material_region)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        record->edge_id = edge->id;
        record->vertices[0] = edge->vertices[0];
        record->vertices[1] = edge->vertices[1];
        record->midpoint = (henka_vec3){
            first_vertex->position.x * 0.5f + second_vertex->position.x * 0.5f,
            first_vertex->position.y * 0.5f + second_vertex->position.y * 0.5f,
            first_vertex->position.z * 0.5f + second_vertex->position.z * 0.5f};
        record->midpoint_uv = (henka_vec2){
            first_vertex->uv.x * 0.5f + second_vertex->uv.x * 0.5f,
            first_vertex->uv.y * 0.5f + second_vertex->uv.y * 0.5f};
        record->material_region = first_vertex->material_region;
        record->hard = edge->hard;
        record->seam = edge->seam;
        if (!modeling_finite_vec3(record->midpoint) ||
            !isfinite(record->midpoint_uv.x) || !isfinite(record->midpoint_uv.y))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        selected_vertices[index * 2U] = record->vertices[0];
        selected_vertices[index * 2U + 1U] = record->vertices[1];
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    qsort(selected_vertices, selected_vertex_count, sizeof(*selected_vertices),
        modeling_vertex_id_compare);
    for (size_t index = 1U; index < selected_vertex_count; ++index)
    {
        if (selected_vertices[index - 1U] == selected_vertices[index])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices > desc.max_vertices || before.edges > desc.max_edges ||
        desc.max_vertices - before.vertices < edge_count ||
        desc.max_edges - before.edges < edge_count)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (size_t index = 0U; result == HENKA_SUCCESS && index < edge_count; ++index)
    {
        result = henka_authoring_mesh_remove_edge(candidate, split_records[index].edge_id);
    }
    for (size_t index = 0U; result == HENKA_SUCCESS && index < edge_count; ++index)
    {
        const modeling_loose_edge_split_record* record = &split_records[index];
        result = henka_authoring_mesh_add_vertex(
            candidate, record->midpoint, record->midpoint_uv, record->material_region,
            &out_split_vertex_ids[index]);
        if (result == HENKA_SUCCESS)
        {
            result = henka_authoring_mesh_add_edge(
                candidate, record->vertices[0], out_split_vertex_ids[index], record->hard,
                &out_first_edge_ids[index]);
        }
        if (result == HENKA_SUCCESS)
        {
            result = henka_authoring_mesh_add_edge(
                candidate, out_split_vertex_ids[index], record->vertices[1], record->hard,
                &out_second_edge_ids[index]);
        }
        if (result == HENKA_SUCCESS && record->seam)
        {
            result = henka_authoring_mesh_set_edge_seam(
                candidate, out_first_edge_ids[index], true);
        }
        if (result == HENKA_SUCCESS && record->seam)
        {
            result = henka_authoring_mesh_set_edge_seam(
                candidate, out_second_edge_ids[index], true);
        }
    }
    if (result == HENKA_SUCCESS && !henka_authoring_mesh_validate(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = out_split_vertex_ids[0U];
                out_report->primary_edge_id = out_first_edge_ids[0U];
            }
        }
    }
cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(split_records);
    henka_free(selected_vertices);
    if (result != HENKA_SUCCESS)
    {
        for (size_t index = 0U; index < edge_count; ++index)
        {
            out_split_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
            out_first_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
            out_second_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    return result;
}

henka_result henka_authoring_mesh_split_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    float factor,
    henka_authoring_vertex_id* out_split_vertex_id,
    henka_authoring_edge_id* out_first_edge_id,
    henka_authoring_edge_id* out_second_edge_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_loop_update updates[2] = {{0}};
    henka_authoring_vertex_id* update_vertices[2] = {NULL, NULL};
    henka_vec2* update_uvs[2] = {NULL, NULL};
    const henka_authoring_edge* source_edge;
    const henka_authoring_vertex* first_vertex;
    const henka_authoring_vertex* second_vertex;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_vertex_id split_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id first_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id second_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 split_position;
    henka_vec2 split_uv = {0.0f, 0.0f};
    size_t update_count = 0U;
    size_t uv_samples = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_split_vertex_id != NULL) *out_split_vertex_id = HENKA_AUTHORING_INVALID_ID;
    if (out_first_edge_id != NULL) *out_first_edge_id = HENKA_AUTHORING_INVALID_ID;
    if (out_second_edge_id != NULL) *out_second_edge_id = HENKA_AUTHORING_INVALID_ID;
    modeling_report_reset(out_report);
    if (mesh == NULL || out_split_vertex_id == NULL || out_first_edge_id == NULL ||
        out_second_edge_id == NULL || !isfinite(factor) || factor <= 0.0f ||
        factor >= 1.0f || !henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (source_edge == NULL || (source_edge->face_count != 1U && source_edge->face_count != 2U) ||
        source_edge->vertices[0] == source_edge->vertices[1])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    first_vertex = henka_authoring_mesh_get_vertex(mesh, source_edge->vertices[0]);
    second_vertex = henka_authoring_mesh_get_vertex(mesh, source_edge->vertices[1]);
    if (first_vertex == NULL || second_vertex == NULL ||
        first_vertex->material_region != second_vertex->material_region)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    split_position = henka_vec3_add(
        first_vertex->position,
        henka_vec3_scale(
            henka_vec3_subtract(second_vertex->position, first_vertex->position), factor));
    if (!modeling_finite_vec3(split_position)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (index = 0U; index < source_edge->face_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, source_edge->faces[index]);
        size_t edge_corner = SIZE_MAX;
        size_t update_capacity;
        size_t update_vertex_bytes;
        size_t update_uv_bytes;
        size_t corner;
        size_t write = 0U;
        if (face == NULL || !modeling_face_contains_edge(face, edge_id, &edge_corner))
        {
            continue;
        }
        if (face->corner_count > desc.max_face_corners)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (face->corner_count >= desc.max_face_corners)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        if (!henka_checked_size_add(face->corner_count, 1U, &update_capacity) ||
            !henka_checked_size_multiply(
                update_capacity, sizeof(*update_vertices[index]), &update_vertex_bytes) ||
            !henka_checked_size_multiply(
                update_capacity, sizeof(*update_uvs[index]), &update_uv_bytes))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        update_vertices[index] = henka_malloc(update_vertex_bytes);
        update_uvs[index] = henka_malloc(update_uv_bytes);
        if (update_vertices[index] == NULL || update_uvs[index] == NULL)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
            goto cleanup;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            update_vertices[index][write] = face->vertices[corner];
            update_uvs[index][write] = face->uvs[corner];
            ++write;
            if (corner == edge_corner)
            {
                const size_t next_corner = (corner + 1U) % face->corner_count;
                const henka_vec2 first_uv = face->uvs[corner];
                const henka_vec2 second_uv = face->uvs[next_corner];
                const henka_vec2 interpolated = {
                    first_uv.x + (second_uv.x - first_uv.x) * factor,
                    first_uv.y + (second_uv.y - first_uv.y) * factor};
                if (write >= update_capacity ||
                    !isfinite(interpolated.x) || !isfinite(interpolated.y))
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                update_vertices[index][write] = HENKA_AUTHORING_INVALID_ID;
                update_uvs[index][write] = interpolated;
                split_uv.x += interpolated.x;
                split_uv.y += interpolated.y;
                ++uv_samples;
                ++write;
            }
        }
        updates[index].face_id = face->id;
        updates[index].vertices = update_vertices[index];
        updates[index].uvs = update_uvs[index];
        updates[index].corner_count = write;
        updates[index].material_region = face->material_region;
        updates[index].smooth = face->smooth;
        ++update_count;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (update_count != source_edge->face_count || uv_samples != source_edge->face_count ||
        desc.max_vertices <= before.vertices || desc.max_edges <= before.edges)
    {
        result = desc.max_vertices <= before.vertices || desc.max_edges <= before.edges
            ? HENKA_ERROR_LIMIT : HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    split_uv.x /= (float)uv_samples;
    split_uv.y /= (float)uv_samples;
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    result = henka_authoring_mesh_add_vertex(
        candidate, split_position, split_uv, first_vertex->material_region, &split_vertex_id);
    for (index = 0U; result == HENKA_SUCCESS && index < update_count; ++index)
    {
        size_t corner;
        for (corner = 0U; corner < updates[index].corner_count; ++corner)
        {
            if (update_vertices[index][corner] == HENKA_AUTHORING_INVALID_ID)
            {
                update_vertices[index][corner] = split_vertex_id;
            }
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_apply_face_loop_updates_internal(
            candidate, updates, update_count);
    }
    if (result == HENKA_SUCCESS)
    {
        first_edge_id = modeling_find_edge_between_vertices(
            candidate, source_edge->vertices[0], split_vertex_id);
        second_edge_id = modeling_find_edge_between_vertices(
            candidate, split_vertex_id, source_edge->vertices[1]);
        if (first_edge_id == HENKA_AUTHORING_INVALID_ID ||
            second_edge_id == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_set_edge_hard(candidate, first_edge_id, source_edge->hard) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_hard(candidate, second_edge_id, source_edge->hard) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(candidate, first_edge_id, source_edge->seam) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(candidate, second_edge_id, source_edge->seam) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) || !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            *out_split_vertex_id = split_vertex_id;
            *out_first_edge_id = first_edge_id;
            *out_second_edge_id = second_edge_id;
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = split_vertex_id;
                out_report->primary_edge_id = first_edge_id;
            }
        }
    }
cleanup:
    henka_authoring_mesh_destroy(candidate);
    for (index = 0U; index < 2U; ++index)
    {
        henka_free(update_vertices[index]);
        henka_free(update_uvs[index]);
    }
    return result;
}

henka_result henka_authoring_mesh_split_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float factor,
    henka_authoring_vertex_id* out_split_vertex_ids,
    henka_authoring_edge_id* out_first_edge_ids,
    henka_authoring_edge_id* out_second_edge_ids,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        out_split_vertex_ids == NULL || out_first_edge_ids == NULL ||
        out_second_edge_ids == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!isfinite(factor) || factor <= 0.0f ||
        factor >= 1.0f || !henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (edge_count > desc.max_edges || before.vertices > desc.max_vertices ||
        before.edges > desc.max_edges || desc.max_vertices - before.vertices < edge_count ||
        desc.max_edges - before.edges < edge_count)
    {
        return HENKA_ERROR_LIMIT;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        out_split_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_first_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_second_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* source_edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        const henka_authoring_vertex* first_vertex;
        const henka_authoring_vertex* second_vertex;
        size_t prior;

        if (source_edge == NULL || (source_edge->face_count != 1U && source_edge->face_count != 2U) ||
            source_edge->vertices[0] == source_edge->vertices[1])
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        first_vertex = henka_authoring_mesh_get_vertex(mesh, source_edge->vertices[0]);
        second_vertex = henka_authoring_mesh_get_vertex(mesh, source_edge->vertices[1]);
        if (first_vertex == NULL || second_vertex == NULL ||
            first_vertex->material_region != second_vertex->material_region)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (prior = 0U; prior < index; ++prior)
        {
            const henka_authoring_edge* prior_edge =
                henka_authoring_mesh_get_edge(mesh, edge_ids[prior]);
            size_t face_index;
            if (prior_edge == NULL || prior_edge->id == source_edge->id ||
                prior_edge->vertices[0] == source_edge->vertices[0] ||
                prior_edge->vertices[0] == source_edge->vertices[1] ||
                prior_edge->vertices[1] == source_edge->vertices[0] ||
                prior_edge->vertices[1] == source_edge->vertices[1])
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (face_index = 0U; face_index < prior_edge->face_count; ++face_index)
            {
                size_t source_face_index;
                for (source_face_index = 0U; source_face_index < source_edge->face_count;
                     ++source_face_index)
                {
                    if (prior_edge->faces[face_index] == source_edge->faces[source_face_index])
                    {
                        return HENKA_ERROR_INVALID_ARGUMENT;
                    }
                }
            }
        }
    }

    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < edge_count; ++index)
    {
        henka_authoring_modeling_report split_report = {0};
        result = henka_authoring_mesh_split_edge(
            candidate, edge_ids[index], factor, &out_split_vertex_ids[index],
            &out_first_edge_ids[index], &out_second_edge_ids[index], &split_report);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = out_split_vertex_ids[0];
                out_report->primary_edge_id = out_first_edge_ids[0];
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

typedef struct modeling_boundary_component_endpoint
{
    henka_authoring_vertex_id vertex_id;
    size_t edge_index;
} modeling_boundary_component_endpoint;

static int modeling_boundary_component_endpoint_compare(
    const void* first_value,
    const void* second_value);
static size_t modeling_boundary_component_find(size_t* parents, size_t index);
static void modeling_boundary_component_union(
    size_t* parents,
    size_t* ranks,
    size_t first,
    size_t second);

typedef struct modeling_boundary_split_lookup
{
    henka_authoring_edge_id edge_id;
    size_t input_index;
} modeling_boundary_split_lookup;

typedef struct modeling_boundary_split_record
{
    henka_authoring_vertex_id vertices[2];
    henka_vec3 split_position;
    henka_vec2 split_uv;
    uint32_t material_region;
    bool hard;
    bool seam;
    size_t corner;
} modeling_boundary_split_record;

static int modeling_boundary_split_lookup_compare(
    const void* first_value,
    const void* second_value)
{
    const modeling_boundary_split_lookup* first =
        (const modeling_boundary_split_lookup*)first_value;
    const modeling_boundary_split_lookup* second =
        (const modeling_boundary_split_lookup*)second_value;
    if (first->edge_id < second->edge_id) return -1;
    if (first->edge_id > second->edge_id) return 1;
    if (first->input_index < second->input_index) return -1;
    if (first->input_index > second->input_index) return 1;
    return 0;
}

static bool modeling_boundary_split_lookup_find(
    const modeling_boundary_split_lookup* lookup,
    size_t count,
    henka_authoring_edge_id edge_id,
    size_t* out_input_index)
{
    size_t low = 0U;
    size_t high = count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2U;
        if (lookup[middle].edge_id < edge_id)
        {
            low = middle + 1U;
        }
        else
        {
            high = middle;
        }
    }
    if (low >= count || lookup[low].edge_id != edge_id)
    {
        return false;
    }
    if (out_input_index != NULL)
    {
        *out_input_index = lookup[low].input_index;
    }
    return true;
}

static henka_result modeling_split_boundary_edge_chain_in_place(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float factor,
    henka_authoring_vertex_id* out_split_vertex_ids,
    henka_authoring_edge_id* out_first_edge_ids,
    henka_authoring_edge_id* out_second_edge_ids)
{
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    const henka_authoring_edge* first_edge;
    const henka_authoring_face* source_face;
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    modeling_boundary_split_lookup* lookup = NULL;
    modeling_boundary_split_record* records = NULL;
    henka_authoring_vertex_id* source_vertices = NULL;
    henka_authoring_edge_id* source_edges = NULL;
    henka_vec2* source_uvs = NULL;
    size_t* selected_input_by_corner = NULL;
    henka_authoring_vertex_id* updated_vertices = NULL;
    henka_vec2* updated_uvs = NULL;
    henka_authoring_face_loop_update update = {0};
    uint32_t source_material_region = 0U;
    bool source_smooth = false;
    size_t corner_count;
    size_t updated_corner_count = 0U;
    size_t vertex_bytes = 0U;
    size_t edge_bytes = 0U;
    size_t uv_bytes = 0U;
    size_t lookup_bytes = 0U;
    size_t record_bytes = 0U;
    size_t selected_map_bytes = 0U;
    size_t updated_vertex_bytes = 0U;
    size_t updated_uv_bytes = 0U;
    size_t found_count = 0U;
    size_t run_count = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        out_split_vertex_ids == NULL || out_first_edge_ids == NULL ||
        out_second_edge_ids == NULL || !isfinite(factor) ||
        factor <= 0.0f || factor >= 1.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    first_edge = henka_authoring_mesh_get_edge(mesh, edge_ids[0]);
    if (first_edge == NULL || first_edge->face_count != 1U ||
        first_edge->vertices[0] == first_edge->vertices[1])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_face_id = first_edge->faces[0];
    source_face = henka_authoring_mesh_get_face(mesh, source_face_id);
    if (source_face == NULL || source_face->corner_count < 3U ||
        source_face->corner_count > desc.max_face_corners)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    corner_count = source_face->corner_count;
    if (edge_count > corner_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_add(corner_count, edge_count, &updated_corner_count) ||
        updated_corner_count > desc.max_face_corners ||
        !henka_checked_size_multiply(
            corner_count, sizeof(*source_vertices), &vertex_bytes) ||
        !henka_checked_size_multiply(
            corner_count, sizeof(*source_edges), &edge_bytes) ||
        !henka_checked_size_multiply(
            corner_count, sizeof(*source_uvs), &uv_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*lookup), &lookup_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*records), &record_bytes) ||
        !henka_checked_size_multiply(
            corner_count, sizeof(*selected_input_by_corner), &selected_map_bytes) ||
        !henka_checked_size_multiply(
            updated_corner_count, sizeof(*updated_vertices), &updated_vertex_bytes) ||
        !henka_checked_size_multiply(
            updated_corner_count, sizeof(*updated_uvs), &updated_uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }

    lookup = (modeling_boundary_split_lookup*)henka_malloc(lookup_bytes);
    records = (modeling_boundary_split_record*)henka_malloc(record_bytes);
    source_vertices = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    source_edges = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    source_uvs = (henka_vec2*)henka_malloc(uv_bytes);
    selected_input_by_corner = (size_t*)henka_malloc(selected_map_bytes);
    updated_vertices = (henka_authoring_vertex_id*)henka_malloc(updated_vertex_bytes);
    updated_uvs = (henka_vec2*)henka_malloc(updated_uv_bytes);
    if (lookup == NULL || records == NULL || source_vertices == NULL ||
        source_edges == NULL || source_uvs == NULL ||
        selected_input_by_corner == NULL || updated_vertices == NULL ||
        updated_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    source_material_region = source_face->material_region;
    source_smooth = source_face->smooth;
    memcpy(source_vertices, source_face->vertices, vertex_bytes);
    memcpy(source_edges, source_face->edges, edge_bytes);
    memcpy(source_uvs, source_face->uvs, uv_bytes);
    for (index = 0U; index < corner_count; ++index)
    {
        selected_input_by_corner[index] = SIZE_MAX;
    }

    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        const henka_authoring_vertex* first_vertex;
        const henka_authoring_vertex* second_vertex;
        modeling_boundary_split_record* record = &records[index];
        if (edge == NULL || edge->face_count != 1U ||
            edge->faces[0] != source_face_id ||
            edge->vertices[0] == edge->vertices[1])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        first_vertex = henka_authoring_mesh_get_vertex(mesh, edge->vertices[0]);
        second_vertex = henka_authoring_mesh_get_vertex(mesh, edge->vertices[1]);
        if (first_vertex == NULL || second_vertex == NULL ||
            first_vertex->material_region != second_vertex->material_region)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        lookup[index].edge_id = edge->id;
        lookup[index].input_index = index;
        record->vertices[0] = edge->vertices[0];
        record->vertices[1] = edge->vertices[1];
        record->split_position = henka_vec3_add(
            first_vertex->position,
            henka_vec3_scale(
                henka_vec3_subtract(
                    second_vertex->position, first_vertex->position),
                factor));
        record->split_uv = (henka_vec2){0.0f, 0.0f};
        record->material_region = first_vertex->material_region;
        record->hard = edge->hard;
        record->seam = edge->seam;
        record->corner = SIZE_MAX;
        if (!modeling_finite_vec3(record->split_position))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    qsort(lookup, edge_count, sizeof(*lookup),
        modeling_boundary_split_lookup_compare);
    for (index = 1U; index < edge_count; ++index)
    {
        if (lookup[index - 1U].edge_id == lookup[index].edge_id)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    for (index = 0U; index < corner_count; ++index)
    {
        size_t input_index = SIZE_MAX;
        if (modeling_boundary_split_lookup_find(
                lookup, edge_count, source_edges[index], &input_index))
        {
            const size_t next = (index + 1U) % corner_count;
            modeling_boundary_split_record* record = &records[input_index];
            record->corner = index;
            record->split_uv = (henka_vec2){
                source_uvs[index].x +
                    (source_uvs[next].x - source_uvs[index].x) * factor,
                source_uvs[index].y +
                    (source_uvs[next].y - source_uvs[index].y) * factor};
            if (!isfinite(record->split_uv.x) || !isfinite(record->split_uv.y))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            selected_input_by_corner[index] = input_index;
            ++found_count;
        }
    }
    if (found_count != edge_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    if (edge_count != corner_count)
    {
        for (index = 0U; index < corner_count; ++index)
        {
            const size_t previous = (index + corner_count - 1U) % corner_count;
            if (selected_input_by_corner[index] != SIZE_MAX &&
                selected_input_by_corner[previous] == SIZE_MAX)
            {
                ++run_count;
            }
        }
        if (run_count != 1U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices > desc.max_vertices || before.edges > desc.max_edges ||
        desc.max_vertices - before.vertices < edge_count ||
        desc.max_edges - before.edges < edge_count)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }

    for (index = 0U; index < edge_count; ++index)
    {
        result = henka_authoring_mesh_add_vertex(
            mesh, records[index].split_position, records[index].split_uv,
            records[index].material_region, &out_split_vertex_ids[index]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }

    {
        size_t write = 0U;
        for (index = 0U; index < corner_count; ++index)
        {
            const size_t selected_input = selected_input_by_corner[index];
            if (write >= updated_corner_count)
            {
                result = HENKA_ERROR_LIMIT;
                goto cleanup;
            }
            updated_vertices[write] = source_vertices[index];
            updated_uvs[write] = source_uvs[index];
            ++write;
            if (selected_input != SIZE_MAX)
            {
                if (write >= updated_corner_count)
                {
                    result = HENKA_ERROR_LIMIT;
                    goto cleanup;
                }
                updated_vertices[write] = out_split_vertex_ids[selected_input];
                updated_uvs[write] = records[selected_input].split_uv;
                ++write;
            }
        }
        if (write != updated_corner_count)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    update.face_id = source_face_id;
    update.vertices = updated_vertices;
    update.uvs = updated_uvs;
    update.corner_count = updated_corner_count;
    update.material_region = source_material_region;
    update.smooth = source_smooth;
    result = henka_authoring_mesh_apply_face_loop_updates_internal(mesh, &update, 1U);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    for (index = 0U; index < edge_count; ++index)
    {
        const modeling_boundary_split_record* record = &records[index];
        const henka_authoring_edge_id first_edge_id =
            modeling_find_edge_between_vertices(
                mesh, record->vertices[0], out_split_vertex_ids[index]);
        const henka_authoring_edge_id second_edge_id =
            modeling_find_edge_between_vertices(
                mesh, out_split_vertex_ids[index], record->vertices[1]);
        if (first_edge_id == HENKA_AUTHORING_INVALID_ID ||
            second_edge_id == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_set_edge_hard(
                mesh, first_edge_id, record->hard) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_hard(
                mesh, second_edge_id, record->hard) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(
                mesh, first_edge_id, record->seam) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(
                mesh, second_edge_id, record->seam) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        out_first_edge_ids[index] = first_edge_id;
        out_second_edge_ids[index] = second_edge_id;
    }
    result = HENKA_SUCCESS;

cleanup:
    henka_free(updated_uvs);
    henka_free(updated_vertices);
    henka_free(selected_input_by_corner);
    henka_free(source_uvs);
    henka_free(source_edges);
    henka_free(source_vertices);
    henka_free(records);
    henka_free(lookup);
    return result;
}

henka_result henka_authoring_mesh_split_boundary_edge_chain(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float factor,
    henka_authoring_vertex_id* out_split_vertex_ids,
    henka_authoring_edge_id* out_first_edge_ids,
    henka_authoring_edge_id* out_second_edge_ids,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        out_split_vertex_ids == NULL || out_first_edge_ids == NULL ||
        out_second_edge_ids == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        out_split_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_first_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_second_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
    }
    if (!isfinite(factor) || factor <= 0.0f || factor >= 1.0f ||
        !henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = modeling_split_boundary_edge_chain_in_place(
            candidate, edge_ids, edge_count, factor,
            out_split_vertex_ids, out_first_edge_ids, out_second_edge_ids);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = out_split_vertex_ids[0U];
                out_report->primary_edge_id = out_first_edge_ids[0U];
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    if (result != HENKA_SUCCESS)
    {
        for (index = 0U; index < edge_count; ++index)
        {
            out_split_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
            out_first_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
            out_second_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    return result;
}

henka_result henka_authoring_mesh_split_boundary_edge_chains(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float factor,
    henka_authoring_vertex_id* out_split_vertex_ids,
    henka_authoring_edge_id* out_first_edge_ids,
    henka_authoring_edge_id* out_second_edge_ids,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    modeling_boundary_component_endpoint* endpoints = NULL;
    henka_authoring_edge_id* sorted_edge_ids = NULL;
    henka_authoring_edge_id* local_edge_ids = NULL;
    size_t* local_indices = NULL;
    henka_authoring_vertex_id* local_split_vertex_ids = NULL;
    henka_authoring_edge_id* local_first_edge_ids = NULL;
    henka_authoring_edge_id* local_second_edge_ids = NULL;
    henka_authoring_face_id* component_face_ids = NULL;
    size_t* parents = NULL;
    size_t* ranks = NULL;
    size_t* root_to_component = NULL;
    size_t* component_of = NULL;
    size_t* component_sizes = NULL;
    size_t* component_offsets = NULL;
    size_t* component_cursors = NULL;
    size_t endpoint_count = 0U;
    size_t offset_count = 0U;
    size_t endpoint_bytes = 0U;
    size_t edge_bytes = 0U;
    size_t vertex_bytes = 0U;
    size_t face_bytes = 0U;
    size_t size_t_bytes = 0U;
    size_t offset_bytes = 0U;
    size_t component_count = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        out_split_vertex_ids == NULL || out_first_edge_ids == NULL ||
        out_second_edge_ids == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        out_split_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_first_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
        out_second_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
    }
    if (!isfinite(factor) || factor <= 0.0f || factor >= 1.0f ||
        !henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (edge_count > desc.max_edges || before.vertices > desc.max_vertices ||
        before.edges > desc.max_edges || desc.max_vertices - before.vertices < edge_count ||
        desc.max_edges - before.edges < edge_count)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_add(edge_count, edge_count, &endpoint_count) ||
        !henka_checked_size_add(edge_count, 1U, &offset_count) ||
        !henka_checked_size_multiply(
            endpoint_count, sizeof(*endpoints), &endpoint_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*sorted_edge_ids), &edge_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*local_split_vertex_ids), &vertex_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*component_face_ids), &face_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*parents), &size_t_bytes) ||
        !henka_checked_size_multiply(
            offset_count, sizeof(*component_offsets), &offset_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }

    endpoints = (modeling_boundary_component_endpoint*)henka_malloc(endpoint_bytes);
    sorted_edge_ids = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    local_edge_ids = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    local_indices = (size_t*)henka_malloc(size_t_bytes);
    local_split_vertex_ids = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    local_first_edge_ids = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    local_second_edge_ids = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    component_face_ids = (henka_authoring_face_id*)henka_malloc(face_bytes);
    parents = (size_t*)henka_malloc(size_t_bytes);
    ranks = (size_t*)henka_calloc(edge_count, sizeof(*ranks));
    root_to_component = (size_t*)henka_malloc(size_t_bytes);
    component_of = (size_t*)henka_malloc(size_t_bytes);
    component_sizes = (size_t*)henka_calloc(edge_count, sizeof(*component_sizes));
    component_offsets = (size_t*)henka_malloc(offset_bytes);
    component_cursors = (size_t*)henka_malloc(size_t_bytes);
    if (endpoints == NULL || sorted_edge_ids == NULL || local_edge_ids == NULL ||
        local_indices == NULL || local_split_vertex_ids == NULL ||
        local_first_edge_ids == NULL || local_second_edge_ids == NULL ||
        component_face_ids == NULL || parents == NULL || ranks == NULL ||
        root_to_component == NULL || component_of == NULL ||
        component_sizes == NULL || component_offsets == NULL ||
        component_cursors == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    memcpy(sorted_edge_ids, edge_ids, edge_bytes);
    qsort(sorted_edge_ids, edge_count, sizeof(*sorted_edge_ids),
        modeling_vertex_id_compare);
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        const henka_authoring_vertex* first_vertex;
        const henka_authoring_vertex* second_vertex;
        if (edge == NULL || edge->face_count != 1U ||
            edge->vertices[0] == edge->vertices[1] ||
            henka_authoring_mesh_get_face(mesh, edge->faces[0]) == NULL ||
            (index > 0U && sorted_edge_ids[index - 1U] == sorted_edge_ids[index]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        first_vertex = henka_authoring_mesh_get_vertex(mesh, edge->vertices[0]);
        second_vertex = henka_authoring_mesh_get_vertex(mesh, edge->vertices[1]);
        if (first_vertex == NULL || second_vertex == NULL ||
            first_vertex->material_region != second_vertex->material_region)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        parents[index] = index;
        root_to_component[index] = SIZE_MAX;
        component_of[index] = SIZE_MAX;
        component_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        endpoints[index * 2U].vertex_id = edge->vertices[0];
        endpoints[index * 2U].edge_index = index;
        endpoints[index * 2U + 1U].vertex_id = edge->vertices[1];
        endpoints[index * 2U + 1U].edge_index = index;
    }

    qsort(endpoints, endpoint_count, sizeof(*endpoints),
        modeling_boundary_component_endpoint_compare);
    {
        size_t run_start = 0U;
        while (run_start < endpoint_count)
        {
            size_t run_end = run_start + 1U;
            while (run_end < endpoint_count &&
                endpoints[run_end].vertex_id == endpoints[run_start].vertex_id)
            {
                modeling_boundary_component_union(
                    parents, ranks,
                    endpoints[run_start].edge_index,
                    endpoints[run_end].edge_index);
                ++run_end;
            }
            run_start = run_end;
        }
    }

    for (index = 0U; index < edge_count; ++index)
    {
        const size_t root = modeling_boundary_component_find(parents, index);
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        size_t component = root_to_component[root];
        if (component == SIZE_MAX)
        {
            component = component_count++;
            root_to_component[root] = component;
        }
        component_of[index] = component;
        component_sizes[component] += 1U;
        if (component_face_ids[component] == HENKA_AUTHORING_INVALID_ID)
        {
            component_face_ids[component] = edge->faces[0];
        }
        else if (component_face_ids[component] != edge->faces[0])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    component_offsets[0] = 0U;
    for (index = 0U; index < component_count; ++index)
    {
        if (!henka_checked_size_add(
                component_offsets[index], component_sizes[index],
                &component_offsets[index + 1U]))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        component_cursors[index] = component_offsets[index];
    }
    if (component_offsets[component_count] != edge_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const size_t component = component_of[index];
        const size_t write_index = component_cursors[component]++;
        if (write_index >= edge_count)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        local_edge_ids[write_index] = edge_ids[index];
        local_indices[write_index] = index;
    }

    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U;
         result == HENKA_SUCCESS && index < component_count;
         ++index)
    {
        const size_t offset = component_offsets[index];
        const size_t count = component_sizes[index];
        size_t local_index;
        result = modeling_split_boundary_edge_chain_in_place(
            candidate,
            local_edge_ids + offset,
            count,
            factor,
            local_split_vertex_ids + offset,
            local_first_edge_ids + offset,
            local_second_edge_ids + offset);
        if (result != HENKA_SUCCESS)
        {
            break;
        }
        for (local_index = 0U; local_index < count; ++local_index)
        {
            const size_t source_index = local_indices[offset + local_index];
            out_split_vertex_ids[source_index] =
                local_split_vertex_ids[offset + local_index];
            out_first_edge_ids[source_index] =
                local_first_edge_ids[offset + local_index];
            out_second_edge_ids[source_index] =
                local_second_edge_ids[offset + local_index];
        }
    }

    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = out_split_vertex_ids[0U];
                out_report->primary_edge_id = out_first_edge_ids[0U];
            }
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(component_cursors);
    henka_free(component_offsets);
    henka_free(component_sizes);
    henka_free(component_of);
    henka_free(root_to_component);
    henka_free(ranks);
    henka_free(parents);
    henka_free(component_face_ids);
    henka_free(local_second_edge_ids);
    henka_free(local_first_edge_ids);
    henka_free(local_split_vertex_ids);
    henka_free(local_indices);
    henka_free(local_edge_ids);
    henka_free(sorted_edge_ids);
    henka_free(endpoints);
    if (result != HENKA_SUCCESS)
    {
        for (index = 0U; index < edge_count; ++index)
        {
            out_split_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
            out_first_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
            out_second_edge_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    return result;
}

static henka_result modeling_extrude_interior_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    float distance,
    henka_authoring_edge_id* out_new_edge_id,
    henka_authoring_face_id* out_new_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    henka_authoring_face_loop_update update = {0};
    henka_authoring_vertex_id updated_vertices[4];
    henka_authoring_vertex_id new_vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_vec2 updated_uvs[4];
    henka_authoring_face_id side_face_ids[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    const henka_authoring_edge* source_edge;
    const henka_authoring_face* source_faces[2] = {NULL, NULL};
    henka_vec3 normal;
    henka_vec3 offset;
    size_t start_corners[2] = {SIZE_MAX, SIZE_MAX};
    size_t end_corners[2] = {SIZE_MAX, SIZE_MAX};
    size_t selected_face_index;
    size_t face_index;
    size_t corner;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_new_edge_id != NULL) *out_new_edge_id = HENKA_AUTHORING_INVALID_ID;
    if (out_new_face_id != NULL) *out_new_face_id = HENKA_AUTHORING_INVALID_ID;
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_edge_id == NULL || out_new_face_id == NULL ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f ||
        !henka_authoring_mesh_validate(mesh) || !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (source_edge == NULL || source_edge->face_count != 2U ||
        source_edge->vertices[0] == source_edge->vertices[1] || source_edge->hard ||
        source_edge->seam)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (face_index = 0U; face_index < 2U; ++face_index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(
            mesh, source_edge->faces[face_index]);
        source_faces[face_index] = face;
        if (face == NULL || face->corner_count != 4U ||
            (face_index > 0U &&
                (face->material_region != source_faces[0]->material_region ||
                 face->smooth != source_faces[0]->smooth)))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            const henka_authoring_vertex_id current = face->vertices[corner];
            const henka_authoring_vertex_id next =
                face->vertices[(corner + 1U) % face->corner_count];
            if ((current == source_edge->vertices[0] && next == source_edge->vertices[1]) ||
                (current == source_edge->vertices[1] && next == source_edge->vertices[0]))
            {
                start_corners[face_index] = corner;
                end_corners[face_index] = (corner + 1U) % face->corner_count;
                break;
            }
        }
        if (start_corners[face_index] == SIZE_MAX || end_corners[face_index] == SIZE_MAX)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    selected_face_index = source_faces[0]->id <= source_faces[1]->id ? 0U : 1U;
    normal = modeling_face_normal(mesh, source_faces[selected_face_index]);
    if (!modeling_finite_vec3(normal) || henka_vec3_length(normal) <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    offset = henka_vec3_scale(normal, distance);
    if (!modeling_finite_vec3(offset)) return HENKA_ERROR_LIMIT;
    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices < before.vertices || desc.max_edges < before.edges ||
        desc.max_faces < before.faces || desc.max_vertices - before.vertices < 2U ||
        desc.max_edges - before.edges < 3U || desc.max_faces - before.faces < 1U)
    {
        return HENKA_ERROR_LIMIT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS) goto cleanup;
    {
        const henka_authoring_face* face = source_faces[selected_face_index];
        const henka_authoring_vertex* source_start = henka_authoring_mesh_get_vertex(
            mesh, source_edge->vertices[0]);
        const henka_authoring_vertex* source_end = henka_authoring_mesh_get_vertex(
            mesh, source_edge->vertices[1]);
        if (source_start == NULL || source_end == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        result = henka_authoring_mesh_add_vertex(
            candidate, henka_vec3_add(source_start->position, offset),
            face->uvs[start_corners[selected_face_index]],
            source_start->material_region, &new_vertices[0]);
        if (result != HENKA_SUCCESS) goto cleanup;
        result = henka_authoring_mesh_add_vertex(
            candidate, henka_vec3_add(source_end->position, offset),
            face->uvs[end_corners[selected_face_index]],
            source_end->material_region, &new_vertices[1]);
        if (result != HENKA_SUCCESS) goto cleanup;
        memcpy(updated_vertices, face->vertices, sizeof(updated_vertices));
        memcpy(updated_uvs, face->uvs, sizeof(updated_uvs));
        {
            const bool start_is_first =
                face->vertices[start_corners[selected_face_index]] == source_edge->vertices[0];
            updated_vertices[start_corners[selected_face_index]] =
                start_is_first ? new_vertices[0] : new_vertices[1];
            updated_vertices[end_corners[selected_face_index]] =
                start_is_first ? new_vertices[1] : new_vertices[0];
        }
        update.face_id = face->id;
        update.vertices = updated_vertices;
        update.uvs = updated_uvs;
        update.corner_count = face->corner_count;
        update.material_region = face->material_region;
        update.smooth = face->smooth;
        result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, &update, 1U);
        if (result != HENKA_SUCCESS) goto cleanup;
        {
            const bool start_is_first =
                face->vertices[start_corners[selected_face_index]] == source_edge->vertices[0];
            const henka_authoring_vertex_id side_vertices[4] = {
                face->vertices[start_corners[selected_face_index]],
                face->vertices[end_corners[selected_face_index]],
                start_is_first ? new_vertices[1] : new_vertices[0],
                start_is_first ? new_vertices[0] : new_vertices[1]};
            henka_vec2 side_uvs[4];
            size_t side_corner;
            result=henka_authoring_mesh_wall_uvs_internal(candidate,side_vertices,
                face->uvs[start_corners[selected_face_index]],face->uvs[end_corners[selected_face_index]],side_uvs);
            if(result!=HENKA_SUCCESS)goto cleanup;
            result = henka_authoring_mesh_add_face(
                candidate, side_vertices, 4U, face->material_region, face->smooth,
                &side_face_ids[selected_face_index]);
            if (result != HENKA_SUCCESS) goto cleanup;
            for (side_corner = 0U; side_corner < 4U; ++side_corner)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, side_face_ids[selected_face_index], side_corner,
                    side_uvs[side_corner]);
                if (result != HENKA_SUCCESS) goto cleanup;
            }
        }
    }
    *out_new_edge_id = modeling_find_edge_between_vertices(
        candidate, new_vertices[0], new_vertices[1]);
    if (*out_new_edge_id == HENKA_AUTHORING_INVALID_ID ||
        !henka_authoring_mesh_validate(candidate) || !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    *out_new_face_id = side_face_ids[selected_face_index];
    after = henka_authoring_mesh_get_counts(candidate);
    result = modeling_commit(mesh, candidate);
    candidate = NULL;
    if (result == HENKA_SUCCESS)
    {
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_edge_id = *out_new_edge_id;
            out_report->primary_face_id = *out_new_face_id;
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_extrude_edge(
    henka_authoring_mesh* mesh,
    henka_authoring_edge_id edge_id,
    float distance,
    henka_authoring_edge_id* out_new_edge_id,
    henka_authoring_face_id* out_new_face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    henka_authoring_face_loop_update update = {0};
    henka_authoring_vertex_id* source_vertices = NULL;
    henka_authoring_vertex_id* updated_vertices = NULL;
    henka_vec2* source_uvs = NULL;
    henka_vec2* updated_uvs = NULL;
    henka_authoring_vertex_id new_vertices[2] = {
        HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
    henka_authoring_face_id source_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
    const henka_authoring_edge* source_edge;
    const henka_authoring_face* source_face;
    henka_vec3 offset;
    henka_vec3 normal;
    size_t source_corner_count;
    size_t vertex_bytes = 0U;
    size_t uv_bytes = 0U;
    size_t start_corner = SIZE_MAX;
    size_t end_corner = SIZE_MAX;
    size_t corner;
    uint32_t source_material_region;
    bool source_smooth;
    bool source_edge_hard;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_new_edge_id != NULL) *out_new_edge_id = HENKA_AUTHORING_INVALID_ID;
    if (out_new_face_id != NULL) *out_new_face_id = HENKA_AUTHORING_INVALID_ID;
    modeling_report_reset(out_report);
    if (mesh == NULL || out_new_edge_id == NULL || out_new_face_id == NULL ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f ||
        !henka_authoring_mesh_validate(mesh) || !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_edge = henka_authoring_mesh_get_edge(mesh, edge_id);
    if (source_edge == NULL || source_edge->vertices[0] == source_edge->vertices[1])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (source_edge->face_count == 2U)
    {
        return modeling_extrude_interior_edge(
            mesh, edge_id, distance, out_new_edge_id, out_new_face_id, out_report);
    }
    if (source_edge->face_count != 1U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_face_id = source_edge->faces[0];
    source_face = henka_authoring_mesh_get_face(mesh, source_face_id);
    if (source_face == NULL || source_face->corner_count < 3U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_corner_count = source_face->corner_count;
    source_material_region = source_face->material_region;
    source_smooth = source_face->smooth;
    source_edge_hard = source_edge->hard;
    for (corner = 0U; corner < source_corner_count; ++corner)
    {
        const henka_authoring_vertex_id current = source_face->vertices[corner];
        const henka_authoring_vertex_id next =
            source_face->vertices[(corner + 1U) % source_corner_count];
        if ((current == source_edge->vertices[0] && next == source_edge->vertices[1]) ||
            (current == source_edge->vertices[1] && next == source_edge->vertices[0]))
        {
            start_corner = corner;
            end_corner = (corner + 1U) % source_corner_count;
            break;
        }
    }
    if (start_corner == SIZE_MAX || end_corner == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    normal = modeling_face_normal(mesh, source_face);
    if (!modeling_finite_vec3(normal) || henka_vec3_length(normal) <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    offset = henka_vec3_scale(normal, distance);
    if (!modeling_finite_vec3(offset))
    {
        return HENKA_ERROR_LIMIT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices < 2U || desc.max_edges < 3U || desc.max_faces == 0U ||
        before.vertices > desc.max_vertices - 2U ||
        before.edges > desc.max_edges - 3U || before.faces >= desc.max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(
            source_corner_count, sizeof(*source_vertices), &vertex_bytes) ||
        !henka_checked_size_multiply(
            source_corner_count, sizeof(*source_uvs), &uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    source_vertices = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    updated_vertices = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    source_uvs = (henka_vec2*)henka_malloc(uv_bytes);
    updated_uvs = (henka_vec2*)henka_malloc(uv_bytes);
    if (source_vertices == NULL || updated_vertices == NULL ||
        source_uvs == NULL || updated_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    memcpy(source_vertices, source_face->vertices, vertex_bytes);
    memcpy(source_uvs, source_face->uvs, uv_bytes);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (corner = 0U; corner < 2U; ++corner)
    {
        const size_t source_corner = corner == 0U ? start_corner : end_corner;
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            mesh, source_vertices[source_corner]);
        henka_vec3 position;
        if (vertex == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        position = henka_vec3_add(vertex->position, offset);
        if (!modeling_finite_vec3(position))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        result = henka_authoring_mesh_add_vertex(
            candidate, position, source_uvs[source_corner], vertex->material_region,
            &new_vertices[corner]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    {
        const henka_authoring_vertex_id side_vertices[4] = {
            source_vertices[start_corner], source_vertices[end_corner],
            new_vertices[1], new_vertices[0]};
        henka_vec2 side_uvs[4];
        size_t side_corner;
        result=henka_authoring_mesh_wall_uvs_internal(candidate,side_vertices,source_uvs[start_corner],
            source_uvs[end_corner],side_uvs);
        if(result!=HENKA_SUCCESS)goto cleanup;
        result = henka_authoring_mesh_add_face(
            candidate, side_vertices, 4U, source_material_region, false, &new_face_id);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (side_corner = 0U; side_corner < 4U; ++side_corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, new_face_id, side_corner, side_uvs[side_corner]);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
    }
    memcpy(updated_vertices, source_vertices,
        source_corner_count * sizeof(*updated_vertices));
    memcpy(updated_uvs, source_uvs, source_corner_count * sizeof(*updated_uvs));
    updated_vertices[start_corner] = new_vertices[0];
    updated_vertices[end_corner] = new_vertices[1];
    updated_uvs[start_corner] = source_uvs[start_corner];
    updated_uvs[end_corner] = source_uvs[end_corner];
    update.face_id = source_face_id;
    update.vertices = updated_vertices;
    update.uvs = updated_uvs;
    update.corner_count = source_corner_count;
    update.material_region = source_material_region;
    update.smooth = source_smooth;
    result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, &update, 1U);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    new_edge_id = modeling_find_edge_between_vertices(
        candidate, new_vertices[0], new_vertices[1]);
    if (new_edge_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_set_edge_hard(candidate, new_edge_id, source_edge_hard) != HENKA_SUCCESS ||
        !henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = modeling_commit(mesh, candidate);
    candidate = NULL;
    if (result == HENKA_SUCCESS)
    {
        *out_new_edge_id = new_edge_id;
        *out_new_face_id = new_face_id;
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_edge_id = new_edge_id;
            out_report->primary_face_id = new_face_id;
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(updated_uvs);
    henka_free(source_uvs);
    henka_free(updated_vertices);
    henka_free(source_vertices);
    return result;
}

static henka_result modeling_extrude_interior_edge_batch(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_edge_id* ordered_edge_ids = NULL;
    size_t* component_members = NULL;
    size_t* component_offsets = NULL;
    size_t* path_order = NULL;
    size_t* degrees = NULL;
    bool* consumed = NULL;
    bool* path_visited = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_modeling_report first_report = {0};
    size_t edge_bytes;
    size_t size_t_bytes;
    size_t component_capacity;
    size_t component_offset_bytes;
    size_t component_count = 0U;
    size_t ordered_count = 0U;
    size_t index;
    size_t other_index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (mesh == NULL || edge_ids == NULL || edge_count < 4U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(
            edge_count, sizeof(*ordered_edge_ids), &edge_bytes) ||
        !henka_checked_size_multiply(edge_count, sizeof(*component_members), &size_t_bytes) ||
        !henka_checked_size_add(edge_count, 1U, &component_capacity) ||
        !henka_checked_size_multiply(
            component_capacity, sizeof(*component_offsets), &component_offset_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    ordered_edge_ids = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    component_members = (size_t*)henka_malloc(size_t_bytes);
    component_offsets = (size_t*)henka_malloc(component_offset_bytes);
    path_order = (size_t*)henka_malloc(size_t_bytes);
    degrees = (size_t*)henka_calloc(edge_count, sizeof(*degrees));
    consumed = (bool*)henka_calloc(edge_count, sizeof(*consumed));
    path_visited = (bool*)henka_calloc(edge_count, sizeof(*path_visited));
    if (ordered_edge_ids == NULL || component_members == NULL ||
        component_offsets == NULL || path_order == NULL || degrees == NULL ||
        consumed == NULL || path_visited == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    memcpy(ordered_edge_ids, edge_ids, edge_bytes);

    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, ordered_edge_ids[index]);
        const henka_authoring_face* faces[2] = {NULL, NULL};
        size_t edge_corners[2][2] = {{SIZE_MAX, SIZE_MAX}, {SIZE_MAX, SIZE_MAX}};
        size_t face_index;
        size_t corner;

        if (edge == NULL || edge->face_count != 2U || edge->hard || edge->seam ||
            edge->vertices[0] == edge->vertices[1])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            const henka_authoring_edge* other = henka_authoring_mesh_get_edge(
                mesh, ordered_edge_ids[other_index]);
            if (other == NULL || other->id == edge->id ||
                edge->vertices[0] == other->vertices[0] ||
                edge->vertices[0] == other->vertices[1] ||
                edge->vertices[1] == other->vertices[0] ||
                edge->vertices[1] == other->vertices[1])
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
        }
        faces[0] = henka_authoring_mesh_get_face(mesh, edge->faces[0]);
        faces[1] = henka_authoring_mesh_get_face(mesh, edge->faces[1]);
        if (faces[0] == NULL || faces[1] == NULL || faces[0]->corner_count != 4U ||
            faces[1]->corner_count != 4U ||
            faces[0]->material_region != faces[1]->material_region ||
            faces[0]->smooth != faces[1]->smooth ||
            modeling_vertex_incident_face_count(mesh, edge->vertices[0]) != 2U ||
            modeling_vertex_incident_face_count(mesh, edge->vertices[1]) != 2U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (face_index = 0U; face_index < 2U; ++face_index)
        {
            for (corner = 0U; corner < 4U; ++corner)
            {
                const henka_authoring_vertex_id current_vertex =
                    faces[face_index]->vertices[corner];
                const henka_authoring_vertex_id next_vertex =
                    faces[face_index]->vertices[(corner + 1U) % 4U];
                if ((current_vertex == edge->vertices[0] &&
                        next_vertex == edge->vertices[1]) ||
                    (current_vertex == edge->vertices[1] &&
                        next_vertex == edge->vertices[0]))
                {
                    edge_corners[face_index][0] = corner;
                    edge_corners[face_index][1] = (corner + 1U) % 4U;
                    break;
                }
            }
        }
        if (edge_corners[0][0] == SIZE_MAX || edge_corners[1][0] == SIZE_MAX ||
            !modeling_uv_near(
                faces[0]->uvs[edge_corners[0][0]],
                faces[1]->uvs[edge_corners[1][1]]) ||
            !modeling_uv_near(
                faces[0]->uvs[edge_corners[0][1]],
                faces[1]->uvs[edge_corners[1][0]]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, ordered_edge_ids[index]);
        for (other_index = 0U; other_index < index; ++other_index)
        {
            const henka_authoring_edge* other = henka_authoring_mesh_get_edge(
                mesh, ordered_edge_ids[other_index]);
            const size_t shared_face_count =
                (size_t)(edge->faces[0] == other->faces[0]) +
                (size_t)(edge->faces[0] == other->faces[1]) +
                (size_t)(edge->faces[1] == other->faces[0]) +
                (size_t)(edge->faces[1] == other->faces[1]);
            if (shared_face_count > 1U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            if (shared_face_count == 1U)
            {
                ++degrees[index];
                ++degrees[other_index];
                if (degrees[index] > 2U || degrees[other_index] > 2U)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
            }
        }
    }
    for (index = 0U; index < edge_count; ++index)
    {
        size_t member_count = 0U;
        size_t member_scan = 0U;

        if (consumed[index])
        {
            continue;
        }
        component_offsets[component_count] = ordered_count;
        component_members[member_count++] = index;
        consumed[index] = true;
        while (member_scan < member_count)
        {
            const size_t current_index = component_members[member_scan++];
            const henka_authoring_edge* current_edge = henka_authoring_mesh_get_edge(
                mesh, ordered_edge_ids[current_index]);
            if (current_edge == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            for (other_index = 0U; other_index < edge_count; ++other_index)
            {
                const henka_authoring_edge* other_edge;
                bool shares_face;
                if (consumed[other_index])
                {
                    continue;
                }
                other_edge = henka_authoring_mesh_get_edge(
                    mesh, ordered_edge_ids[other_index]);
                if (other_edge == NULL)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                shares_face =
                    current_edge->faces[0] == other_edge->faces[0] ||
                    current_edge->faces[0] == other_edge->faces[1] ||
                    current_edge->faces[1] == other_edge->faces[0] ||
                    current_edge->faces[1] == other_edge->faces[1];
                if (shares_face)
                {
                    if (member_count >= edge_count)
                    {
                        result = HENKA_ERROR_LIMIT;
                        goto cleanup;
                    }
                    consumed[other_index] = true;
                    component_members[member_count++] = other_index;
                }
            }
        }
        if (member_count == 1U)
        {
            path_order[ordered_count++] = component_members[0];
        }
        else
        {
            size_t endpoint_count = 0U;
            size_t start = SIZE_MAX;
            size_t current;
            size_t previous = SIZE_MAX;

            for (member_scan = 0U; member_scan < member_count; ++member_scan)
            {
                const size_t member_index = component_members[member_scan];
                if (degrees[member_index] == 1U)
                {
                    ++endpoint_count;
                    if (start == SIZE_MAX || ordered_edge_ids[member_index] <
                            ordered_edge_ids[start])
                    {
                        start = member_index;
                    }
                }
            }
            if (endpoint_count != 2U || start == SIZE_MAX)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            memset(path_visited, 0, edge_count * sizeof(*path_visited));
            current = start;
            for (member_scan = 0U; member_scan < member_count; ++member_scan)
            {
                size_t next = SIZE_MAX;
                const henka_authoring_edge* current_edge = henka_authoring_mesh_get_edge(
                    mesh, ordered_edge_ids[current]);
                path_visited[current] = true;
                path_order[ordered_count++] = current;
                for (other_index = 0U; other_index < member_count; ++other_index)
                {
                    const size_t candidate_index = component_members[other_index];
                    const henka_authoring_edge* other_edge = henka_authoring_mesh_get_edge(
                        mesh, ordered_edge_ids[candidate_index]);
                    const bool shares_face =
                        current_edge->faces[0] == other_edge->faces[0] ||
                        current_edge->faces[0] == other_edge->faces[1] ||
                        current_edge->faces[1] == other_edge->faces[0] ||
                        current_edge->faces[1] == other_edge->faces[1];
                    if (candidate_index == previous || path_visited[candidate_index] ||
                        !shares_face)
                    {
                        continue;
                    }
                    if (next != SIZE_MAX)
                    {
                        result = HENKA_ERROR_INVALID_ARGUMENT;
                        goto cleanup;
                    }
                    next = candidate_index;
                }
                if (member_scan + 1U < member_count)
                {
                    if (next == SIZE_MAX)
                    {
                        result = HENKA_ERROR_INVALID_ARGUMENT;
                        goto cleanup;
                    }
                    previous = current;
                    current = next;
                }
                else if (next != SIZE_MAX)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
            }
        }
        ++component_count;
    }
    component_offsets[component_count] = ordered_count;
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < component_count; ++index)
    {
        const size_t component_start = component_offsets[index];
        const size_t component_end = component_offsets[index + 1U];
        for (other_index = component_start; other_index < component_end; ++other_index)
        {
            henka_authoring_modeling_report step_report = {0};
            henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
            henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
            if (component_end - component_start == 1U)
            {
                result = henka_authoring_mesh_extrude_edge(
                    candidate, ordered_edge_ids[path_order[other_index]], distance,
                    &new_edge_id, &new_face_id, &step_report);
            }
            else
            {
                result = modeling_extrude_interior_edge(
                    candidate, ordered_edge_ids[path_order[other_index]], distance,
                    &new_edge_id, &new_face_id, &step_report);
            }
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            if (index == 0U && other_index == component_start)
            {
                first_report = step_report;
            }
        }
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_vertex_id = first_report.primary_vertex_id;
            out_report->primary_edge_id = first_report.primary_edge_id;
            out_report->primary_face_id = first_report.primary_face_id;
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(path_visited);
    henka_free(consumed);
    henka_free(degrees);
    henka_free(path_order);
    henka_free(component_offsets);
    henka_free(component_members);
    henka_free(ordered_edge_ids);
    return result;
}

static size_t modeling_face_id_index(
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_face_id face_id)
{
    size_t index;
    for (index = 0U; index < face_count; ++index)
    {
        if (face_ids[index] == face_id) return index;
    }
    return SIZE_MAX;
}

static bool modeling_selected_edge_contains(
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    henka_authoring_edge_id edge_id)
{
    size_t index;
    for (index = 0U; index < edge_count; ++index)
    {
        if (edge_ids[index] == edge_id) return true;
    }
    return false;
}

static henka_result modeling_extrude_closed_interior_edge_region(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float distance,
    bool* out_attempted,
    henka_authoring_modeling_report* out_report)
{
    const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(mesh);
    henka_authoring_vertex_id* boundary_vertices = NULL;
    size_t* vertex_degrees = NULL;
    bool* visited_edges = NULL;
    henka_authoring_face_id* all_face_ids = NULL;
    henka_authoring_face_id* face_queue = NULL;
    henka_authoring_face_id* region_faces = NULL;
    unsigned char* face_components = NULL;
    size_t boundary_vertex_count = 0U;
    size_t face_count = counts.faces;
    size_t index;
    size_t other_index;
    size_t result_count[2] = {0U, 0U};
    bool valid_cycle = true;
    bool ambiguous = false;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_attempted != NULL) *out_attempted = false;
    if (mesh == NULL || edge_ids == NULL || edge_count < 3U ||
        !modeling_finite_scalar(distance) || distance == 0.0f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(edge_count, 2U, &other_index))
    {
        return HENKA_ERROR_LIMIT;
    }
    boundary_vertices = henka_calloc(other_index, sizeof(*boundary_vertices));
    vertex_degrees = henka_calloc(other_index, sizeof(*vertex_degrees));
    visited_edges = henka_calloc(edge_count, sizeof(*visited_edges));
    if (boundary_vertices == NULL || vertex_degrees == NULL || visited_edges == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        if (out_attempted != NULL) *out_attempted = true;
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        const henka_authoring_vertex_id endpoints[2] = {
            edge == NULL ? HENKA_AUTHORING_INVALID_ID : edge->vertices[0],
            edge == NULL ? HENKA_AUTHORING_INVALID_ID : edge->vertices[1]};
        size_t endpoint_index;
        if (edge == NULL || edge->face_count != 2U || endpoints[0] == endpoints[1] ||
            modeling_selected_edge_contains(edge_ids, index, edge->id))
        {
            valid_cycle = false;
            break;
        }
        for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
        {
            size_t vertex_index = SIZE_MAX;
            for (other_index = 0U; other_index < boundary_vertex_count; ++other_index)
            {
                if (boundary_vertices[other_index] == endpoints[endpoint_index])
                {
                    vertex_index = other_index;
                    break;
                }
            }
            if (vertex_index == SIZE_MAX)
            {
                vertex_index = boundary_vertex_count++;
                boundary_vertices[vertex_index] = endpoints[endpoint_index];
            }
            ++vertex_degrees[vertex_index];
            if (vertex_degrees[vertex_index] > 2U)
            {
                valid_cycle = false;
                break;
            }
        }
        if (!valid_cycle) break;
    }
    if (!valid_cycle || boundary_vertex_count != edge_count)
    {
        goto cleanup;
    }
    for (index = 0U; index < boundary_vertex_count; ++index)
    {
        if (vertex_degrees[index] != 2U)
        {
            valid_cycle = false;
            break;
        }
    }
    if (!valid_cycle)
    {
        goto cleanup;
    }
    visited_edges[0] = true;
    for (index = 0U; index < edge_count; ++index)
    {
        if (!visited_edges[index]) continue;
        for (other_index = 0U; other_index < edge_count; ++other_index)
        {
            const henka_authoring_edge* current_edge;
            const henka_authoring_edge* other_edge;
            if (visited_edges[other_index]) continue;
            current_edge = henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
            other_edge = henka_authoring_mesh_get_edge(mesh, edge_ids[other_index]);
            if (current_edge != NULL && other_edge != NULL &&
                (current_edge->vertices[0] == other_edge->vertices[0] ||
                 current_edge->vertices[0] == other_edge->vertices[1] ||
                 current_edge->vertices[1] == other_edge->vertices[0] ||
                 current_edge->vertices[1] == other_edge->vertices[1]))
            {
                visited_edges[other_index] = true;
            }
        }
    }
    for (index = 0U; index < edge_count; ++index)
    {
        if (!visited_edges[index])
        {
            valid_cycle = false;
            break;
        }
    }
    if (!valid_cycle || face_count == 0U)
    {
        goto cleanup;
    }
    all_face_ids = henka_malloc(face_count * sizeof(*all_face_ids));
    face_queue = henka_malloc(face_count * sizeof(*face_queue));
    region_faces = henka_malloc(face_count * sizeof(*region_faces));
    face_components = henka_malloc(face_count * sizeof(*face_components));
    if (all_face_ids == NULL || face_queue == NULL || region_faces == NULL ||
        face_components == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        if (out_attempted != NULL) *out_attempted = true;
        goto cleanup;
    }
    for (index = 0U; index < face_count; ++index)
    {
        if (henka_authoring_mesh_get_face_id_at(mesh, index, &all_face_ids[index]) != HENKA_SUCCESS)
        {
            valid_cycle = false;
            break;
        }
        face_components[index] = 0xffU;
    }
    if (!valid_cycle)
    {
        goto cleanup;
    }
    for (index = 0U; index < 2U; ++index)
    {
        const henka_authoring_edge* first_edge = henka_authoring_mesh_get_edge(mesh, edge_ids[0]);
        const henka_authoring_face_id start_face = first_edge->faces[index];
        size_t queue_head = 0U;
        size_t queue_tail = 0U;
        size_t start_index = modeling_face_id_index(all_face_ids, face_count, start_face);
        if (start_index == SIZE_MAX || face_components[start_index] != 0xffU)
        {
            ambiguous = true;
            break;
        }
        face_components[start_index] = (unsigned char)index;
        face_queue[queue_tail++] = start_face;
        while (queue_head < queue_tail)
        {
            const henka_authoring_face_id current_id = face_queue[queue_head++];
            const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, current_id);
            size_t corner;
            if (face == NULL)
            {
                ambiguous = true;
                break;
            }
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, face->edges[corner]);
                size_t incident;
                if (edge == NULL || modeling_selected_edge_contains(edge_ids, edge_count, edge->id))
                {
                    continue;
                }
                for (incident = 0U; incident < edge->face_count; ++incident)
                {
                    const size_t adjacent_index = modeling_face_id_index(
                        all_face_ids, face_count, edge->faces[incident]);
                    if (edge->faces[incident] == current_id || adjacent_index == SIZE_MAX) continue;
                    if (face_components[adjacent_index] == 0xffU)
                    {
                        face_components[adjacent_index] = (unsigned char)index;
                        face_queue[queue_tail++] = edge->faces[incident];
                    }
                    else if (face_components[adjacent_index] != (unsigned char)index)
                    {
                        ambiguous = true;
                    }
                }
            }
            if (ambiguous) break;
        }
        result_count[index] = queue_tail;
        if (ambiguous) break;
    }
    if (ambiguous || result_count[0] == 0U || result_count[1] == 0U ||
        result_count[0] + result_count[1] != face_count || result_count[0] == result_count[1])
    {
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        const size_t first_face_index = modeling_face_id_index(all_face_ids, face_count, edge->faces[0]);
        const size_t second_face_index = modeling_face_id_index(all_face_ids, face_count, edge->faces[1]);
        if (first_face_index == SIZE_MAX || second_face_index == SIZE_MAX ||
            face_components[first_face_index] == face_components[second_face_index])
        {
            goto cleanup;
        }
    }
    {
        const unsigned char selected_component = result_count[0] < result_count[1] ? 0U : 1U;
        size_t selected_count = 0U;
        for (index = 0U; index < face_count; ++index)
        {
            if (face_components[index] == selected_component)
            {
                region_faces[selected_count++] = all_face_ids[index];
            }
        }
        if (selected_count == 0U || out_attempted == NULL)
        {
            goto cleanup;
        }
        *out_attempted = true;
        result = henka_authoring_mesh_extrude_face_region(
            mesh, region_faces, selected_count, distance, out_report);
    }

cleanup:
    henka_free(face_components);
    henka_free(region_faces);
    henka_free(face_queue);
    henka_free(all_face_ids);
    henka_free(visited_edges);
    henka_free(vertex_degrees);
    henka_free(boundary_vertices);
    return result;
}

static henka_result modeling_extrude_closed_interior_edge_fan_region(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float distance,
    bool* out_attempted,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_face_id* face_ids = NULL;
    henka_authoring_vertex_id* outer_vertex_ids = NULL;
    size_t face_capacity;
    size_t face_count = 0U;
    size_t index;
    henka_authoring_vertex_id branch_vertex_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_attempted != NULL) *out_attempted = false;
    if (mesh == NULL || edge_ids == NULL || edge_count < 3U ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f ||
        !henka_authoring_mesh_validate(mesh) ||
        !henka_checked_size_multiply(edge_count, 2U, &face_capacity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    {
        const henka_authoring_edge* first_edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[0U]);
        size_t endpoint_index;
        if (first_edge == NULL || first_edge->face_count != 2U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
        {
            const henka_authoring_vertex_id candidate =
                first_edge->vertices[endpoint_index];
            bool shared_by_all = true;
            for (index = 1U; index < edge_count; ++index)
            {
                const henka_authoring_edge* edge =
                    henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
                if (edge == NULL ||
                    (edge->vertices[0] != candidate && edge->vertices[1] != candidate))
                {
                    shared_by_all = false;
                    break;
                }
            }
            if (shared_by_all)
            {
                if (branch_vertex_id != HENKA_AUTHORING_INVALID_ID &&
                    branch_vertex_id != candidate)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                branch_vertex_id = candidate;
            }
        }
    }
    if (branch_vertex_id == HENKA_AUTHORING_INVALID_ID ||
        henka_authoring_mesh_get_vertex_edge_count(mesh, branch_vertex_id) != edge_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    face_ids = henka_calloc(face_capacity, sizeof(*face_ids));
    outer_vertex_ids = henka_calloc(edge_count, sizeof(*outer_vertex_ids));
    if (face_ids == NULL || outer_vertex_ids == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        if (out_attempted != NULL) *out_attempted = true;
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        size_t endpoint_index;
        if (edge == NULL || edge->face_count != 2U || edge->hard || edge->seam)
        {
            goto cleanup;
        }
        for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
        {
            const henka_authoring_vertex_id endpoint = edge->vertices[endpoint_index];
            if (endpoint != branch_vertex_id)
            {
                outer_vertex_ids[index] = endpoint;
                break;
            }
        }
        if (outer_vertex_ids[index] == HENKA_AUTHORING_INVALID_ID)
        {
            goto cleanup;
        }
        for (endpoint_index = 0U; endpoint_index < index; ++endpoint_index)
        {
            if (outer_vertex_ids[endpoint_index] == outer_vertex_ids[index] ||
                edge_ids[endpoint_index] == edge_ids[index])
            {
                goto cleanup;
            }
        }
        for (endpoint_index = 0U; endpoint_index < 2U; ++endpoint_index)
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(
                mesh, edge->faces[endpoint_index]);
            if (face == NULL || face->corner_count != 4U ||
                !modeling_face_contains_vertex(face, branch_vertex_id, NULL))
            {
                goto cleanup;
            }
            if (modeling_face_id_index(face_ids, face_count, face->id) == SIZE_MAX)
            {
                if (face_count >= face_capacity) goto cleanup;
                face_ids[face_count++] = face->id;
            }
        }
    }
    if (face_count != edge_count)
    {
        goto cleanup;
    }
    for (index = 0U; index < face_count; ++index)
    {
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face(mesh, face_ids[index]);
        size_t selected_edge_count = 0U;
        size_t corner;
        if (face == NULL) goto cleanup;
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            if (modeling_selected_edge_contains(
                    edge_ids, edge_count, face->edges[corner]))
            {
                ++selected_edge_count;
            }
        }
        if (selected_edge_count != 2U)
        {
            goto cleanup;
        }
    }
    if (out_attempted == NULL)
    {
        goto cleanup;
    }
    *out_attempted = true;
    result = henka_authoring_mesh_extrude_face_region(
        mesh, face_ids, face_count, distance, out_report);

cleanup:
    henka_free(outer_vertex_ids);
    henka_free(face_ids);
    return result;
}

henka_result henka_authoring_mesh_extrude_interior_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_edge_id* ordered_edge_ids = NULL;
    size_t* path_order = NULL;
    size_t* degrees = NULL;
    bool* visited = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    henka_authoring_modeling_report first_report = {0};
    size_t required_vertices;
    size_t required_edges;
    size_t edge_bytes;
    size_t index;
    size_t other_index;
    size_t endpoint_count = 0U;
    size_t start = SIZE_MAX;
    size_t current;
    size_t previous = SIZE_MAX;
    bool pairwise_disjoint = true;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count < 2U ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f ||
        !henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (edge_count >= 3U)
    {
        bool branching_attempted = false;
        result = modeling_extrude_closed_interior_edge_fan_region(
            mesh, edge_ids, edge_count, distance, &branching_attempted, out_report);
        if (branching_attempted)
        {
            return result;
        }
    }
    if (edge_count >= 3U)
    {
        const henka_authoring_edge* first_edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[0U]);
        bool closed_loop = first_edge != NULL && first_edge->face_count == 2U;
        size_t candidate_face_index;

        for (index = 0U; closed_loop && index < edge_count; ++index)
        {
            for (other_index = 0U; other_index < index; ++other_index)
            {
                if (edge_ids[other_index] == edge_ids[index])
                {
                    closed_loop = false;
                    break;
                }
            }
        }
        for (candidate_face_index = 0U;
             closed_loop && candidate_face_index < 2U;
             ++candidate_face_index)
        {
            const henka_authoring_face_id candidate_face_id =
                first_edge->faces[candidate_face_index];
            bool all_edges_bound = true;
            const henka_authoring_face* loop_face;

            for (index = 1U; index < edge_count; ++index)
            {
                const henka_authoring_edge* edge =
                    henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
                if (edge == NULL || edge->face_count != 2U ||
                    (edge->faces[0] != candidate_face_id &&
                     edge->faces[1] != candidate_face_id))
                {
                    all_edges_bound = false;
                    break;
                }
            }
            loop_face = henka_authoring_mesh_get_face(mesh, candidate_face_id);
            if (!all_edges_bound || loop_face == NULL ||
                loop_face->corner_count != edge_count)
            {
                continue;
            }
            for (index = 0U; index < loop_face->corner_count; ++index)
            {
                bool selected = false;
                for (other_index = 0U; other_index < edge_count; ++other_index)
                {
                    if (loop_face->edges[index] == edge_ids[other_index])
                    {
                        selected = true;
                        break;
                    }
                }
                if (!selected)
                {
                    all_edges_bound = false;
                    break;
                }
            }
            if (all_edges_bound)
            {
                before = henka_authoring_mesh_get_counts(mesh);
                henka_authoring_face_id new_face_id =
                    HENKA_AUTHORING_INVALID_ID;
                henka_result loop_result = henka_authoring_mesh_extrude_face(
                    mesh, candidate_face_id, distance, &new_face_id);
                if (loop_result == HENKA_SUCCESS)
                {
                    after = henka_authoring_mesh_get_counts(mesh);
                    modeling_report_count_delta(&before, &after, out_report);
                    if (out_report != NULL)
                    {
                        out_report->primary_face_id = new_face_id;
                    }
                }
                return loop_result;
            }
        }
    }
    if (edge_count >= 3U)
    {
        bool closed_region_attempted = false;
        result = modeling_extrude_closed_interior_edge_region(
            mesh, edge_ids, edge_count, distance, &closed_region_attempted, out_report);
        if (closed_region_attempted)
        {
            return result;
        }
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges ||
        !henka_checked_size_multiply(edge_count, sizeof(*ordered_edge_ids), &edge_bytes) ||
        !henka_checked_size_multiply(edge_count, 2U, &required_vertices) ||
        !henka_checked_size_multiply(edge_count, 3U, &required_edges))
    {
        return HENKA_ERROR_LIMIT;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices < before.vertices || desc.max_edges < before.edges ||
        desc.max_faces < before.faces ||
        desc.max_vertices - before.vertices < required_vertices ||
        desc.max_edges - before.edges < required_edges ||
        desc.max_faces - before.faces < edge_count)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (edge_count >= 4U)
    {
        return modeling_extrude_interior_edge_batch(
            mesh, edge_ids, edge_count, distance, out_report);
    }
    ordered_edge_ids = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    path_order = (size_t*)henka_calloc(edge_count, sizeof(*path_order));
    degrees = (size_t*)henka_calloc(edge_count, sizeof(*degrees));
    visited = (bool*)henka_calloc(edge_count, sizeof(*visited));
    if (ordered_edge_ids == NULL || path_order == NULL || degrees == NULL || visited == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    memcpy(ordered_edge_ids, edge_ids, edge_bytes);

    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, ordered_edge_ids[index]);
        const henka_authoring_face* faces[2] = {NULL, NULL};
        size_t edge_corners[2][2] = {{SIZE_MAX, SIZE_MAX}, {SIZE_MAX, SIZE_MAX}};
        size_t face_index;
        size_t corner;

        if (edge == NULL || edge->face_count != 2U || edge->hard || edge->seam ||
            edge->vertices[0] == edge->vertices[1])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            const henka_authoring_edge* other = henka_authoring_mesh_get_edge(
                mesh, ordered_edge_ids[other_index]);
            if (other == NULL || other->id == edge->id ||
                edge->vertices[0] == other->vertices[0] ||
                edge->vertices[0] == other->vertices[1] ||
                edge->vertices[1] == other->vertices[0] ||
                edge->vertices[1] == other->vertices[1])
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
        }
        faces[0] = henka_authoring_mesh_get_face(mesh, edge->faces[0]);
        faces[1] = henka_authoring_mesh_get_face(mesh, edge->faces[1]);
        if (faces[0] == NULL || faces[1] == NULL || faces[0]->corner_count != 4U ||
            faces[1]->corner_count != 4U ||
            faces[0]->material_region != faces[1]->material_region ||
            faces[0]->smooth != faces[1]->smooth ||
            modeling_vertex_incident_face_count(mesh, edge->vertices[0]) != 2U ||
            modeling_vertex_incident_face_count(mesh, edge->vertices[1]) != 2U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (face_index = 0U; face_index < 2U; ++face_index)
        {
            for (corner = 0U; corner < 4U; ++corner)
            {
                const henka_authoring_vertex_id current_vertex =
                    faces[face_index]->vertices[corner];
                const henka_authoring_vertex_id next_vertex =
                    faces[face_index]->vertices[(corner + 1U) % 4U];
                if ((current_vertex == edge->vertices[0] &&
                        next_vertex == edge->vertices[1]) ||
                    (current_vertex == edge->vertices[1] &&
                        next_vertex == edge->vertices[0]))
                {
                    edge_corners[face_index][0] = corner;
                    edge_corners[face_index][1] = (corner + 1U) % 4U;
                    break;
                }
            }
        }
        if (edge_corners[0][0] == SIZE_MAX || edge_corners[1][0] == SIZE_MAX ||
            !modeling_uv_near(
                faces[0]->uvs[edge_corners[0][0]],
                faces[1]->uvs[edge_corners[1][1]]) ||
            !modeling_uv_near(
                faces[0]->uvs[edge_corners[0][1]],
                faces[1]->uvs[edge_corners[1][0]]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, ordered_edge_ids[index]);
        for (other_index = 0U; other_index < index; ++other_index)
        {
            const henka_authoring_edge* other = henka_authoring_mesh_get_edge(
                mesh, ordered_edge_ids[other_index]);
            const size_t shared_face_count =
                (size_t)(edge->faces[0] == other->faces[0]) +
                (size_t)(edge->faces[0] == other->faces[1]) +
                (size_t)(edge->faces[1] == other->faces[0]) +
                (size_t)(edge->faces[1] == other->faces[1]);
            if (shared_face_count > 1U)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            if (shared_face_count == 1U)
            {
                pairwise_disjoint = false;
                ++degrees[index];
                ++degrees[other_index];
                if (degrees[index] > 2U || degrees[other_index] > 2U)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
            }
        }
    }
    if (pairwise_disjoint)
    {
        result = henka_authoring_mesh_clone(mesh, &candidate);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (index = 0U; index < edge_count; ++index)
        {
            henka_authoring_modeling_report step_report = {0};
            result = henka_authoring_mesh_extrude_edge(
                candidate, ordered_edge_ids[index], distance,
                &(henka_authoring_edge_id){HENKA_AUTHORING_INVALID_ID},
                &(henka_authoring_face_id){HENKA_AUTHORING_INVALID_ID},
                &step_report);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
            if (index == 0U)
            {
                first_report = step_report;
            }
        }
        if (!henka_authoring_mesh_validate(candidate) ||
            !modeling_face_geometry_is_valid(candidate))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_vertex_id = first_report.primary_vertex_id;
                out_report->primary_edge_id = first_report.primary_edge_id;
                out_report->primary_face_id = first_report.primary_face_id;
            }
        }
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        if (degrees[index] == 1U)
        {
            ++endpoint_count;
            if (start == SIZE_MAX || ordered_edge_ids[index] < ordered_edge_ids[start])
            {
                start = index;
            }
        }
    }
    if (endpoint_count != 2U || start == SIZE_MAX)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    current = start;
    for (index = 0U; index < edge_count; ++index)
    {
        size_t next = SIZE_MAX;
        visited[current] = true;
        path_order[index] = current;
        for (other_index = 0U; other_index < edge_count; ++other_index)
        {
            const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
                mesh, ordered_edge_ids[current]);
            const henka_authoring_edge* other = henka_authoring_mesh_get_edge(
                mesh, ordered_edge_ids[other_index]);
            const bool shares_face =
                edge->faces[0] == other->faces[0] || edge->faces[0] == other->faces[1] ||
                edge->faces[1] == other->faces[0] || edge->faces[1] == other->faces[1];
            if (other_index == previous || visited[other_index] || !shares_face)
            {
                continue;
            }
            if (next != SIZE_MAX)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            next = other_index;
        }
        if (index + 1U < edge_count)
        {
            if (next == SIZE_MAX)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            previous = current;
            current = next;
        }
        else if (next != SIZE_MAX)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        henka_authoring_modeling_report step_report = {0};
        henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
        result = modeling_extrude_interior_edge(
            candidate, ordered_edge_ids[path_order[index]], distance,
            &new_edge_id, &new_face_id, &step_report);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        if (index == 0U)
        {
            first_report = step_report;
        }
    }
    if (!henka_authoring_mesh_validate(candidate) ||
        !modeling_face_geometry_is_valid(candidate))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    after = henka_authoring_mesh_get_counts(candidate);
    result = henka_authoring_mesh_copy(mesh, candidate);
    if (result == HENKA_SUCCESS)
    {
        modeling_report_count_delta(&before, &after, out_report);
        if (out_report != NULL)
        {
            out_report->primary_vertex_id = first_report.primary_vertex_id;
            out_report->primary_edge_id = first_report.primary_edge_id;
            out_report->primary_face_id = first_report.primary_face_id;
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(visited);
    henka_free(degrees);
    henka_free(path_order);
    henka_free(ordered_edge_ids);
    return result;
}

henka_result henka_authoring_mesh_extrude_boundary_edges(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_edge_id* sorted_edges = NULL;
    henka_authoring_vertex_id* edge_endpoints = NULL;
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    henka_authoring_modeling_report last_report = {0};
    size_t edge_bytes;
    size_t endpoint_count;
    size_t endpoint_bytes;
    size_t required_vertices;
    size_t required_edges;
    size_t required_faces;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f ||
        !henka_authoring_mesh_validate(mesh) || !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges ||
        !henka_checked_size_multiply(edge_count, sizeof(*sorted_edges), &edge_bytes) ||
        !henka_checked_size_multiply(edge_count, 2U, &endpoint_count) ||
        !henka_checked_size_multiply(endpoint_count, sizeof(*edge_endpoints), &endpoint_bytes) ||
        !henka_checked_size_multiply(edge_count, 2U, &required_vertices) ||
        !henka_checked_size_multiply(edge_count, 3U, &required_edges) ||
        !henka_checked_size_multiply(edge_count, 1U, &required_faces))
    {
        return HENKA_ERROR_LIMIT;
    }
    sorted_edges = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    edge_endpoints = (henka_authoring_vertex_id*)henka_malloc(endpoint_bytes);
    if (sorted_edges == NULL || edge_endpoints == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    memcpy(sorted_edges, edge_ids, edge_bytes);
    qsort(sorted_edges, edge_count, sizeof(*sorted_edges), modeling_vertex_id_compare);
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, sorted_edges[index]);
        const henka_authoring_vertex_id first_vertex = edge == NULL
            ? HENKA_AUTHORING_INVALID_ID : edge->vertices[0];
        const henka_authoring_vertex_id second_vertex = edge == NULL
            ? HENKA_AUTHORING_INVALID_ID : edge->vertices[1];
        size_t previous;
        if (edge == NULL || edge->face_count != 1U || first_vertex == second_vertex ||
            henka_authoring_mesh_get_vertex(mesh, first_vertex) == NULL ||
            henka_authoring_mesh_get_vertex(mesh, second_vertex) == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        edge_endpoints[index * 2U] = first_vertex;
        edge_endpoints[index * 2U + 1U] = second_vertex;
        for (previous = 0U; previous < index; ++previous)
        {
            const henka_authoring_edge* other = henka_authoring_mesh_get_edge(
                mesh, sorted_edges[previous]);
            if (other == NULL || other->faces[0] == edge->faces[0] ||
                other->vertices[0] == first_vertex || other->vertices[0] == second_vertex ||
                other->vertices[1] == first_vertex || other->vertices[1] == second_vertex)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices > desc.max_vertices || before.edges > desc.max_edges ||
        before.faces > desc.max_faces || desc.max_vertices - before.vertices < required_vertices ||
        desc.max_edges - before.edges < required_edges || desc.max_faces - before.faces < required_faces)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < edge_count; ++index)
    {
        const henka_authoring_edge_id current_edge_id = modeling_find_edge_between_vertices(
            candidate, edge_endpoints[index * 2U], edge_endpoints[index * 2U + 1U]);
        henka_authoring_edge_id new_edge_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
        if (current_edge_id == HENKA_AUTHORING_INVALID_ID)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        result = henka_authoring_mesh_extrude_edge(
            candidate, current_edge_id, distance, &new_edge_id, &new_face_id, &last_report);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) || !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_edge_id = last_report.primary_edge_id;
                out_report->primary_face_id = last_report.primary_face_id;
            }
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(edge_endpoints);
    henka_free(sorted_edges);
    return result;
}

static henka_result modeling_extrude_boundary_edge_chain_in_place(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float distance,
    henka_authoring_edge_id* out_primary_edge_id,
    henka_authoring_face_id* out_primary_face_id)
{
    bool* selected_corners = NULL;
    bool* selected_vertices = NULL;
    bool* source_edge_hard = NULL;
    bool* source_edge_seam = NULL;
    henka_authoring_vertex_id* source_vertices = NULL;
    henka_authoring_edge_id* source_edges = NULL;
    henka_vec2* source_uvs = NULL;
    henka_authoring_vertex_id* new_vertices = NULL;
    henka_authoring_vertex_id* updated_vertices = NULL;
    henka_vec2* updated_uvs = NULL;
    henka_authoring_face_loop_update update = {0};
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_desc desc;
    const henka_authoring_edge* first_edge;
    const henka_authoring_face* source_face;
    henka_authoring_face_id source_face_id;
    henka_authoring_face_id primary_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_edge_id primary_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_vec3 normal;
    henka_vec3 offset;
    uint32_t source_material_region;
    bool source_smooth;
    size_t corner_count;
    size_t selected_count = 0U;
    size_t selected_vertex_count = 0U;
    size_t required_edges;
    size_t required_faces;
    size_t required_vertices;
    size_t orphan_boundary_edges = 0U;
    size_t vertex_bytes = 0U;
    size_t edge_bytes = 0U;
    size_t uv_bytes = 0U;
    size_t index;
    size_t run_count = 0U;
    bool closed_chain;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_primary_edge_id != NULL)
    {
        *out_primary_edge_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (out_primary_face_id != NULL)
    {
        *out_primary_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    first_edge = henka_authoring_mesh_get_edge(mesh, edge_ids[0]);
    if (first_edge == NULL || first_edge->face_count != 1U ||
        first_edge->vertices[0] == first_edge->vertices[1])
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source_face_id = first_edge->faces[0];
    source_face = henka_authoring_mesh_get_face(mesh, source_face_id);
    if (source_face == NULL || source_face->corner_count < 3U ||
        source_face->corner_count > desc.max_face_corners)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    corner_count = source_face->corner_count;
    if (!henka_checked_size_multiply(
            corner_count, sizeof(*source_vertices), &vertex_bytes) ||
        !henka_checked_size_multiply(
            corner_count, sizeof(*source_edges), &edge_bytes) ||
        !henka_checked_size_multiply(
            corner_count, sizeof(*source_uvs), &uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }

    selected_corners = (bool*)henka_calloc(corner_count, sizeof(*selected_corners));
    selected_vertices = (bool*)henka_calloc(corner_count, sizeof(*selected_vertices));
    source_edge_hard = (bool*)henka_calloc(corner_count, sizeof(*source_edge_hard));
    source_edge_seam = (bool*)henka_calloc(corner_count, sizeof(*source_edge_seam));
    source_vertices = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    source_edges = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    source_uvs = (henka_vec2*)henka_malloc(uv_bytes);
    new_vertices = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    updated_vertices = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    updated_uvs = (henka_vec2*)henka_malloc(uv_bytes);
    if (selected_corners == NULL || selected_vertices == NULL ||
        source_edge_hard == NULL || source_edge_seam == NULL ||
        source_vertices == NULL || source_edges == NULL || source_uvs == NULL ||
        new_vertices == NULL || updated_vertices == NULL || updated_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    source_material_region = source_face->material_region;
    source_smooth = source_face->smooth;
    memcpy(source_vertices, source_face->vertices, vertex_bytes);
    memcpy(source_edges, source_face->edges, edge_bytes);
    memcpy(source_uvs, source_face->uvs, uv_bytes);
    for (index = 0U; index < corner_count; ++index)
    {
        new_vertices[index] = HENKA_AUTHORING_INVALID_ID;
        updated_vertices[index] = source_vertices[index];
        updated_uvs[index] = source_uvs[index];
    }

    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        size_t corner;
        if (edge == NULL || edge->face_count != 1U || edge->faces[0] != source_face_id ||
            edge->vertices[0] == edge->vertices[1])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        for (corner = 0U; corner < corner_count; ++corner)
        {
            if (source_edges[corner] == edge->id)
            {
                if (selected_corners[corner])
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                selected_corners[corner] = true;
                source_edge_hard[corner] = edge->hard;
                source_edge_seam[corner] = edge->seam;
                ++selected_count;
                break;
            }
        }
        if (corner == corner_count)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    if (selected_count != edge_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    closed_chain = selected_count == corner_count;
    if (!closed_chain)
    {
        for (index = 0U; index < corner_count; ++index)
        {
            const size_t previous = (index + corner_count - 1U) % corner_count;
            if (selected_corners[index] && !selected_corners[previous])
            {
                ++run_count;
            }
        }
        if (run_count != 1U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    for (index = 0U; index < corner_count; ++index)
    {
        const size_t previous = (index + corner_count - 1U) % corner_count;
        selected_vertices[index] = selected_corners[index] || selected_corners[previous];
        if (selected_vertices[index])
        {
            ++selected_vertex_count;
        }
    }
    if (!closed_chain)
    {
        for (index = 0U; index < corner_count; ++index)
        {
            const size_t next = (index + 1U) % corner_count;
            const henka_authoring_edge* edge;
            if (selected_corners[index] ||
                (!selected_vertices[index] && !selected_vertices[next]))
            {
                continue;
            }
            edge = henka_authoring_mesh_get_edge(mesh, source_edges[index]);
            if (edge == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            if (edge->face_count == 1U)
            {
                ++orphan_boundary_edges;
            }
        }
    }
    if (!henka_checked_size_multiply(
            selected_count, closed_chain ? 2U : 3U, &required_edges) ||
        required_edges < orphan_boundary_edges)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    required_edges -= orphan_boundary_edges;
    required_faces = selected_count;
    required_vertices = selected_vertex_count;
    before = henka_authoring_mesh_get_counts(mesh);
    if (before.vertices > desc.max_vertices || before.edges > desc.max_edges ||
        before.faces > desc.max_faces || desc.max_vertices - before.vertices < required_vertices ||
        desc.max_edges - before.edges < required_edges || desc.max_faces - before.faces < required_faces)
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }

    normal = modeling_face_normal(mesh, source_face);
    if (!modeling_finite_vec3(normal) || henka_vec3_length(normal) <= 1.0e-7f)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    offset = henka_vec3_scale(normal, distance);
    if (!modeling_finite_vec3(offset))
    {
        result = HENKA_ERROR_LIMIT;
        goto cleanup;
    }

    for (index = 0U; index < corner_count; ++index)
    {
        const henka_authoring_vertex* source_vertex;
        if (!selected_vertices[index])
        {
            continue;
        }
        source_vertex = henka_authoring_mesh_get_vertex(mesh, source_vertices[index]);
        if (source_vertex == NULL || !modeling_finite_vec3(source_vertex->position))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        result = henka_authoring_mesh_add_vertex(
            mesh, henka_vec3_add(source_vertex->position, offset),
            source_uvs[index], source_vertex->material_region, &new_vertices[index]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }

    for (index = 0U; index < corner_count; ++index)
    {
        const size_t next = (index + 1U) % corner_count;
        const henka_authoring_vertex_id side_vertices[4] = {
            source_vertices[index], source_vertices[next],
            new_vertices[next], new_vertices[index]};
        henka_vec2 side_uvs[4];
        henka_authoring_face_id side_face_id = HENKA_AUTHORING_INVALID_ID;
        henka_authoring_edge_id duplicated_edge_id;
        size_t side_corner;
        if (!selected_corners[index])
        {
            continue;
        }
        result=henka_authoring_mesh_wall_uvs_internal(mesh,side_vertices,source_uvs[index],source_uvs[next],side_uvs);
        if(result!=HENKA_SUCCESS)goto cleanup;
        result = henka_authoring_mesh_add_face(
            mesh, side_vertices, 4U, source_material_region, false, &side_face_id);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (side_corner = 0U; side_corner < 4U; ++side_corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                mesh, side_face_id, side_corner, side_uvs[side_corner]);
            if (result != HENKA_SUCCESS)
            {
                goto cleanup;
            }
        }
        duplicated_edge_id = modeling_find_edge_between_vertices(
            mesh, new_vertices[index], new_vertices[next]);
        if (duplicated_edge_id == HENKA_AUTHORING_INVALID_ID ||
            henka_authoring_mesh_set_edge_hard(
                mesh, duplicated_edge_id, source_edge_hard[index]) != HENKA_SUCCESS ||
            henka_authoring_mesh_set_edge_seam(
                mesh, duplicated_edge_id, source_edge_seam[index]) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (primary_face_id == HENKA_AUTHORING_INVALID_ID)
        {
            primary_face_id = side_face_id;
            primary_edge_id = duplicated_edge_id;
        }
    }

    for (index = 0U; index < corner_count; ++index)
    {
        if (selected_vertices[index])
        {
            updated_vertices[index] = new_vertices[index];
        }
    }
    update.face_id = source_face_id;
    update.vertices = updated_vertices;
    update.uvs = updated_uvs;
    update.corner_count = corner_count;
    update.material_region = source_material_region;
    update.smooth = source_smooth;
    result = henka_authoring_mesh_apply_face_loop_updates_internal(mesh, &update, 1U);
    if (result == HENKA_SUCCESS)
    {
        if (out_primary_edge_id != NULL)
        {
            *out_primary_edge_id = primary_edge_id;
        }
        if (out_primary_face_id != NULL)
        {
            *out_primary_face_id = primary_face_id;
        }
    }

cleanup:
    henka_free(updated_uvs);
    henka_free(updated_vertices);
    henka_free(new_vertices);
    henka_free(source_uvs);
    henka_free(source_edges);
    henka_free(source_vertices);
    henka_free(source_edge_seam);
    henka_free(source_edge_hard);
    henka_free(selected_vertices);
    henka_free(selected_corners);
    return result;
}

henka_result henka_authoring_mesh_extrude_boundary_edge_chain(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_edge_id primary_edge_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id primary_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f ||
        !henka_authoring_mesh_validate(mesh) || !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = modeling_extrude_boundary_edge_chain_in_place(
            candidate, edge_ids, edge_count, distance,
            &primary_edge_id, &primary_face_id);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_edge_id = primary_edge_id;
                out_report->primary_face_id = primary_face_id;
            }
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

static int modeling_boundary_component_endpoint_compare(
    const void* first_value,
    const void* second_value)
{
    const modeling_boundary_component_endpoint* first =
        (const modeling_boundary_component_endpoint*)first_value;
    const modeling_boundary_component_endpoint* second =
        (const modeling_boundary_component_endpoint*)second_value;
    if (first->vertex_id < second->vertex_id) return -1;
    if (first->vertex_id > second->vertex_id) return 1;
    if (first->edge_index < second->edge_index) return -1;
    if (first->edge_index > second->edge_index) return 1;
    return 0;
}

static size_t modeling_boundary_component_find(size_t* parents, size_t index)
{
    size_t root = index;
    while (parents[root] != root)
    {
        root = parents[root];
    }
    while (parents[index] != index)
    {
        const size_t next = parents[index];
        parents[index] = root;
        index = next;
    }
    return root;
}

static void modeling_boundary_component_union(
    size_t* parents,
    size_t* ranks,
    size_t first,
    size_t second)
{
    size_t first_root = modeling_boundary_component_find(parents, first);
    size_t second_root = modeling_boundary_component_find(parents, second);
    if (first_root == second_root)
    {
        return;
    }
    if (ranks[first_root] < ranks[second_root])
    {
        parents[first_root] = second_root;
    }
    else if (ranks[first_root] > ranks[second_root])
    {
        parents[second_root] = first_root;
    }
    else
    {
        parents[second_root] = first_root;
        ranks[first_root] += 1U;
    }
}

henka_result henka_authoring_mesh_extrude_boundary_edge_chains(
    henka_authoring_mesh* mesh,
    const henka_authoring_edge_id* edge_ids,
    size_t edge_count,
    float distance,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_desc desc;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    modeling_boundary_component_endpoint* endpoints = NULL;
    henka_authoring_edge_id* sorted_edge_ids = NULL;
    henka_authoring_edge_id* local_edge_ids = NULL;
    henka_authoring_face_id* component_face_ids = NULL;
    size_t* parents = NULL;
    size_t* ranks = NULL;
    size_t* root_to_component = NULL;
    size_t* component_of = NULL;
    size_t* component_sizes = NULL;
    size_t* component_offsets = NULL;
    size_t* component_cursors = NULL;
    size_t endpoint_count = 0U;
    size_t endpoint_bytes = 0U;
    size_t edge_bytes = 0U;
    size_t face_bytes = 0U;
    size_t size_t_bytes = 0U;
    size_t offset_count = 0U;
    size_t offset_bytes = 0U;
    size_t component_count = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (mesh == NULL || edge_ids == NULL || edge_count == 0U ||
        !modeling_finite_scalar(distance) || fabsf(distance) <= 1.0e-7f ||
        !henka_authoring_mesh_validate(mesh) ||
        !modeling_face_geometry_is_valid(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    desc = henka_authoring_mesh_get_desc(mesh);
    if (edge_count > desc.max_edges)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_add(edge_count, edge_count, &endpoint_count) ||
        !henka_checked_size_add(edge_count, 1U, &offset_count) ||
        !henka_checked_size_multiply(
            endpoint_count, sizeof(*endpoints), &endpoint_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*sorted_edge_ids), &edge_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*component_face_ids), &face_bytes) ||
        !henka_checked_size_multiply(
            edge_count, sizeof(*parents), &size_t_bytes) ||
        !henka_checked_size_multiply(
            offset_count, sizeof(*component_offsets), &offset_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }

    endpoints = (modeling_boundary_component_endpoint*)henka_malloc(endpoint_bytes);
    sorted_edge_ids = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    local_edge_ids = (henka_authoring_edge_id*)henka_malloc(edge_bytes);
    component_face_ids = (henka_authoring_face_id*)henka_malloc(face_bytes);
    parents = (size_t*)henka_malloc(size_t_bytes);
    ranks = (size_t*)henka_calloc(edge_count, sizeof(*ranks));
    root_to_component = (size_t*)henka_malloc(size_t_bytes);
    component_of = (size_t*)henka_malloc(size_t_bytes);
    component_sizes = (size_t*)henka_calloc(edge_count, sizeof(*component_sizes));
    component_offsets = (size_t*)henka_malloc(offset_bytes);
    component_cursors = (size_t*)henka_malloc(size_t_bytes);
    if (endpoints == NULL || sorted_edge_ids == NULL || local_edge_ids == NULL ||
        component_face_ids == NULL || parents == NULL || ranks == NULL ||
        root_to_component == NULL || component_of == NULL ||
        component_sizes == NULL || component_offsets == NULL ||
        component_cursors == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    memcpy(sorted_edge_ids, edge_ids, edge_bytes);
    qsort(sorted_edge_ids, edge_count, sizeof(*sorted_edge_ids),
        modeling_vertex_id_compare);
    for (index = 0U; index < edge_count; ++index)
    {
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        if (edge == NULL || edge->face_count != 1U ||
            edge->vertices[0] == edge->vertices[1] ||
            henka_authoring_mesh_get_vertex(mesh, edge->vertices[0]) == NULL ||
            henka_authoring_mesh_get_vertex(mesh, edge->vertices[1]) == NULL ||
            (index > 0U && sorted_edge_ids[index - 1U] == sorted_edge_ids[index]))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        parents[index] = index;
        root_to_component[index] = SIZE_MAX;
        component_of[index] = SIZE_MAX;
        component_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        endpoints[index * 2U].vertex_id = edge->vertices[0];
        endpoints[index * 2U].edge_index = index;
        endpoints[index * 2U + 1U].vertex_id = edge->vertices[1];
        endpoints[index * 2U + 1U].edge_index = index;
    }

    qsort(endpoints, endpoint_count, sizeof(*endpoints),
        modeling_boundary_component_endpoint_compare);
    {
        size_t run_start = 0U;
        while (run_start < endpoint_count)
        {
            size_t run_end = run_start + 1U;
            while (run_end < endpoint_count &&
                endpoints[run_end].vertex_id == endpoints[run_start].vertex_id)
            {
                modeling_boundary_component_union(
                    parents, ranks,
                    endpoints[run_start].edge_index,
                    endpoints[run_end].edge_index);
                ++run_end;
            }
            run_start = run_end;
        }
    }

    for (index = 0U; index < edge_count; ++index)
    {
        const size_t root = modeling_boundary_component_find(parents, index);
        const henka_authoring_edge* edge =
            henka_authoring_mesh_get_edge(mesh, edge_ids[index]);
        size_t component = root_to_component[root];
        if (component == SIZE_MAX)
        {
            component = component_count++;
            root_to_component[root] = component;
        }
        component_of[index] = component;
        component_sizes[component] += 1U;
        if (component_face_ids[component] == HENKA_AUTHORING_INVALID_ID)
        {
            component_face_ids[component] = edge->faces[0];
        }
        else if (component_face_ids[component] != edge->faces[0])
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    component_offsets[0] = 0U;
    for (index = 0U; index < component_count; ++index)
    {
        if (!henka_checked_size_add(
                component_offsets[index], component_sizes[index],
                &component_offsets[index + 1U]))
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        component_cursors[index] = component_offsets[index];
    }
    if (component_offsets[component_count] != edge_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (index = 0U; index < edge_count; ++index)
    {
        const size_t component = component_of[index];
        const size_t write_index = component_cursors[component]++;
        if (write_index >= edge_count)
        {
            result = HENKA_ERROR_LIMIT;
            goto cleanup;
        }
        local_edge_ids[write_index] = edge_ids[index];
    }

    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U;
         result == HENKA_SUCCESS && index < component_count;
         ++index)
    {
        result = modeling_extrude_boundary_edge_chain_in_place(
            candidate,
            local_edge_ids + component_offsets[index],
            component_sizes[index],
            distance,
            NULL,
            NULL);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
        }
    }

cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(component_cursors);
    henka_free(component_offsets);
    henka_free(component_sizes);
    henka_free(component_of);
    henka_free(root_to_component);
    henka_free(ranks);
    henka_free(parents);
    henka_free(component_face_ids);
    henka_free(local_edge_ids);
    henka_free(sorted_edge_ids);
    henka_free(endpoints);
    return result;
}

static size_t modeling_face_shared_edge_count(
    const henka_authoring_face* first,
    const henka_authoring_face* second)
{
    size_t first_corner;
    size_t shared_edges = 0U;
    if (first == NULL || second == NULL)
    {
        return 0U;
    }
    for (first_corner = 0U; first_corner < first->corner_count; ++first_corner)
    {
        const henka_authoring_vertex_id first_start = first->vertices[first_corner];
        const henka_authoring_vertex_id first_end =
            first->vertices[(first_corner + 1U) % first->corner_count];
        size_t second_corner;
        for (second_corner = 0U; second_corner < second->corner_count; ++second_corner)
        {
            const henka_authoring_vertex_id second_start = second->vertices[second_corner];
            const henka_authoring_vertex_id second_end =
                second->vertices[(second_corner + 1U) % second->corner_count];
            if ((first_start == second_start && first_end == second_end) ||
                (first_start == second_end && first_end == second_start))
            {
                shared_edges += 1U;
                break;
            }
        }
    }
    return shared_edges;
}

static henka_result modeling_inset_candidate(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    float factor,
    henka_authoring_face_id* out_face_id)
{
    const henka_authoring_face* source = henka_authoring_mesh_get_face(mesh, face_id);
    henka_authoring_vertex_id* outer = NULL;
    henka_authoring_vertex_id* inner = NULL;
    henka_vec3 center = {0.0f, 0.0f, 0.0f};
    double uv_center_x = 0.0, uv_center_y = 0.0;
    henka_vec2* source_uvs = NULL;
    size_t corner_count = 0U;
    size_t vertex_bytes = 0U;
    size_t uv_bytes = 0U;
    uint32_t material_region;
    bool smooth;
    size_t corner;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    if (source == NULL || source->corner_count < 3U || out_face_id == NULL ||
        source->corner_count > henka_authoring_mesh_get_desc(mesh).max_face_corners)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(
            source->corner_count, sizeof(*outer), &vertex_bytes) ||
        !henka_checked_size_multiply(
            source->corner_count, sizeof(*source_uvs), &uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    outer = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    inner = (henka_authoring_vertex_id*)henka_malloc(vertex_bytes);
    source_uvs = (henka_vec2*)henka_malloc(uv_bytes);
    if (outer == NULL || inner == NULL || source_uvs == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    corner_count = source->corner_count;
    material_region = source->material_region;
    smooth = source->smooth;
    for (corner = 0U; corner < source->corner_count; ++corner)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, source->vertices[corner]);
        if (vertex == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        outer[corner] = source->vertices[corner];
        source_uvs[corner] = source->uvs[corner];
        uv_center_x += (double)source_uvs[corner].x;
        uv_center_y += (double)source_uvs[corner].y;
        center = henka_vec3_add(center, vertex->position);
    }
    center = henka_vec3_scale(center, 1.0f / (float)source->corner_count);
    /* Inset geometry is homothetic about the face center. Apply the same
     * mapping to the authoritative per-corner UV chart, not the unrelated
     * shared vertex UV. Wide intermediates keep finite float charts finite. */
    uv_center_x /= (double)corner_count;
    uv_center_y /= (double)corner_count;
    for (corner = 0U; corner < source->corner_count; ++corner)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, outer[corner]);
        const henka_vec3 position = henka_vec3_add(center,
            henka_vec3_scale(henka_vec3_subtract(vertex->position, center), factor));
        const henka_vec2 inner_uv={
            (float)(uv_center_x+((double)source_uvs[corner].x-uv_center_x)*(double)factor),
            (float)(uv_center_y+((double)source_uvs[corner].y-uv_center_y)*(double)factor)};
        result = henka_authoring_mesh_add_vertex(mesh, position, inner_uv,
            vertex->material_region, &inner[corner]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    result = henka_authoring_mesh_remove_face(mesh, face_id);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (corner = 0U; corner < corner_count; ++corner)
    {
        henka_authoring_vertex_id ring[4] = {
            outer[corner], outer[(corner + 1U) % corner_count],
            inner[(corner + 1U) % corner_count], inner[corner]};
        result = henka_authoring_mesh_add_face(mesh, ring, 4U, material_region, smooth, out_face_id);
        if (result == HENKA_SUCCESS)
        {
            result = henka_authoring_mesh_set_face_corner_uv(mesh, *out_face_id, 0U, source_uvs[corner]);
            if (result == HENKA_SUCCESS) result = henka_authoring_mesh_set_face_corner_uv(mesh, *out_face_id, 1U, source_uvs[(corner + 1U) % corner_count]);
            const henka_authoring_vertex* inner_next=henka_authoring_mesh_get_vertex(mesh,inner[(corner+1U)%corner_count]);
            const henka_authoring_vertex* inner_current=henka_authoring_mesh_get_vertex(mesh,inner[corner]);
            if (!inner_next || !inner_current) result=HENKA_ERROR_INVALID_STATE;
            if (result == HENKA_SUCCESS) result = henka_authoring_mesh_set_face_corner_uv(mesh, *out_face_id, 2U, inner_next->uv);
            if (result == HENKA_SUCCESS) result = henka_authoring_mesh_set_face_corner_uv(mesh, *out_face_id, 3U, inner_current->uv);
        }
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    result = henka_authoring_mesh_add_face(mesh, inner, corner_count,
        material_region, smooth, out_face_id);
    for (corner = 0U; result == HENKA_SUCCESS && corner < corner_count; ++corner)
    {
        const henka_authoring_vertex* inner_vertex=henka_authoring_mesh_get_vertex(mesh,inner[corner]);
        if (!inner_vertex) result=HENKA_ERROR_INVALID_STATE;
        else result = henka_authoring_mesh_set_face_corner_uv(mesh, *out_face_id, corner, inner_vertex->uv);
    }
cleanup:
    henka_free(source_uvs);
    henka_free(inner);
    henka_free(outer);
    return result;
}

henka_result henka_authoring_mesh_inset_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    float factor,
    henka_authoring_face_id* out_face_id)
{
    henka_authoring_mesh* candidate = NULL;
    henka_result result;
    henka_authoring_face_id new_face_id = HENKA_AUTHORING_INVALID_ID;
    if (out_face_id != NULL)
    {
        *out_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_face_id == NULL || !modeling_finite_scalar(factor) ||
        factor <= 0.0f || factor >= 1.0f || !modeling_face_is_valid(mesh, face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = modeling_inset_candidate(candidate, face_id, factor, &new_face_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_face_id = new_face_id;
    }
    return result;
}

henka_result henka_authoring_mesh_inset_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    float factor,
    henka_authoring_face_id* out_face_ids,
    size_t out_face_capacity,
    size_t* out_face_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    size_t other_index;
    size_t corner;
    size_t other_corner;
    henka_result result;

    modeling_report_reset(out_report);
    if (out_face_count != NULL)
    {
        *out_face_count = 0U;
    }
    if (out_face_ids != NULL)
    {
        for (index = 0U; index < out_face_capacity; ++index)
        {
            out_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    if (mesh == NULL || face_ids == NULL || face_count == 0U ||
        out_face_ids == NULL || out_face_count == NULL ||
        out_face_capacity < face_count || !modeling_finite_scalar(factor) ||
        factor <= 0.0f || factor >= 1.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (face_count > henka_authoring_mesh_get_desc(mesh).max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < face_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_ids[index]);
        if (!modeling_face_is_valid(mesh, face_ids[index]) || face == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            const henka_authoring_face* other =
                henka_authoring_mesh_get_face(mesh, face_ids[other_index]);
            if (face_ids[other_index] == face_ids[index])
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            {
                const size_t shared_edges = modeling_face_shared_edge_count(face, other);
                bool shared_vertex = false;
                for (corner = 0U; corner < face->corner_count && !shared_vertex; ++corner)
                {
                    for (other_corner = 0U; other_corner < other->corner_count; ++other_corner)
                    {
                        if (face->vertices[corner] == other->vertices[other_corner])
                        {
                            shared_vertex = true;
                            break;
                        }
                    }
                }
                if (shared_vertex && shared_edges != 1U)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < face_count; ++index)
    {
        result = modeling_inset_candidate(
            candidate, face_ids[index], factor, &out_face_ids[index]);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = face_ids[0];
            }
            *out_face_count = face_count;
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_bevel_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    float width,
    henka_authoring_face_id* out_face_id)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_face_id inset_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id beveled_face_id = HENKA_AUTHORING_INVALID_ID;
    henka_result result;
    if (out_face_id != NULL)
    {
        *out_face_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_face_id == NULL || !modeling_finite_scalar(width) ||
        width <= 0.0f || width >= 1.0f || !modeling_face_is_valid(mesh, face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS)
    {
        result = modeling_inset_candidate(candidate, face_id, 1.0f - width, &inset_face_id);
    }
    if (result == HENKA_SUCCESS)
    {
        /* The inset ring is the bounded planar bevel. A later hard-surface
         * pass can add a profile or normal-weighted extrusion without changing
         * this operation's transactional contract. */
        beveled_face_id = inset_face_id;
    }
    if (result == HENKA_SUCCESS)
    {
        result = modeling_commit(mesh, candidate);
        candidate = NULL;
    }
    henka_authoring_mesh_destroy(candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_face_id = beveled_face_id;
    }
    return result;
}

henka_result henka_authoring_mesh_bevel_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    float width,
    henka_authoring_face_id* out_face_ids,
    size_t out_face_capacity,
    size_t* out_face_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    size_t index;
    size_t other_index;
    size_t corner;
    size_t other_corner;
    henka_result result;

    modeling_report_reset(out_report);
    if (out_face_count != NULL)
    {
        *out_face_count = 0U;
    }
    if (out_face_ids != NULL)
    {
        for (index = 0U; index < out_face_capacity; ++index)
        {
            out_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    if (mesh == NULL || face_ids == NULL || face_count == 0U ||
        out_face_ids == NULL || out_face_count == NULL ||
        out_face_capacity < face_count || !modeling_finite_scalar(width) ||
        width <= 0.0f || width >= 1.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (face_count > henka_authoring_mesh_get_desc(mesh).max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < face_count; ++index)
    {
        const henka_authoring_face* face =
            henka_authoring_mesh_get_face(mesh, face_ids[index]);
        if (!modeling_face_is_valid(mesh, face_ids[index]) || face == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            const henka_authoring_face* other =
                henka_authoring_mesh_get_face(mesh, face_ids[other_index]);
            if (face_ids[other_index] == face_ids[index] || other == NULL)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            {
                const size_t shared_edges = modeling_face_shared_edge_count(face, other);
                bool shared_vertex = false;
                for (corner = 0U; corner < face->corner_count && !shared_vertex; ++corner)
                {
                    for (other_corner = 0U; other_corner < other->corner_count; ++other_corner)
                    {
                        if (face->vertices[corner] == other->vertices[other_corner])
                        {
                            shared_vertex = true;
                            break;
                        }
                    }
                }
                if (shared_vertex && shared_edges != 1U)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < face_count; ++index)
    {
        result = henka_authoring_mesh_bevel_face(
            candidate, face_ids[index], width, &out_face_ids[index]);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = face_ids[0];
            }
            *out_face_count = face_count;
        }
    }
    henka_authoring_mesh_destroy(candidate);
    if (result != HENKA_SUCCESS)
    {
        for (index = 0U; index < out_face_capacity; ++index)
        {
            out_face_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    return result;
}

henka_result henka_authoring_mesh_subdivide_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_vertex_id* out_center_vertex_ids,
    size_t out_center_vertex_capacity,
    size_t* out_center_vertex_count,
    henka_authoring_modeling_report* out_report);

henka_result henka_authoring_mesh_subdivide_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_authoring_vertex_id* out_center_vertex_id)
{
    henka_authoring_vertex_id center_id = HENKA_AUTHORING_INVALID_ID;
    size_t center_count = 0U;
    henka_result result;
    if (out_center_vertex_id != NULL)
    {
        *out_center_vertex_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_center_vertex_id == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_subdivide_faces(
        mesh, &face_id, 1U, &center_id, 1U, &center_count, NULL);
    if (result == HENKA_SUCCESS)
    {
        *out_center_vertex_id = center_id;
    }
    return result;
}

henka_result henka_authoring_mesh_poke_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_vertex_id* out_center_vertex_ids,
    size_t out_center_vertex_capacity,
    size_t* out_center_vertex_count,
    henka_authoring_modeling_report* out_report);

henka_result henka_authoring_mesh_poke_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_authoring_vertex_id* out_center_vertex_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_vertex_id center_id = HENKA_AUTHORING_INVALID_ID;
    size_t center_count = 0U;
    henka_result result;
    if (out_center_vertex_id != NULL)
    {
        *out_center_vertex_id = HENKA_AUTHORING_INVALID_ID;
    }
    if (mesh == NULL || out_center_vertex_id == NULL)
    {
        modeling_report_reset(out_report);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_authoring_mesh_poke_faces(
        mesh, &face_id, 1U, &center_id, 1U, &center_count, out_report);
    if (result == HENKA_SUCCESS)
    {
        *out_center_vertex_id = center_id;
    }
    return result;
}

typedef struct modeling_poke_plan
{
    henka_authoring_face_id face_id;
    size_t corner_count;
    henka_vec3 center;
    henka_vec2 center_uv;
    henka_vec2* source_uvs;
    henka_authoring_vertex_id* triangle_vertices;
    henka_vec2* triangle_uvs;
    uint32_t material_region;
    bool smooth;
    henka_authoring_face_loop_update update;
} modeling_poke_plan;

static henka_result modeling_prepare_poke_plan(
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    modeling_poke_plan* plan,
    henka_vec3* positions,
    modeling_projected_point* projected)
{
    const henka_authoring_face* source;
    henka_vec3 center = {0.0f, 0.0f, 0.0f};
    henka_vec3 normal = {0.0f, 0.0f, 0.0f};
    henka_vec2 center_uv = {0.0f, 0.0f};
    size_t corner_count;
    size_t corner;
    float normal_length;
    float signed_area = 0.0f;
    float extent = 1.0f;
    float orientation;
    int projection_axis;

    if (mesh == NULL || plan == NULL || positions == NULL || projected == NULL ||
        !henka_authoring_mesh_validate(mesh) || !modeling_face_is_valid(mesh, face_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    source = henka_authoring_mesh_get_face(mesh, face_id);
    if (source == NULL || source->corner_count < 3U ||
        source->corner_count > henka_authoring_mesh_get_desc(mesh).max_face_corners ||
        plan->source_uvs == NULL || plan->triangle_vertices == NULL ||
        plan->triangle_uvs == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    plan->face_id = face_id;
    plan->corner_count = corner_count = source->corner_count;
    plan->material_region = source->material_region;
    plan->smooth = source->smooth;
    for (corner = 0U; corner < corner_count; ++corner)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            mesh, source->vertices[corner]);
        const henka_authoring_vertex* next = henka_authoring_mesh_get_vertex(
            mesh, source->vertices[(corner + 1U) % corner_count]);
        if (vertex == NULL || next == NULL || !modeling_finite_vec3(vertex->position) ||
            !modeling_finite_scalar(source->uvs[corner].x) ||
            !modeling_finite_scalar(source->uvs[corner].y))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        positions[corner] = vertex->position;
        plan->source_uvs[corner] = source->uvs[corner];
        center = henka_vec3_add(center, vertex->position);
        center_uv.x += source->uvs[corner].x;
        center_uv.y += source->uvs[corner].y;
        normal.x += (vertex->position.y - next->position.y) *
            (vertex->position.z + next->position.z);
        normal.y += (vertex->position.z - next->position.z) *
            (vertex->position.x + next->position.x);
        normal.z += (vertex->position.x - next->position.x) *
            (vertex->position.y + next->position.y);
    }
    normal_length = henka_vec3_length(normal);
    if (!modeling_finite_vec3(normal) || !isfinite(normal_length) || normal_length <= 1.0e-7f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    center = henka_vec3_scale(center, 1.0f / (float)corner_count);
    center_uv.x /= (float)corner_count;
    center_uv.y /= (float)corner_count;
    projection_axis = fabsf(normal.x) >= fabsf(normal.y) && fabsf(normal.x) >= fabsf(normal.z)
        ? 0 : (fabsf(normal.y) >= fabsf(normal.z) ? 1 : 2);
    for (corner = 0U; corner < corner_count; ++corner)
    {
        const henka_vec3 difference = henka_vec3_subtract(positions[corner], positions[0]);
        const float distance = fabsf(henka_vec3_dot(normal, difference) / normal_length);
        if (!isfinite(distance) || distance > 1.0e-4f * extent)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (fabsf(difference.x) > extent) extent = fabsf(difference.x);
        if (fabsf(difference.y) > extent) extent = fabsf(difference.y);
        if (fabsf(difference.z) > extent) extent = fabsf(difference.z);
        projected[corner] = modeling_project_position(positions[corner], projection_axis);
    }
    for (corner = 0U; corner < corner_count; ++corner)
    {
        signed_area += projected[corner].x * projected[(corner + 1U) % corner_count].y -
            projected[(corner + 1U) % corner_count].x * projected[corner].y;
    }
    if (!isfinite(signed_area) || fabsf(signed_area) <= 1.0e-7f ||
        !modeling_projected_polygon_is_simple(projected, corner_count))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    orientation = signed_area > 0.0f ? 1.0f : -1.0f;
    for (corner = 0U; corner < corner_count; ++corner)
    {
        const size_t next = (corner + 1U) % corner_count;
        const size_t previous = (corner + corner_count - 1U) % corner_count;
        if (modeling_projected_cross(
                projected[previous], projected[corner], projected[next]) * orientation <= 1.0e-7f)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        const size_t triangle_offset = corner * 3U;
        plan->triangle_vertices[triangle_offset] = source->vertices[corner];
        plan->triangle_vertices[triangle_offset + 1U] = source->vertices[next];
        plan->triangle_vertices[triangle_offset + 2U] = HENKA_AUTHORING_INVALID_ID;
        plan->triangle_uvs[triangle_offset] = plan->source_uvs[corner];
        plan->triangle_uvs[triangle_offset + 1U] = plan->source_uvs[next];
        plan->triangle_uvs[triangle_offset + 2U] = center_uv;
    }
    plan->center = center;
    plan->center_uv = center_uv;
    plan->update.face_id = face_id;
    plan->update.vertices = plan->triangle_vertices;
    plan->update.uvs = plan->triangle_uvs;
    plan->update.corner_count = 3U;
    plan->update.material_region = plan->material_region;
    plan->update.smooth = plan->smooth;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_poke_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_vertex_id* out_center_vertex_ids,
    size_t out_center_vertex_capacity,
    size_t* out_center_vertex_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_vertex_id* candidate_center_ids = NULL;
    modeling_poke_plan* plans = NULL;
    henka_authoring_face_loop_update* updates = NULL;
    henka_vec2* source_uvs = NULL;
    henka_authoring_vertex_id* triangle_vertices = NULL;
    henka_vec2* triangle_uvs = NULL;
    henka_vec3* positions = NULL;
    modeling_projected_point* projected = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    size_t center_bytes;
    size_t plan_bytes;
    size_t update_bytes;
    size_t source_uv_bytes;
    size_t triangle_corner_count;
    size_t triangle_vertex_bytes;
    size_t triangle_uv_bytes;
    size_t position_bytes;
    size_t projected_bytes;
    size_t total_corner_count = 0U;
    size_t max_corner_count = 0U;
    size_t corner_offset = 0U;
    size_t required_edges = 0U;
    size_t required_faces = 0U;
    size_t index;
    size_t other_index;
    size_t corner;
    size_t other_corner;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    modeling_report_reset(out_report);
    if (out_center_vertex_count != NULL)
    {
        *out_center_vertex_count = 0U;
    }
    if (out_center_vertex_ids != NULL)
    {
        for (index = 0U; index < out_center_vertex_capacity; ++index)
        {
            out_center_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    if (mesh == NULL || face_ids == NULL || face_count == 0U ||
        out_center_vertex_ids == NULL || out_center_vertex_count == NULL ||
        out_center_vertex_capacity < face_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (face_count > henka_authoring_mesh_get_desc(mesh).max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    for (index = 0U; index < face_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_ids[index]);
        if (!modeling_face_is_valid(mesh, face_ids[index]) || face == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (face->corner_count < 3U || face->corner_count > desc.max_face_corners)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (!henka_checked_size_add(required_edges, face->corner_count, &required_edges) ||
            !henka_checked_size_add(required_faces, face->corner_count - 1U, &required_faces) ||
            !henka_checked_size_add(
                total_corner_count, face->corner_count, &total_corner_count))
        {
            return HENKA_ERROR_LIMIT;
        }
        if (face->corner_count > max_corner_count)
        {
            max_corner_count = face->corner_count;
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            const henka_authoring_face* other =
                henka_authoring_mesh_get_face(mesh, face_ids[other_index]);
            henka_authoring_vertex_id shared_vertices[2] = {
                HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
            size_t shared_vertex_count = 0U;
            if (face_ids[other_index] == face_ids[index] || other == NULL)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                for (other_corner = 0U; other_corner < other->corner_count; ++other_corner)
                {
                    if (face->vertices[corner] == other->vertices[other_corner])
                    {
                        if (shared_vertex_count >= 2U)
                        {
                            return HENKA_ERROR_INVALID_ARGUMENT;
                        }
                        shared_vertices[shared_vertex_count++] = face->vertices[corner];
                    }
                }
            }
            if (shared_vertex_count > 0U &&
                (shared_vertex_count != 2U ||
                 !modeling_face_contains_vertex_pair_edge(
                     face, shared_vertices[0], shared_vertices[1]) ||
                 !modeling_face_contains_vertex_pair_edge(
                     other, shared_vertices[0], shared_vertices[1]) ||
                 modeling_find_edge_between_vertices(
                     mesh, shared_vertices[0], shared_vertices[1]) ==
                     HENKA_AUTHORING_INVALID_ID))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices < before.vertices || desc.max_edges < before.edges ||
        desc.max_faces < before.faces || desc.max_vertices - before.vertices < face_count ||
        desc.max_edges - before.edges < required_edges ||
        desc.max_faces - before.faces < required_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(face_count, sizeof(*candidate_center_ids), &center_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(face_count, sizeof(*plans), &plan_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(face_count, sizeof(*updates), &update_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(
            total_corner_count, sizeof(*source_uvs), &source_uv_bytes) ||
        !henka_checked_size_multiply(total_corner_count, 3U, &triangle_corner_count) ||
        !henka_checked_size_multiply(
            triangle_corner_count, sizeof(*triangle_vertices), &triangle_vertex_bytes) ||
        !henka_checked_size_multiply(
            triangle_corner_count, sizeof(*triangle_uvs), &triangle_uv_bytes) ||
        !henka_checked_size_multiply(max_corner_count, sizeof(*positions), &position_bytes) ||
        !henka_checked_size_multiply(max_corner_count, sizeof(*projected), &projected_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    candidate_center_ids = (henka_authoring_vertex_id*)henka_malloc(center_bytes);
    plans = (modeling_poke_plan*)henka_calloc(1U, plan_bytes);
    updates = (henka_authoring_face_loop_update*)henka_calloc(1U, update_bytes);
    source_uvs = (henka_vec2*)henka_malloc(source_uv_bytes);
    triangle_vertices = (henka_authoring_vertex_id*)henka_malloc(triangle_vertex_bytes);
    triangle_uvs = (henka_vec2*)henka_malloc(triangle_uv_bytes);
    positions = (henka_vec3*)henka_malloc(position_bytes);
    projected = (modeling_projected_point*)henka_malloc(projected_bytes);
    if (candidate_center_ids == NULL || plans == NULL || updates == NULL ||
        source_uvs == NULL || triangle_vertices == NULL || triangle_uvs == NULL ||
        positions == NULL || projected == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < face_count; ++index)
    {
        candidate_center_ids[index] = HENKA_AUTHORING_INVALID_ID;
        plans[index].source_uvs = &source_uvs[corner_offset];
        plans[index].triangle_vertices = &triangle_vertices[corner_offset * 3U];
        plans[index].triangle_uvs = &triangle_uvs[corner_offset * 3U];
        result = modeling_prepare_poke_plan(
            mesh, face_ids[index], &plans[index], positions, projected);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        corner_offset += plans[index].corner_count;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < face_count; ++index)
    {
        result = henka_authoring_mesh_add_vertex(
            candidate,
            plans[index].center,
            plans[index].center_uv,
            plans[index].material_region,
            &candidate_center_ids[index]);
        for (corner = 0U;
             result == HENKA_SUCCESS && corner < plans[index].corner_count;
             ++corner)
        {
            plans[index].triangle_vertices[corner * 3U + 2U] = candidate_center_ids[index];
        }
        updates[index] = plans[index].update;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_apply_face_loop_updates_internal(
            candidate,
            updates,
            face_count);
    }
    for (index = 0U; result == HENKA_SUCCESS && index < face_count; ++index)
    {
        for (corner = 1U;
             result == HENKA_SUCCESS && corner < plans[index].corner_count;
             ++corner)
        {
            henka_authoring_face_id added_face = HENKA_AUTHORING_INVALID_ID;
            size_t uv_corner;
            result = henka_authoring_mesh_add_face(
                candidate,
                &plans[index].triangle_vertices[corner * 3U],
                3U,
                plans[index].material_region,
                plans[index].smooth,
                &added_face);
            for (uv_corner = 0U;
                 result == HENKA_SUCCESS && uv_corner < 3U;
                 ++uv_corner)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate,
                    added_face,
                    uv_corner,
                    plans[index].triangle_uvs[corner * 3U + uv_corner]);
            }
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) || !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = face_ids[0];
            }
            memcpy(
                out_center_vertex_ids,
                candidate_center_ids,
                center_bytes);
            *out_center_vertex_count = face_count;
        }
    }
cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(candidate_center_ids);
    henka_free(plans);
    henka_free(updates);
    henka_free(source_uvs);
    henka_free(triangle_vertices);
    henka_free(triangle_uvs);
    henka_free(positions);
    henka_free(projected);
    return result;
}

typedef struct modeling_subdivide_plan
{
    henka_authoring_face_id face_id;
    size_t corner_count;
    henka_authoring_vertex_id* outer;
    size_t* edge_indices;
    henka_vec2* source_uvs;
    henka_vec2* midpoint_uvs;
    henka_vec3 center;
    henka_vec2 center_uv;
    henka_authoring_vertex_id center_id;
    uint32_t material_region;
    bool smooth;
} modeling_subdivide_plan;

typedef struct modeling_subdivide_edge_plan
{
    henka_authoring_vertex_id first_vertex_id;
    henka_authoring_vertex_id second_vertex_id;
    henka_authoring_vertex_id midpoint_id;
    henka_authoring_edge_id source_edge_id;
    bool hard;
    bool seam;
    henka_vec3 position;
    henka_vec2 uv;
    uint32_t material_region;
} modeling_subdivide_edge_plan;

henka_result henka_authoring_mesh_subdivide_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_vertex_id* out_center_vertex_ids,
    size_t out_center_vertex_capacity,
    size_t* out_center_vertex_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    modeling_subdivide_plan* plans = NULL;
    modeling_subdivide_edge_plan* edge_plans = NULL;
    henka_authoring_face_loop_update* updates = NULL;
    henka_authoring_vertex_id* outer_data = NULL;
    size_t* edge_index_data = NULL;
    henka_vec2* source_uv_data = NULL;
    henka_vec2* midpoint_uv_data = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_authoring_mesh_desc desc;
    size_t plan_bytes;
    size_t edge_capacity;
    size_t edge_bytes;
    size_t update_bytes;
    size_t update_capacity;
    size_t neighbor_count = 0U;
    size_t corner_vertex_bytes;
    size_t corner_index_bytes;
    size_t corner_uv_bytes;
    size_t total_corner_count = 0U;
    size_t corner_offset = 0U;
    size_t edge_plan_count = 0U;
    size_t index;
    size_t other_index;
    size_t corner;
    henka_result result;

    modeling_report_reset(out_report);
    if (out_center_vertex_count != NULL)
    {
        *out_center_vertex_count = 0U;
    }
    if (out_center_vertex_ids != NULL)
    {
        for (index = 0U; index < out_center_vertex_capacity; ++index)
        {
            out_center_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    if (mesh == NULL || face_ids == NULL || face_count == 0U ||
        out_center_vertex_ids == NULL || out_center_vertex_count == NULL ||
        out_center_vertex_capacity < face_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (face_count > henka_authoring_mesh_get_desc(mesh).max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(mesh);
    for (index = 0U; index < face_count; ++index)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_ids[index]);
        if (face == NULL || !modeling_face_is_valid(mesh, face_ids[index]))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (face->corner_count < 3U || face->corner_count > desc.max_face_corners)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (!henka_checked_size_add(
                total_corner_count, face->corner_count, &total_corner_count))
        {
            return HENKA_ERROR_LIMIT;
        }
        for (other_index = 0U; other_index < index; ++other_index)
        {
            const henka_authoring_face* other =
                henka_authoring_mesh_get_face(mesh, face_ids[other_index]);
            henka_authoring_vertex_id shared_vertices[2] = {
                HENKA_AUTHORING_INVALID_ID, HENKA_AUTHORING_INVALID_ID};
            size_t shared_vertex_count = 0U;
            size_t other_corner;
            if (face_ids[other_index] == face_ids[index] || other == NULL)
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for (corner = 0U; corner < face->corner_count; ++corner)
            {
                for (other_corner = 0U; other_corner < other->corner_count; ++other_corner)
                {
                    if (face->vertices[corner] == other->vertices[other_corner])
                    {
                        if (shared_vertex_count >= 2U)
                        {
                            return HENKA_ERROR_INVALID_ARGUMENT;
                        }
                        shared_vertices[shared_vertex_count++] = face->vertices[corner];
                    }
                }
            }
            if (shared_vertex_count > 0U &&
                (shared_vertex_count != 2U ||
                 !modeling_face_contains_vertex_pair_edge(
                     face, shared_vertices[0], shared_vertices[1]) ||
                 !modeling_face_contains_vertex_pair_edge(
                     other, shared_vertices[0], shared_vertices[1]) ||
                 modeling_find_edge_between_vertices(
                     mesh, shared_vertices[0], shared_vertices[1]) ==
                     HENKA_AUTHORING_INVALID_ID))
            {
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (desc.max_vertices < before.vertices || desc.max_edges < before.edges ||
        desc.max_faces < before.faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_checked_size_multiply(face_count, sizeof(*plans), &plan_bytes) ||
        !henka_checked_size_add(face_count, total_corner_count, &update_capacity) ||
        !henka_checked_size_multiply(update_capacity, sizeof(*updates), &update_bytes) ||
        !henka_checked_size_multiply(total_corner_count, sizeof(*outer_data), &corner_vertex_bytes) ||
        !henka_checked_size_multiply(total_corner_count, sizeof(*edge_index_data), &corner_index_bytes) ||
        !henka_checked_size_multiply(total_corner_count, sizeof(*source_uv_data), &corner_uv_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    edge_capacity = total_corner_count;
    if (!henka_checked_size_multiply(edge_capacity, sizeof(*edge_plans), &edge_bytes))
    {
        return HENKA_ERROR_LIMIT;
    }
    plans = (modeling_subdivide_plan*)henka_calloc(1U, plan_bytes);
    edge_plans = (modeling_subdivide_edge_plan*)henka_calloc(1U, edge_bytes);
    updates = (henka_authoring_face_loop_update*)henka_calloc(1U, update_bytes);
    outer_data = (henka_authoring_vertex_id*)henka_malloc(corner_vertex_bytes);
    edge_index_data = (size_t*)henka_malloc(corner_index_bytes);
    source_uv_data = (henka_vec2*)henka_malloc(corner_uv_bytes);
    midpoint_uv_data = (henka_vec2*)henka_malloc(corner_uv_bytes);
    if (plans == NULL || edge_plans == NULL || updates == NULL || outer_data == NULL ||
        edge_index_data == NULL || source_uv_data == NULL || midpoint_uv_data == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (index = 0U; index < face_count; ++index)
    {
        const henka_authoring_face* source =
            henka_authoring_mesh_get_face(mesh, face_ids[index]);
        modeling_subdivide_plan* plan = &plans[index];
        plan->face_id = face_ids[index];
        plan->corner_count = source->corner_count;
        plan->outer = &outer_data[corner_offset];
        plan->edge_indices = &edge_index_data[corner_offset];
        plan->source_uvs = &source_uv_data[corner_offset];
        plan->midpoint_uvs = &midpoint_uv_data[corner_offset];
        corner_offset += plan->corner_count;
        plan->material_region = source->material_region;
        plan->smooth = source->smooth;
        plan->center_id = HENKA_AUTHORING_INVALID_ID;
        for (corner = 0U; corner < plan->corner_count; ++corner)
        {
            const size_t next = (corner + 1U) % plan->corner_count;
            const henka_authoring_vertex* vertex =
                henka_authoring_mesh_get_vertex(mesh, source->vertices[corner]);
            const henka_authoring_vertex* next_vertex =
                henka_authoring_mesh_get_vertex(mesh, source->vertices[next]);
            size_t edge_index = SIZE_MAX;
            size_t candidate_edge;
            if (vertex == NULL || next_vertex == NULL)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            plan->outer[corner] = source->vertices[corner];
            plan->source_uvs[corner] = source->uvs[corner];
            plan->midpoint_uvs[corner] = (henka_vec2){
                (source->uvs[corner].x + source->uvs[next].x) * 0.5f,
                (source->uvs[corner].y + source->uvs[next].y) * 0.5f};
            plan->center = henka_vec3_add(plan->center, vertex->position);
            plan->center_uv.x += source->uvs[corner].x;
            plan->center_uv.y += source->uvs[corner].y;
            for (candidate_edge = 0U; candidate_edge < edge_plan_count; ++candidate_edge)
            {
                const modeling_subdivide_edge_plan* edge = &edge_plans[candidate_edge];
                if ((edge->first_vertex_id == source->vertices[corner] &&
                     edge->second_vertex_id == source->vertices[next]) ||
                    (edge->first_vertex_id == source->vertices[next] &&
                     edge->second_vertex_id == source->vertices[corner]))
                {
                    edge_index = candidate_edge;
                    break;
                }
            }
            if (edge_index == SIZE_MAX)
            {
                modeling_subdivide_edge_plan* edge;
                if (edge_plan_count >= edge_capacity)
                {
                    result = HENKA_ERROR_LIMIT;
                    goto cleanup;
                }
                edge_index = edge_plan_count++;
                edge = &edge_plans[edge_index];
                edge->first_vertex_id = source->vertices[corner];
                edge->second_vertex_id = source->vertices[next];
                edge->midpoint_id = HENKA_AUTHORING_INVALID_ID;
                edge->source_edge_id = source->edges[corner];
                const henka_authoring_edge* original_edge = henka_authoring_mesh_get_edge(mesh, edge->source_edge_id);
                if (original_edge == NULL || original_edge->face_count > 2U)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                edge->hard = original_edge->hard;
                edge->seam = original_edge->seam;
                edge->position = henka_vec3_scale(
                    henka_vec3_add(vertex->position, next_vertex->position), 0.5f);
                edge->uv = (henka_vec2){
                    (source->uvs[corner].x + source->uvs[next].x) * 0.5f,
                    (source->uvs[corner].y + source->uvs[next].y) * 0.5f};
                edge->material_region = source->material_region;
            }
            plan->edge_indices[corner] = edge_index;
        }
        plan->center = henka_vec3_scale(
            plan->center, 1.0f / (float)plan->corner_count);
        plan->center_uv.x /= (float)plan->corner_count;
        plan->center_uv.y /= (float)plan->corner_count;
        updates[index].face_id = plan->face_id;
        updates[index].remove = true;
    }
    /* A partial subdivision remains conforming: every incident unselected
     * face must receive the same midpoint on a selected source edge. Merely
     * removing the selected faces leaves T-junctions and shading cracks. */
    for (index = 0U; index < edge_plan_count; ++index)
    {
        const henka_authoring_edge* original_edge = henka_authoring_mesh_get_edge(mesh, edge_plans[index].source_edge_id);
        if (original_edge == NULL || original_edge->face_count > 2U) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
        for (size_t adjacent = 0U; adjacent < original_edge->face_count; ++adjacent)
        {
            const henka_authoring_face_id adjacent_id = original_edge->faces[adjacent];
            bool exists = false;
            for (other_index = 0U; other_index < face_count + neighbor_count; ++other_index)
                if (updates[other_index].face_id == adjacent_id) { exists = true; break; }
            if (!exists)
            {
                if (face_count + neighbor_count >= update_capacity) { result = HENKA_ERROR_LIMIT; goto cleanup; }
                updates[face_count + neighbor_count++].face_id = adjacent_id;
            }
        }
    }
    for (index = face_count; index < face_count + neighbor_count; ++index)
    {
        const henka_authoring_face* neighbor = henka_authoring_mesh_get_face(mesh, updates[index].face_id);
        size_t wanted = neighbor != NULL ? neighbor->corner_count : 0U;
        if (neighbor == NULL) { result = HENKA_ERROR_INVALID_ARGUMENT; goto cleanup; }
        for (corner = 0U; corner < neighbor->corner_count; ++corner)
            for (other_index = 0U; other_index < edge_plan_count; ++other_index)
                if (neighbor->edges[corner] == edge_plans[other_index].source_edge_id)
                { if (!henka_checked_size_add(wanted, 1U, &wanted)) { result = HENKA_ERROR_LIMIT; goto cleanup; } break; }
        if (wanted > desc.max_face_corners) { result = HENKA_ERROR_LIMIT; goto cleanup; }
        size_t vb, ub;
        if (!henka_checked_size_multiply(wanted, sizeof(henka_authoring_vertex_id), &vb) ||
            !henka_checked_size_multiply(wanted, sizeof(henka_vec2), &ub)) { result = HENKA_ERROR_LIMIT; goto cleanup; }
        updates[index].vertices = henka_malloc(vb);
        updates[index].uvs = henka_malloc(ub);
        if (!updates[index].vertices || !updates[index].uvs) { result = HENKA_ERROR_OUT_OF_MEMORY; goto cleanup; }
        updates[index].corner_count = wanted;
        updates[index].material_region = neighbor->material_region;
        updates[index].smooth = neighbor->smooth;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; result == HENKA_SUCCESS && index < edge_plan_count; ++index)
    {
        modeling_subdivide_edge_plan* edge = &edge_plans[index];
        result = henka_authoring_mesh_add_vertex(
            candidate,
            edge->position,
            edge->uv,
            edge->material_region,
            &edge->midpoint_id);
    }
    for (index = face_count; result == HENKA_SUCCESS && index < face_count + neighbor_count; ++index)
    {
        const henka_authoring_face* neighbor = henka_authoring_mesh_get_face(mesh, updates[index].face_id);
        henka_authoring_vertex_id* vertices = (henka_authoring_vertex_id*)updates[index].vertices;
        henka_vec2* uvs = (henka_vec2*)updates[index].uvs;
        size_t output_corner = 0U;
        for (corner = 0U; corner < neighbor->corner_count; ++corner)
        {
            const size_t next = (corner + 1U) % neighbor->corner_count;
            vertices[output_corner] = neighbor->vertices[corner];
            uvs[output_corner++] = neighbor->uvs[corner];
            for (other_index = 0U; other_index < edge_plan_count; ++other_index)
                if (neighbor->edges[corner] == edge_plans[other_index].source_edge_id)
                {
                    vertices[output_corner] = edge_plans[other_index].midpoint_id;
                    uvs[output_corner++] = (henka_vec2){
                        (neighbor->uvs[corner].x + neighbor->uvs[next].x) * 0.5f,
                        (neighbor->uvs[corner].y + neighbor->uvs[next].y) * 0.5f};
                    break;
                }
        }
        if (output_corner != updates[index].corner_count) result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
        result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, updates, face_count + neighbor_count);
    for (index = 0U; result == HENKA_SUCCESS && index < face_count; ++index)
    {
        result = henka_authoring_mesh_add_vertex(
            candidate,
            plans[index].center,
            plans[index].center_uv,
            plans[index].material_region,
            &plans[index].center_id);
        out_center_vertex_ids[index] = plans[index].center_id;
    }
    for (index = 0U; result == HENKA_SUCCESS && index < face_count; ++index)
    {
        modeling_subdivide_plan* plan = &plans[index];
        for (corner = 0U; result == HENKA_SUCCESS && corner < plan->corner_count; ++corner)
        {
            const size_t previous = (corner + plan->corner_count - 1U) % plan->corner_count;
            const modeling_subdivide_edge_plan* edge = &edge_plans[plan->edge_indices[corner]];
            const modeling_subdivide_edge_plan* previous_edge =
                &edge_plans[plan->edge_indices[previous]];
            const henka_authoring_vertex_id quad[4] = {
                plan->outer[corner], edge->midpoint_id, plan->center_id,
                previous_edge->midpoint_id};
            henka_authoring_face_id added_face = HENKA_AUTHORING_INVALID_ID;
            result = henka_authoring_mesh_add_face(
                candidate, quad, 4U, plan->material_region, plan->smooth, &added_face);
            if (result == HENKA_SUCCESS)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, added_face, 0U, plan->source_uvs[corner]);
            }
            if (result == HENKA_SUCCESS)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, added_face, 1U, plan->midpoint_uvs[corner]);
            }
            if (result == HENKA_SUCCESS)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, added_face, 2U, plan->center_uv);
            }
            if (result == HENKA_SUCCESS)
            {
                result = henka_authoring_mesh_set_face_corner_uv(
                    candidate, added_face, 3U, plan->midpoint_uvs[previous]);
            }
        }
    }
    /* Preserve hard/seam intent on both halves, even when the original
     * edge was removed together with its selected incident faces. */
    for (index = 0U; result == HENKA_SUCCESS && index < edge_plan_count; ++index)
    {
        const modeling_subdivide_edge_plan* edge = &edge_plans[index];
        const henka_authoring_edge_id halves[2] = {
            modeling_find_edge_between_vertices(candidate, edge->first_vertex_id, edge->midpoint_id),
            modeling_find_edge_between_vertices(candidate, edge->midpoint_id, edge->second_vertex_id)};
        for (size_t half = 0U; result == HENKA_SUCCESS && half < 2U; ++half)
        {
            if (halves[half] == HENKA_AUTHORING_INVALID_ID) { result = HENKA_ERROR_INVALID_ARGUMENT; break; }
            result = henka_authoring_mesh_set_edge_hard(candidate, halves[half], edge->hard);
            if (result == HENKA_SUCCESS) result = henka_authoring_mesh_set_edge_seam(candidate, halves[half], edge->seam);
        }
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) ||
         !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL)
            {
                out_report->primary_face_id = face_ids[0];
            }
            *out_center_vertex_count = face_count;
        }
    }
cleanup:
    henka_authoring_mesh_destroy(candidate);
    henka_free(plans);
    henka_free(edge_plans);
    if (updates != NULL)
    {
        for (index = face_count; index < face_count + neighbor_count; ++index)
        {
            henka_free((void*)updates[index].vertices);
            henka_free((void*)updates[index].uvs);
        }
    }
    henka_free(updates);
    henka_free(outer_data);
    henka_free(edge_index_data);
    henka_free(source_uv_data);
    henka_free(midpoint_uv_data);
    if (result != HENKA_SUCCESS)
    {
        for (index = 0U; index < out_center_vertex_capacity; ++index)
        {
            out_center_vertex_ids[index] = HENKA_AUTHORING_INVALID_ID;
        }
    }
    return result;
}

henka_result henka_authoring_face_triangles_internal(
    const henka_authoring_mesh* mesh, const henka_authoring_face* source,
    henka_authoring_vertex_id (**out_vertices)[3], henka_vec2 (**out_uvs)[3])
{
    henka_authoring_vertex_id* source_vertices = NULL;
    henka_authoring_vertex_id (*triangle_vertices)[3] = NULL;
    henka_vec2* source_uvs = NULL;
    henka_vec2 (*triangle_uvs)[3] = NULL;
    henka_vec3* source_positions = NULL;
    modeling_projected_point* projected = NULL;
    size_t* remaining = NULL;
    size_t triangle_capacity;
    size_t guard_limit;
    size_t source_vertex_bytes;
    size_t triangle_bytes;
    size_t source_uv_bytes;
    size_t triangle_uv_bytes;
    size_t source_position_bytes;
    size_t projected_bytes;
    size_t remaining_bytes;
    size_t corner_count;
    size_t remaining_count;
    size_t triangle_count = 0U;
    size_t corner;
    size_t guard = 0U;
    float normal_length;
    float signed_area = 0.0f;
    float orientation;
    float extent = 1.0f;
    int projection_axis;
    henka_vec3 normal = {0.0f, 0.0f, 0.0f};
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;


    *out_vertices = NULL;
    *out_uvs = NULL;
    corner_count = source->corner_count;
    if (corner_count <= 3U) return HENKA_ERROR_INVALID_ARGUMENT;
    triangle_capacity = corner_count - 2U;
    if (!henka_checked_size_multiply(corner_count, sizeof(*source_vertices), &source_vertex_bytes) ||
        !henka_checked_size_multiply(triangle_capacity, sizeof(*triangle_vertices), &triangle_bytes) ||
        !henka_checked_size_multiply(corner_count, sizeof(*source_uvs), &source_uv_bytes) ||
        !henka_checked_size_multiply(triangle_capacity, sizeof(*triangle_uvs), &triangle_uv_bytes) ||
        !henka_checked_size_multiply(corner_count, sizeof(*source_positions), &source_position_bytes) ||
        !henka_checked_size_multiply(corner_count, sizeof(*projected), &projected_bytes) ||
        !henka_checked_size_multiply(corner_count, sizeof(*remaining), &remaining_bytes) ||
        !henka_checked_size_multiply(corner_count, corner_count, &guard_limit))
    {
        return HENKA_ERROR_LIMIT;
    }
    source_vertices = henka_malloc(source_vertex_bytes);
    triangle_vertices = henka_malloc(triangle_bytes);
    source_uvs = henka_malloc(source_uv_bytes);
    triangle_uvs = henka_malloc(triangle_uv_bytes);
    source_positions = henka_malloc(source_position_bytes);
    projected = henka_malloc(projected_bytes);
    remaining = henka_malloc(remaining_bytes);
    if (source_vertices == NULL || triangle_vertices == NULL || source_uvs == NULL ||
        triangle_uvs == NULL || source_positions == NULL || projected == NULL || remaining == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (corner = 0U; corner < corner_count; ++corner)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            mesh, source->vertices[corner]);
        const henka_authoring_vertex* next = henka_authoring_mesh_get_vertex(
            mesh, source->vertices[(corner + 1U) % corner_count]);
        if (vertex == NULL || next == NULL || !modeling_finite_vec3(vertex->position) ||
            !modeling_finite_scalar(source->uvs[corner].x) ||
            !modeling_finite_scalar(source->uvs[corner].y))
        {
            goto cleanup;
        }
        source_vertices[corner] = source->vertices[corner];
        source_positions[corner] = vertex->position;
        source_uvs[corner] = source->uvs[corner];
        normal.x += (vertex->position.y - next->position.y) *
            (vertex->position.z + next->position.z);
        normal.y += (vertex->position.z - next->position.z) *
            (vertex->position.x + next->position.x);
        normal.z += (vertex->position.x - next->position.x) *
            (vertex->position.y + next->position.y);
    }
    normal_length = henka_vec3_length(normal);
    if (!modeling_finite_vec3(normal) || !isfinite(normal_length) || normal_length <= 1.0e-7f)
    {
        goto cleanup;
    }
    projection_axis = fabsf(normal.x) >= fabsf(normal.y) && fabsf(normal.x) >= fabsf(normal.z)
        ? 0 : (fabsf(normal.y) >= fabsf(normal.z) ? 1 : 2);
    for (corner = 0U; corner < corner_count; ++corner)
    {
        const henka_vec3 difference = henka_vec3_subtract(source_positions[corner], source_positions[0]);
        const float distance = fabsf(henka_vec3_dot(normal, difference) / normal_length);
        if (!isfinite(distance) || distance > 1.0e-4f * extent)
        {
            goto cleanup;
        }
        if (fabsf(difference.x) > extent) extent = fabsf(difference.x);
        if (fabsf(difference.y) > extent) extent = fabsf(difference.y);
        if (fabsf(difference.z) > extent) extent = fabsf(difference.z);
        projected[corner] = modeling_project_position(source_positions[corner], projection_axis);
    }
    for (corner = 0U; corner < corner_count; ++corner)
    {
        signed_area += projected[corner].x * projected[(corner + 1U) % corner_count].y -
            projected[(corner + 1U) % corner_count].x * projected[corner].y;
    }
    if (!isfinite(signed_area) || fabsf(signed_area) <= 1.0e-7f ||
        !modeling_projected_polygon_is_simple(projected, corner_count))
    {
        goto cleanup;
    }
    orientation = signed_area > 0.0f ? 1.0f : -1.0f;
    remaining_count = corner_count;
    for (corner = 0U; corner < corner_count; ++corner) remaining[corner] = corner;
    while (remaining_count > 3U)
    {
        bool found_ear = false;
        size_t remaining_index;
        if (++guard > guard_limit) goto cleanup;
        for (remaining_index = 0U; remaining_index < remaining_count; ++remaining_index)
        {
            const size_t previous = remaining[(remaining_index + remaining_count - 1U) % remaining_count];
            const size_t current = remaining[remaining_index];
            const size_t next = remaining[(remaining_index + 1U) % remaining_count];
            size_t other_index;
            bool contains_vertex = false;
            if (modeling_projected_cross(
                    projected[previous], projected[current], projected[next]) * orientation <= 1.0e-7f)
            {
                continue;
            }
            for (other_index = 0U; other_index < remaining_count; ++other_index)
            {
                const size_t other = remaining[other_index];
                if (other == previous || other == current || other == next) continue;
                if (modeling_projected_point_in_triangle(
                        projected[other], projected[previous], projected[current], projected[next]))
                {
                    contains_vertex = true;
                    break;
                }
            }
            if (contains_vertex) continue;
            triangle_vertices[triangle_count][0] = source_vertices[previous];
            triangle_vertices[triangle_count][1] = source_vertices[current];
            triangle_vertices[triangle_count][2] = source_vertices[next];
            triangle_uvs[triangle_count][0] = source_uvs[previous];
            triangle_uvs[triangle_count][1] = source_uvs[current];
            triangle_uvs[triangle_count][2] = source_uvs[next];
            ++triangle_count;
            memmove(
                &remaining[remaining_index], &remaining[remaining_index + 1U],
                (remaining_count - remaining_index - 1U) * sizeof(*remaining));
            --remaining_count;
            found_ear = true;
            break;
        }
        if (!found_ear) goto cleanup;
    }
    triangle_vertices[triangle_count][0] = source_vertices[remaining[0]];
    triangle_vertices[triangle_count][1] = source_vertices[remaining[1]];
    triangle_vertices[triangle_count][2] = source_vertices[remaining[2]];
    triangle_uvs[triangle_count][0] = source_uvs[remaining[0]];
    triangle_uvs[triangle_count][1] = source_uvs[remaining[1]];
    triangle_uvs[triangle_count][2] = source_uvs[remaining[2]];
    ++triangle_count;
    if (triangle_count != triangle_capacity) goto cleanup;

    *out_vertices = triangle_vertices;
    *out_uvs = triangle_uvs;
    triangle_vertices = NULL;
    triangle_uvs = NULL;
    result = HENKA_SUCCESS;
cleanup:
    henka_free(source_vertices);
    henka_free(triangle_vertices);
    henka_free(source_uvs);
    henka_free(triangle_uvs);
    henka_free(source_positions);
    henka_free(projected);
    henka_free(remaining);
    return result;
}

/* Only mutate the caller's private candidate. The original remains the
 * authority for ear clipping and attributes throughout a batch. */
static henka_result modeling_apply_triangles(const henka_authoring_mesh* mesh,
    henka_authoring_mesh* candidate, henka_authoring_face_id face_id)
{
    henka_authoring_face_loop_update update = {0};
    henka_authoring_vertex_id (*triangle_vertices)[3] = NULL;
    henka_vec2 (*triangle_uvs)[3] = NULL;
    const henka_authoring_face* source;
    size_t corner_count, corner;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    source = henka_authoring_mesh_get_face(mesh, face_id);
    if (source == NULL || source->corner_count < 3U ||
        source->corner_count > henka_authoring_mesh_get_desc(mesh).max_face_corners)
    {
        return result;
    }
    corner_count = source->corner_count;
    if (corner_count == 3U) return HENKA_SUCCESS;
    const size_t triangle_count = corner_count - 2U;
    const uint32_t material_region = source->material_region;
    const bool smooth = source->smooth;
    result = henka_authoring_face_triangles_internal(mesh, source, &triangle_vertices, &triangle_uvs);
    if (result != HENKA_SUCCESS) return result;
    update.face_id = face_id;
    update.vertices = triangle_vertices[0];
    update.uvs = triangle_uvs[0];
    update.corner_count = 3U;
    update.material_region = material_region;
    update.smooth = smooth;
    if (result == HENKA_SUCCESS)
    {
        result = henka_authoring_mesh_apply_face_loop_updates_internal(candidate, &update, 1U);
    }
    /* Replace the source polygon before adding its remaining triangles. This
     * releases the old boundary incidences first, so a valid manifold edge
     * never temporarily acquires a third incident face during the candidate
     * transaction. */
    for (corner = 1U; result == HENKA_SUCCESS && corner < triangle_count; ++corner)
    {
        henka_authoring_face_id added_face = HENKA_AUTHORING_INVALID_ID;
        size_t uv_corner;
        result = henka_authoring_mesh_add_face(
            candidate, triangle_vertices[corner], 3U, material_region, smooth, &added_face);
        for (uv_corner = 0U; result == HENKA_SUCCESS && uv_corner < 3U; ++uv_corner)
        {
            result = henka_authoring_mesh_set_face_corner_uv(
                candidate, added_face, uv_corner, triangle_uvs[corner][uv_corner]);
        }
    }
    henka_free(triangle_vertices);
    henka_free(triangle_uvs);
    return result;
}

henka_result henka_authoring_mesh_triangulate_face(
    henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    modeling_report_reset(out_report);
    if (!mesh || !henka_authoring_mesh_validate(mesh)) return result;
    const henka_authoring_face* source = henka_authoring_mesh_get_face(mesh, face_id);
    if (!source) return result;
    if (out_report) out_report->primary_face_id = face_id;
    if (source->corner_count == 3U) return HENKA_SUCCESS;
    before = henka_authoring_mesh_get_counts(mesh);
    if (henka_authoring_mesh_get_desc(mesh).max_faces - before.faces < source->corner_count - 3U)
        return HENKA_ERROR_LIMIT;
    result = henka_authoring_mesh_clone(mesh, &candidate);
    if (result == HENKA_SUCCESS) result = modeling_apply_triangles(mesh, candidate, face_id);
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) || !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL) out_report->primary_face_id = face_id;
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}

henka_result henka_authoring_mesh_triangulate_faces(
    henka_authoring_mesh* mesh,
    const henka_authoring_face_id* face_ids,
    size_t face_count,
    henka_authoring_modeling_report* out_report)
{
    henka_authoring_mesh* candidate = NULL;
    henka_authoring_mesh_counts before;
    henka_authoring_mesh_counts after;
    const henka_authoring_mesh_desc desc = mesh != NULL
        ? henka_authoring_mesh_get_desc(mesh) : (henka_authoring_mesh_desc){0};
    size_t required_faces = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;
    bool changed = false;

    modeling_report_reset(out_report);
    if (mesh == NULL || face_ids == NULL || face_count == 0U)
    {
        return result;
    }
    if (face_count > henka_authoring_mesh_get_desc(mesh).max_faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_authoring_mesh_validate(mesh))
    {
        return result;
    }
    before = henka_authoring_mesh_get_counts(mesh);
    if (face_count > before.faces) return HENKA_ERROR_INVALID_ARGUMENT;
    /* The candidate itself can have sparse slots after deletes. */
    unsigned char* seen = henka_calloc(desc.max_faces / 8U + (desc.max_faces % 8U != 0U), sizeof(*seen));
    if (!seen) return HENKA_ERROR_OUT_OF_MEMORY;
    result = HENKA_SUCCESS;
    for (index = 0U; index < face_count; ++index)
    {
        size_t slot;
        if (henka_authoring_mesh_get_face_slot(mesh, face_ids[index], &slot) != HENKA_SUCCESS ||
            slot >= desc.max_faces || (seen[slot / 8U] & (1U << (slot % 8U))))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        seen[slot / 8U] |= (unsigned char)(1U << (slot % 8U));
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, face_ids[index]);
        if (!henka_checked_size_add(required_faces, face->corner_count - 3U, &required_faces))
        {
            result = HENKA_ERROR_LIMIT;
            break;
        }
    }
    henka_free(seen);
    if (result != HENKA_SUCCESS) return result;
    changed = required_faces != 0U;
    if (before.faces > desc.max_faces || required_faces > desc.max_faces - before.faces)
    {
        return HENKA_ERROR_LIMIT;
    }
    result = henka_authoring_mesh_clone(mesh, &candidate);
    for (index = 0U; result == HENKA_SUCCESS && index < face_count; ++index)
    {
        result = modeling_apply_triangles(mesh, candidate, face_ids[index]);
    }
    if (result == HENKA_SUCCESS &&
        (!henka_authoring_mesh_validate(candidate) || !modeling_face_geometry_is_valid(candidate)))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS && changed)
    {
        after = henka_authoring_mesh_get_counts(candidate);
        result = henka_authoring_mesh_copy(mesh, candidate);
        if (result == HENKA_SUCCESS)
        {
            modeling_report_count_delta(&before, &after, out_report);
            if (out_report != NULL) out_report->primary_face_id = face_ids[0U];
        }
    }
    henka_authoring_mesh_destroy(candidate);
    return result;
}
